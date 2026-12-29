#include "session.hpp"
#include "audio/automix.hpp"

namespace ml::ctl {
namespace {
constexpr string_view styles="smart blend bass filter echo cut";
constexpr string_view speeds="smart ramp free";
struct Prepared {
    DJSet set;
    J report;
};
DJLink settings(const J& j,DJLink x={}){
    x.style=DJStyle(choice(j,"style",styles,int(x.style)));
    x.speed=DJSpeed(choice(j,"speed",speeds,int(x.speed)));
    x.bars=whole(j,"bars",1,64,x.bars);x.meter=whole(j,"meter",2,7,x.meter);
    x.seconds=float(number(j,"seconds",.05,120,x.seconds));
    x.cross=float(number(j,"cross",0,100,x.cross));
    x.frequency=float(number(j,"frequency",50,450,x.frequency));
    return x;
}
J cue(const DJCue& q){
    return {{"out",q.out},{"in",q.in},{"cross",q.cross},{"score",q.score},{"level_score",q.continuity},
        {"rhythm_score",q.rhythm},{"bass_score",q.bass},{"trim_seconds",q.trim},{"level_change_db",q.delta}};
}
Prepared study(const Script& script,const J& j,bool commit){
    auto& clips=rows(j,"clips",2,maxDecks);
    if(commit)ensure(script.p.tracks.size()+clips.size()<=maxTracks,"Not enough free tracks for AutoMix");
    if(j.contains("bpm"))rows(j,"bpm",clips.size(),clips.size());
    if(j.contains("pairs"))rows(j,"pairs",clips.size()-1,clips.size()-1);
    auto base=settings(j);
    bool find=flag(j,"find",false);
    Prepared result;auto& set=result.set;
    set.mute=flag(j,"mute",true);set.level=float(number(j,"level",-36,-6,-16));
    set.match=flag(j,"match",true);set.skip=flag(j,"skip",true);set.markers=flag(j,"markers",true);
    auto notify=[&](float v){progress(script.progress,v*(commit?.58f:1.f));};
    for(size_t i=0;i<clips.size();++i){
        auto [t,c]=script.clip(J{{"clip",clips[i]}});
        ensure(c.src&&!c.midi&&(!commit||!t.frozen),"AutoMix needs online audio clips and cannot edit frozen tracks");
        auto d=scanDeck(c,[&](float part){notify(.94f*(i+part)/clips.size());});
        if(j.contains("bpm")&&!j.at("bpm")[i].is_null())
            d.bpm=float(number(J{{"value",j.at("bpm")[i]}},"value",30,320));
        set.decks.push_back(std::move(d));
    }
    set.syncLinks();
    if(flag(j,"organize",false))set.organize();
    J decks=J::array(),transitions=J::array();
    for(auto& d:set.decks)decks.push_back({{"clip",uid(d.clip.id)},{"key",d.keyName()},{"key_confidence",d.keyScore},
        {"bpm",d.bpm},{"detected_bpm",d.detected},{"confidence",d.confidence},{"lufs",d.lufs},{"gain_db",djGain(set,d)},
        {"first_beat",d.anchor},{"start",d.start},{"stop",d.stop}});
    for(size_t i=0;i<set.links.size();++i){
        J pair=J::object();
        if(j.contains("pairs")&&!j.at("pairs")[i].is_null())pair=j.at("pairs")[i];
        keys(pair,"style speed bars meter seconds cross frequency out in choice");
        auto& link=set.links[i];link=settings(pair,base);
        bool manual=pair.contains("out")||pair.contains("in")||pair.contains("cross");
        if(pair.contains("out"))link.out=number(pair,"out",0,set.decks[i].clip.duration);
        if(pair.contains("in"))link.in=number(pair,"in",0,set.decks[i+1].clip.duration);
        ensure(!(pair.contains("choice")&&manual),"Choose a ranked option or set out/in/cross manually");
        int selected=0;
        J detail;
        if(!commit||find||pair.contains("choice")){
            auto options=suggestCues(set,int(i));
            int preferred=find&&!manual&&options.best.front().score>options.current.score+.05f?1:0;
            selected=whole(pair,"choice",0,int(options.best.size()),preferred);
            if(selected)options.best[selected-1].assign(link);
            detail["checked"]=options.scanned;detail["original"]=cue(options.current);
            detail["selected"]=selected;
            if(!commit){
                J candidates=J::array();
                for(auto& q:options.best){
                    auto item=cue(q);item["choice"]=candidates.size()+1;
                    candidates.push_back(std::move(item));
                }
                detail["options"]=std::move(candidates);
            }
        }
        auto p=set.plan(i);
        J entry={{"clip_a",uid(set.decks[i].clip.id)},{"clip_b",uid(set.decks[i+1].clip.id)},
            {"seconds",p.duration},{"locked",p.locked},{"beats",p.beats},{"bpm_a",p.bpmA},{"bpm_b",p.bpmB},
            {"out",p.a},{"in",p.b},{"cross",100*p.swap},{"style",optionAt(int(p.style),styles)},
            {"length_a",p.lenA},{"length_b",p.lenB}};
        if(!detail.is_null())entry.update(detail);
        transitions.push_back(std::move(entry));
        notify(.94f+.06f*(i+1)/set.links.size());
    }
    auto times=set.timeline();
    result.report={{"transitions",std::move(transitions)},{"decks",std::move(decks)},{"seconds",times.back()}};
    return result;
}
}
J Script::transitions(const J& j)const{
    keys(j,"clips bpm style speed bars meter seconds cross frequency level organize match skip markers find pairs");
    return study(*this,j,false).report;
}
J Script::autoMix(const J& j){
    double where=number(j,"start",0,86400,0);
    auto data=study(*this,j,true);
    auto result=mixDJ(data.set,env.paths,destination(),[&](float part){ml::progress(progress,.58f+.42f*part);});
    J made=J::array();for(auto& t:result.tracks)made.push_back(uid(t.id));
    data.report["tracks"]=std::move(made);
    insertDJ(p,std::move(result),data.set,where);
    return data.report;
}
}
