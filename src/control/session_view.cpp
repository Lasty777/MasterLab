#include "session.hpp"

namespace ml::ctl {
namespace {
string brief(string_view value){
    if(value.size()<=128)return string(value);
    size_t n=125;
    while(n&&(uint8_t(value[n])&0xc0)==0x80)--n;
    return string(value.substr(0,n))+"…";
}
J part(const Timebase& p,const Track& t,const Clip& c){
    J item={{"id",uid(c.id)},{"name",brief(c.name)},{"type",c.midi?"midi":"audio"},
        {"start",c.start},{"end",c.end()},{"scene",c.scene},{"mute",c.muted},{"session_only",c.sessionOnly}};
    if(c.midi)item["notes"]=c.notes.size();
    else item["online"]=bool(c.src);
    if(auto k=patterns::linked(p,t.id,c))item["pattern"]=uid(k);
    return item;
}
}
J Script::sessionView()const{
    const auto& j=request;
    keys(j,"action view time beat bar limit offset");
    Page page(j);
    page.limit=std::min(page.limit,32);
    double at=scriptPosition(j,p,"time",0);
    auto describeBus=[&](const Bus& b,string_view type,int index,const Track* t=nullptr){
        if(!page.next())return;
        J v={{"id",uid(b.id)},{"type",type},{"index",index},{"name",brief(b.name)},{"volume",b.volume},
            {"trim",b.trim},{"pan",b.pan},{"mute",b.mute},{"solo",b.solo},{"bypass",b.bypass},
            {"output",b.output?uid(b.output):type=="master"?"monitor":"master"},{"lanes",b.lanes.size()},
            {"devices",J::array()},{"sends",J::array()}};
        for(auto& m:b.fx){
            auto& d=v["devices"].emplace_back(J{{"id",uid(m.id)},{"kind",optionAt(int(m.type),effects)},
                {"name",brief(m.name())},{"enabled",m.enabled},{"mix",m.mix}});
            if(m.sidechain)d["sidechain"]=uid(m.sidechain);
            if(m.type==Fx::Plugin)d["online"]=!m.missing();
            if(m.parent){d["parent"]=uid(m.parent);d["branch"]=string(1,'A'+m.branch);}
        }
        if(type=="track"||type=="group")for(int i=0;i<int(p.returns.size());++i){
            auto& tap=b.sends[i];
            if(tap.amount==0&&!b.lane(sendTarget(i))&&!b.macros.drives(int(sendTarget(i))))continue;
            v["sends"].push_back({{"to",uid(p.returns[i].id)},{"amount",tap.amount},{"pre",tap.pre},{"mute",tap.mute}});
        }
        if(t){
            v["instrument"]=optionAt(int(t->instrument),instruments);v["frozen"]=bool(t->frozen);
            v["clips"]=t->clips.size();v["takes"]=t->takes.size();v["near"]=J::array();
            if(auto* group=p.linkFor(t->id))v["link"]=group->index;
            // Do not assume non-overlap. Include the longest item under
            // the requested time even if a later short clip already ended.
            int first=-1;
            for(int i=0;i<int(t->clips.size());++i){
                auto& c=t->clips[i];
                if(c.sessionOnly||c.end()<=at)continue;
                if(first<0)first=i;
                if(v["near"].size()==8)break;
                v["near"].push_back(part(p,*t,c));
            }
            if(first<0)for(int i=0;i<std::min(8,int(t->clips.size()));++i)
                v["near"].push_back(part(p,*t,t->clips[i]));
        }
        page.values.push_back(std::move(v));
    };
    describeBus(p.master,"master",0);
    for(int i=0;i<int(p.returns.size());++i)describeBus(p.returns[i],"return",i);
    for(int i=0;i<int(p.groups.size());++i)describeBus(p.groups[i],"group",i);
    for(int i=0;i<int(p.tracks.size());++i)describeBus(p.tracks[i],"track",i,&p.tracks[i]);
    auto result=page.finish("session");
    result["project"]=overview(p);
    auto q=p.quarter(at);
    result["position"]={{"time",at},{"beat",q},{"location",p.barAt(q).text(q)},{"bpm",p.tempoAt(at)}};
    result["selection"]={{"track",uid(env.track)},{"clip",uid(env.clip)},{"device",uid(env.slot)}};
    result["markers"]=J::array();
    auto begin=std::lower_bound(p.markers.begin(),p.markers.end(),at,[](auto& m,double time){return m.time<time;});
    if(begin!=p.markers.begin())--begin;
    for(;begin!=p.markers.end()&&result["markers"].size()<12;++begin)
        result["markers"].push_back({{"time",begin->time},{"title",brief(begin->title)}});
    result["patterns"]=J::array();
    for(auto& x:p.patterns)result["patterns"].push_back({{"id",uid(x.id)},{"name",brief(x.name)},{"rows",x.rows.size()},{"beats",x.beats()}});
    return result;
}
}
