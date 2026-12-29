#include "session.hpp"

namespace ml::ctl {
namespace {
J patternInfo(const Project& p,const Pattern& x){
    return {{"id",uid(x.id)},{"name",x.name},{"length",x.steps},{"grid",x.grid},{"swing",x.swing},
        {"beats",x.beats()},{"color",x.color},{"rows",x.rows.size()},{"linked",patterns::linkedCount(p,x.id)}};
}
const Pattern& required(const Project& p,Id id){
    auto* x=patterns::find(p,id);
    if(!x)reject("Pattern not found");
    return *x;
}
int rowIndex(const Pattern& x,const J& j){
    ensure(!x.rows.empty(),"This pattern has no rows");
    return whole(j,"row",0,int(x.rows.size())-1);
}
}
J Script::patternView()const{
    auto& j=request;
    keys(j,"action view pattern row offset limit");
    auto view=word(j,"view");
    Page page(j);
    if(view=="patterns"){
        ensure(!j.contains("row")&&!j.contains("pattern"),"For rows use pattern_rows");
        for(auto& x:p.patterns)if(page.next())page.values.push_back(patternInfo(p,x));
    }else{
        const auto& x=required(p,id(j,"pattern"));
        if(view=="pattern_rows"){
            ensure(!j.contains("row"),"Use pattern_steps for a specific row");
            int index=0;
            for(auto& r:x.rows){
                if(page.next()){
                    auto* t=p.track(r.track);int n=r.span(x.steps);
                    int active=int(std::count_if(r.steps.begin(),r.steps.begin()+n,[](auto& c){return c.active;}));
                    page.values.push_back({{"row",index},{"track",t?uid(t->id):""},{"name",r.name},
                        {"key",r.key},{"cycle",r.cycle},{"length",n},{"mute",r.mute},{"solo",r.solo},{"active",active}});
                }
                ++index;
            }
        }else{
            int index=rowIndex(x,j);
            auto& r=x.rows[index];
            for(int step=0;step<r.span(x.steps);++step)if(page.next()){
                auto& s=r.steps[step];
                page.values.push_back({{"row",index},{"step",step},{"active",s.active},{"velocity",s.velocity},
                    {"chance",s.chance},{"gate",s.gate},{"shift",s.shift},{"repeat",s.repeat},
                    {"pitch",s.pitch},{"release",s.release},{"deviation",s.deviation}});
            }
        }
    }
    return page.finish(view);
}
J Script::patternEdit(const J& j,const string& op){
    if(op=="pattern.detach"||op=="pattern.unique"){
        auto [t,c]=clip(j);
        auto link=patterns::linked(p,t.id,c);ensure(link,"Select a linked MIDI clip");
        if(op=="pattern.detach"){
            c.origin.reset();return {{"clip",uid(c.id)},{"previous",uid(link)}};
        }
        Id dest=patterns::makeUnique(p,c.id);
        alias(j,dest);return patternInfo(p,required(p,dest));
    }
    Pattern x;
    if(op=="pattern.add"){
        ensure(int(j.contains("clip"))+int(j.contains("copy"))+int(j.contains("kit"))<=1,
            "Choose a single source: clip, kit or copy");
        x.color=int(p.patterns.size()%8);
        if(j.contains("copy")){
            x=required(p,id(j,"copy"));x.id=newId();x.name+=" · 2";
        }else if(j.contains("kit")){
            auto& t=track(j,"kit");
            ensure(t.instrument==Instrument::Drums,"kit expects a drum track");
            patterns::kit(x,t.id);
        }else if(j.contains("clip")){
            auto [t,c]=clip(j);
            x=patterns::extract(p,t.id,c,whole(j,"grid",1,16,4));x.color=t.color;
        }
        alias(j,x.id);
    }else x=required(p,id(j,"pattern"));
    int row=-1;
    if(op=="pattern.remove"){
        int n=patterns::linkedCount(p,x.id);patterns::remove(p,x.id);
        return {{"removed",uid(x.id)},{"detached",n}};
    }
    if(op=="pattern.insert"){
        auto pos=scriptPosition(j,p,"start",0);
        int scene=-1;
        if(j.contains("scene")){
            scene=whole(j,"scene",-1,63);
            if(scene<0)scene=patterns::freeScene(p,x);
            ensure(scene>=0,"No common scene available");
        }
        bool link=flag(j,"link",true);
        auto placed=patterns::place(p,x,pos,whole(j,"copies",1,64,1),link,scene);
        alias(j,placed.clips.front());
        J ids=J::array();
        for(auto k:placed.clips)ids.push_back(uid(k));
        return {{"clips",std::move(ids)},{"pattern",uid(x.id)},{"scene",scene},{"link",link},
                {"start",pos},{"end",placed.end}};
    }
    if(op=="pattern.add"||op=="pattern.set"){
        x.name=word(j,"name",x.name,120);x.steps=whole(j,"length",1,128,x.steps);
        x.grid=whole(j,"grid",1,16,x.grid);x.swing=whole(j,"swing",-49,49,x.swing);
        x.color=whole(j,"color",0,7,x.color);
    }else if(op=="pattern.row"){
        bool drop=flag(j,"remove",false);
        if(drop){
            keys(j,"op pattern row remove");
            auto i=rowIndex(x,j);x.rows.erase(x.rows.begin()+i);
        }else{
            if(j.contains("row"))row=rowIndex(x,j);
            else{
                ensure(x.rows.size()<patterns::maxRows,"Pattern row limit reached");
                ensure(j.contains("track"),"Provide track for a new pattern row");
                row=int(x.rows.size());x.rows.push_back({});
            }
            auto& r=x.rows.edit()[row];
            if(j.contains("track"))r.track=track(j).id;
            r.name=word(j,"name",r.name,120);r.key=whole(j,"key",0,127,r.key);
            r.cycle=whole(j,"cycle",0,128,r.cycle);r.mute=flag(j,"mute",r.mute);r.solo=flag(j,"solo",r.solo);
            if(flag(j,"clear",false))r.steps={};
            if(j.contains("pulses"))r.distribute(x.steps,whole(j,"pulses",0,r.span(x.steps)));
            if(j.contains("rotate"))r.rotate(x.steps,whole(j,"rotate",-128,128));
        }
    }else if(op=="pattern.write"){
        for(auto& cell:rows(j,"cells",1,8192)){
            keys(cell,"row step active velocity chance gate shift repeat pitch release deviation");
            int i=rowIndex(x,cell);
            auto& r=x.rows.edit()[i];
            int step=whole(cell,"step",0,r.span(x.steps)-1);
            auto& s=r.steps[step];
            s.active=flag(cell,"active",true);s.velocity=whole(cell,"velocity",1,127,s.velocity);
            s.chance=whole(cell,"chance",0,100,s.chance);s.gate=whole(cell,"gate",1,800,s.gate);
            s.shift=whole(cell,"shift",-49,49,s.shift);s.repeat=whole(cell,"repeat",1,8,s.repeat);
            s.pitch=whole(cell,"pitch",-48,48,s.pitch);s.release=whole(cell,"release",0,127,s.release);
            s.deviation=whole(cell,"deviation",-126,126,s.deviation);
        }
    }else reject("Unknown pattern operation");
    auto k=x.id;
    patterns::store(p,std::move(x));
    auto result=patternInfo(p,required(p,k));
    if(row>=0)result["row"]=row;
    return result;
}
}
