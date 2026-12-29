#include "session.hpp"
#include "audio/linked.hpp"
#include "audio/arrangement.hpp"

namespace ml::ctl {
J Script::links(const J& j,const string& op){
    if(op=="link.set"){
        auto index=whole(j,"index",1,maxTracks/2,0);
        EditGroup g;
        if(index){
            auto* prior=p.linkNumber(index);ensure(prior,"Unknown linked edit group");
            g=*prior;
        }
        if(!index||j.contains("tracks")){
            g.tracks.clear();
            for(const auto& v:rows(j,"tracks",2,maxTracks)){
                ensure(v.is_string(),"Use track IDs or aliases in tracks");
                auto track=resolve(v.get<string>());
                ensure(p.track(track),"Track not found");
                g.tracks.push_back(track);
            }
        }
        g.name=word(j,"name",g.name,150);
        g.enabled=flag(j,"enabled",g.enabled);g.edges=flag(j,"edges",g.edges);
        g.levels=flag(j,"levels",g.levels);g.takes=flag(j,"takes",g.takes);
        auto n=linked::assign(p,g);
        return {{"index",n},{"name",p.linkNumber(n)->name},{"count",g.tracks.size()},{"enabled",g.enabled}};
    }
    if(op=="link.remove"){
        int index=whole(j,"index",1,maxTracks/2);
        ensure(p.linkNumber(index),"Unknown linked edit group");
        linked::release(p,index);
        return {{"released",index}};
    }
    if(op=="take.store"){
        auto [t,c]=clip(j);
        editable(t.id);
        linked::storeTake(p,t.id,c.id);
        return {{"pass",t.takes.size()-1},{"tracks",linked::tracks(p,t.id,linked::Scope::Takes).size()}};
    }
    if(op=="take.promote"||op=="take.remove"){
        auto& t=track(j);
        auto pass=whole(j,"pass",0,int(takeLimit)-1);
        ensure(pass<int(t.takes.size()),"Unknown take index");
        auto count=linked::tracks(p,t.id,linked::Scope::Takes).size();
        if(op=="take.remove"){
            linked::discardTake(p,t.id,pass);
            return {{"removed",pass},{"tracks",count}};
        }
        auto& take=t.takes[pass];
        auto from=number(j,"from",take.start,take.end(),take.start),to=number(j,"to",from,take.end(),take.end());
        auto newClip=linked::promote(p,t.id,pass,from,to,number(j,"fade_ms",0,100,5)*.001);
        alias(j,newClip);
        return {{"clip",uid(newClip)},{"tracks",count},{"from",from},{"to",to}};
    }
    auto [t,c]=clip(j);
    ensure(!c.sessionOnly,"Linked edits require an arrangement clip");
    auto mode=word(j,"mode");
    using D=linked::Drag;
    auto scope=mode=="gain"||mode=="mute"?linked::Scope::Levels:linked::Scope::Clips;
    auto* g=linked::group(p,t.id,scope);
    ensure(g,"Activate the corresponding edit group and level option first");
    auto family=linked::family(p,t.id,c,scope);
    J out={{"index",g->index},{"tracks",family.size()}};
    ensure(mode=="split"||(!j.contains("at")&&!j.contains("zero_ms")),"at and zero_ms are for splitting clips");
    ensure(mode=="mute"||!j.contains("mute"),"mute requires mode mute");
    if(mode=="split"){
        auto at=number(j,"at",0,86400);
        if(j.contains("zero_ms"))at=fade::zero(c,at,p.rate,number(j,"zero_ms",0,100)*.001);
        for(auto& member:family){
            auto& current=member.original;
            ensure(at>current.start+minSpan&&at<current.end()-minSpan,"Split must be inside all clips");
            ensure(p.track(member.track)->clips.size()<50000,"Clip limit reached");
        }
        for(auto& member:family)p.track(member.track)->split(member.original.id,at,p);
        out["at"]=at;
    }else if(mode=="mute"){
        ensure(j.contains("mute"),"Specify mute true or false");
        for(auto& entry:family)p.track(entry.track)->find(entry.original.id)->muted=flag(j,"mute",false);
    }else if(mode=="move"||mode=="duplicate"){
        auto delta=number(j,"by",-86400,86400);
        Edit e;e.track=t.id;e.clip=c.id;
        for(auto& entry:family){
            auto& item=entry.original;
            ensure(item.start+delta>=0&&item.end()+delta<=86400,"Move falls outside the timeline");
            if(mode=="duplicate")ensure(p.track(entry.track)->clips.size()<50000,"Clip limit reached");
        }
        auto moving=beginMove(p,e,mode=="duplicate");moveGroup(p,e,moving,delta,0,true);
        out["ids"]=J::array();
        for(auto& move:moving)out["ids"].push_back(uid(move.clip));
    }else if(mode=="gain"||mode=="slip"||mode=="trim_left"||mode=="trim_right"){
        auto kind=mode=="gain"?D::Gain:mode=="slip"?D::Slip:mode=="trim_left"?D::Left:D::Right;
        auto delta=number(j,"by",mode=="gain"?-132:-86400,mode=="gain"?132:86400);
        auto before=c;
        linked::adjust(p,family,kind,delta);
        auto* after=t.find(before.id);
        out["actual"]=kind==D::Gain?after->gain-before.gain:kind==D::Slip?
            (after->offset-before.offset)/(before.reverse?before.speed:-before.speed):
            kind==D::Left?after->start-before.start:after->end()-before.end();
    }else reject("Unknown linked edit operation");
    ensure(!j.contains("by")||(mode!="mute"&&mode!="split"),"by is invalid for mute and split");
    return out;
}
}
