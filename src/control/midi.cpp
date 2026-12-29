#include "session.hpp"
#include "audio/expression.hpp"
namespace ml::ctl {
namespace {
struct ChangeMotion {
    mpe::Gesture patch;
    std::array<bool,mpe::Count> enabled{};
    void read(const J& j){
        constexpr const char* names[]={"pitch","slide","pressure"};
        bool any=false;
        for(int k=0;k<mpe::Count;++k)if(j.contains(names[k])){
            any=enabled[k]=true;
            auto& lane=patch.lines[k];
            for(auto& pt:rows(j,names[k],0,mpe::maxPoints)){
                keys(pt,"phase value bend");
                double phase=number(pt,"phase",0,1);
                ensure(lane.empty()||phase>lane.back().phase+1.e-10,"Note expression points must have increasing phase");
                lane.push_back({phase,float(number(pt,"value",mpe::low(k),mpe::high(k))),float(number(pt,"bend",-.98,.98,0.))});
            }
        }
        ensure(any,"Include pitch, slide or pressure");
    }
    void apply(Note& n,size_t& budget)const{
        size_t count=0;
        for(int k=0;k<mpe::Count;++k)
            count+=enabled[k]?patch.lines[k].size():n.gesture?n.gesture->lines[k].size():0;
        ensure(count<=budget,"Too many per-note points in this edit");
        budget-=count;
        if(!count){n.gesture.reset();return;}
        mpe::Gesture gesture;
        for(int k=0;k<mpe::Count;++k)if(enabled[k])gesture.lines[k]=patch.lines[k];
        else if(n.gesture)gesture.lines[k]=n.gesture->lines[k];
        n.gesture=make_shared<const mpe::Gesture>(std::move(gesture));
    }
};
}

J Script::musical(const J& j,const string& op){
    auto [t,c]=clip(j);
    editable(t.id);ensure(c.midi,"Select a MIDI clip");
    auto end=p.spanBeats(c.start,c.duration);
    if(op=="cc.write"){
        int cc=whole(j,"controller",0,polyPressure+127);
        auto& curve=c.controllers[cc];
        bool replace=flag(j,"replace",false);
        if(replace)curve.clear();
        for(auto& v:rows(j,"points",replace?0:1,65536)){
            keys(v,"beat value");
            curve.push_back({number(v,"beat",0,end),whole(v,"value",0,controlMax(cc))});
        }
        size_t count=0;for(auto& [key,points]:c.controllers)count+=points.size();
        ensure(count<=2000000,"MIDI event limit exceeded");
        auto& data=curve.edit();
        std::stable_sort(data.begin(),data.end(),[](auto& a,auto& b){return a.beat<b.beat;});
        auto last=std::unique(data.rbegin(),data.rend(),[](auto& a,auto& b){return a.beat==b.beat;});
        data.erase(data.begin(),last.base());
        auto n=data.size();
        if(!n)c.controllers.erase(cc);
        return {{"id",uid(c.id)},{"controller",cc},{"points",n}};
    }
    size_t budget=1000000;
    auto validate=[&](Note& n){
        ensure(n.beat>=0&&n.beat<end&&n.length>=.0001&&n.length<=864000,"A MIDI note is outside the clip or too short");
        ensure(n.key>=0&&n.key<=127,"MIDI key outside 0..127");
    };
    auto write=[&](Note& n,const J& value,bool create){
        n.beat=create?number(value,"beat",0,end):number(value,"beat",0,end,n.beat);
        n.length=create?number(value,"length",.0001,864000):number(value,"length",.0001,864000,n.length);
        n.key=create?whole(value,"key",0,127):whole(value,"key",0,127,n.key);
        n.velocity=whole(value,"velocity",1,127,n.velocity);
        n.deviation=int8_t(whole(value,"deviation",-126,126,n.deviation));
        n.release=uint8_t(whole(value,"release",0,127,n.release));
        n.chance=float(number(value,"chance",0,1,n.chance));n.muted=flag(value,"mute",n.muted);
        if(value.contains("expression")){
            auto& expression=value.at("expression");
            keys(expression,"pitch slide pressure");ChangeMotion edit;
            edit.read(expression);edit.apply(n,budget);
        }
        validate(n);
    };
    size_t before=c.notes.size(),updated=0;
    if(op=="notes.write"){
        bool replace=flag(j,"replace",false);
        if(replace)c.notes.clear();
        auto& list=rows(j,"notes",replace?0:1,50000);
        ensure(c.notes.size()+list.size()<=2000000,"Too many notes");
        c.notes.reserve(c.notes.size()+list.size());
        for(auto& v:list){
            keys(v,"beat length key velocity chance mute deviation release expression");
            Note n;write(n,v,true);
            c.notes.push_back(n);++updated;
        }
    }else{
        std::set<Id> ids;
        if((op!="notes.adjust"&&op!="notes.expression")||j.contains("ids"))for(auto& v:rows(j,"ids",1,50000)){
            ensure(v.is_string(),"Note IDs must be strings");
            ensure(ids.insert(resolve(v.get<string>())).second,"Duplicate note ID");
        }
        auto& list=c.notes.edit();
        if(op=="notes.expression"){
            ChangeMotion edit;edit.read(j);
            for(auto& n:list)if(ids.empty()||ids.contains(n.id)){
                edit.apply(n,budget);++updated;
            }
        }else if(op=="notes.remove"){
            updated=std::erase_if(list,[&](auto& n){return ids.contains(n.id);});
        }else{
            int transpose=whole(j,"transpose",-127,127,0);
            auto move=number(j,"move",-864000,864000,0);
            auto velocity=number(j,"velocity_scale",0,16,1),length=number(j,"length_scale",.001,128,1);
            auto step=number(j,"quantize",.0001,1024,0),strength=number(j,"strength",0,1,1);
            for(auto& n:list)if(ids.empty()||ids.contains(n.id)){
                if(op=="notes.set")write(n,j,false);
                else{
                    n.key+=transpose;n.beat+=move;
                    n.deviation=int8_t(whole(j,"deviation",-126,126,n.deviation));
                    n.release=uint8_t(whole(j,"release",0,127,n.release));
                    n.velocity=clamp(int(std::lround(n.velocity*velocity)),1,127);n.length*=length;
                    if(step>0)n.beat=std::lerp(n.beat,std::round(n.beat/step)*step,strength);
                    validate(n);
                }
                ++updated;
            }
        }
        ensure(ids.empty()||updated==ids.size(),"Some note IDs were not found in the selected clip");
    }
    return {{"clip",uid(c.id)},{"before",before},{"notes",c.notes.size()},{"changed",updated}};
}
}
