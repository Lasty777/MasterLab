#include "session.hpp"
#include "audio/converter.hpp"
#include "audio/automix.hpp"
#include "audio/tuning.hpp"
#include "audio/mastering.hpp"

namespace ml::ctl {
J Script::processing(const J& j,const string& op){
    if(op=="media.import"){
        auto file=sourcePath(j);
        if(ext(file)==".mid"||ext(file)==".midi"){
            for(auto key:{"stream","track","scene","session_only","name"})ensure(!j.contains(key),"MIDI import creates its own tracks");
            bool adopt=flag(j,"tempo",!p.tempoMap&&p.duration()<minSpan);
            auto data=readMidi(file,adopt?Timebase(0):Timebase(p));
            if(adopt){
                if(p.duration()<minSpan)static_cast<Timebase&>(p)=static_cast<const Timebase&>(data);
                else conform(data,J::object());
            }
            auto start=scriptPosition(j,p,"start",0);
            ensure(!data.tracks.empty()&&data.tracks.size()+p.tracks.size()<=maxTracks,"Empty MIDI file or too many tracks");
            J ids=J::array();
            alias(j,data.tracks.front().id);
            for(auto& t:data.tracks){
                for(auto& clip:t.clips)clip.moveTo(clip.start+start,p);
                t.color=int(p.tracks.size()%8);ids.push_back(uid(t.id));p.tracks.push_back(std::move(t));
            }
            return {{"tracks",std::move(ids)},{"bpm",data.bpm},{"tempo",adopt}};
        }
        ensure(!j.contains("tempo"),"Tempo applies only to MIDI files");
        auto start=scriptPosition(j,p,"start",0);
        auto& t=track(j);editable(t.id);
        int stream=whole(j,"stream",0,127,0);
        ensure(t.clips.size()<50000,"Clip limit reached");
        Clip c=Clip::audio(importMedia(file,env.paths,progress,stream),start);
        c.name=word(j,"name",c.name);c.stream=stream;c.file=file;
        c.scene=whole(j,"scene",-1,63,t.freeScene());c.sessionOnly=flag(j,"session_only",false);
        ensure(!t.sceneAt(c.scene)&&(!c.sessionOnly||c.scene>=0),"Choose a free scene");
        ensure(c.duration>minSpan&&c.end()<=86400,"Empty or excessively long clip");
        alias(j,c.id);t.clips.push_back(c);t.sort();return clipInfo(c,t.id);
    }
    if(op=="reference.set"||op=="reference.select"){
        int index=whole(j,"index",0,referenceCount-1);
        auto& r=p.references[index];
        if(op=="reference.set"){
            auto file=sourcePath(j);ensure(supported(file),"Reference must be audio or video");
            ensure(!j.contains("stream")||whole(j,"stream",0,0)==0,"References use the first audio stream");
            r={};r.file=file;r.src=importMedia(file,env.paths,[&](float v){progress(v*.5f);});
            r.gain=float(number(j,"gain",-48,24,0));r.offset=number(j,"offset",-86400,86400,0);
        }
        ensure(bool(r.src),"Reference is offline");
        if(!r.analysis)r.analysis=make_shared<Analysis>(scanSource(*r.src,[&](float v){progress(.5f+v*.5f);},r.start,r.end));
        p.referenceIndex=index;
        return {{"index",index},{"length",r.length()},{"levels",report(r.analysis->wet)}};
    }
    if(op=="clip.stretch"){
        auto [t,c]=clip(j);editable(t.id);
        ensure(c.src&&!c.midi,"Select an audio clip");
        auto key=c.id;
        auto length=number(j,"duration",.02,86400-c.start,c.duration);
        c=bakeStretch(c,env.paths,destination(),length,float(number(j,"semitones",-24,24,0)),flag(j,"formants",true),progress);
        c.id=key;
        return clipInfo(c,t.id);
    }
    if(op=="mix.store"||op=="mix.recall"){
        int i=whole(j,"index",0,3);
        if(op=="mix.store"){
            p.capturePlugins(true);p.versions[i]=p.captureMix(word(j,"name",string("Mix ")+std::to_string(i+1)));
            return {{"index",i},{"name",p.versions[i]->name},{"devices",p.versions[i]->devices()}};
        }
        ensure(bool(p.versions[i]),"That mix slot is empty");
        int n=p.recallMix(*p.versions[i],flag(j,"master_only",false));
        Preferences prefs;prefs.plugins=env.plugins;
        vector<string> messages;
        p.eachBus([&](Bus& bus){reconnect(bus.fx,p.rate,env.paths,prefs,messages);});
        if(!messages.empty())reject(messages.front());
        freshPlugins.clear();
        return {{"index",i},{"name",p.versions[i]->name},{"channels",n}};
    }
    if(op=="automix")return autoMix(j);
    if(op=="master.assist"){
        MasterConfig config;
        config.preset(MasterStyle(choice(j,"style","natural warm presence punch speech level reference combined",0)));
        config.target=float(number(j,"target",-36,-5,p.target));config.ceiling=float(number(j,"ceiling",-12,0,p.ceiling));
        config.tone=float(number(j,"tone",0,100,config.tone));config.compression=float(number(j,"compression",0,100,config.compression));
        config.center=float(number(j,"center",0,100,config.center));config.width=float(number(j,"width",70,130,config.width));
        config.budget=float(number(j,"budget",0,12,config.budget));config.cleanDC=flag(j,"clean_dc",config.cleanDC);
        auto study=measureMaster(p,env.paths,[&](float v){progress(.45f*v);});
        auto result=makeMaster(study,config,env.paths,[&](float v){progress(.45f+.55f*v);});
        applyMaster(p,study,result);
        p.master.pruneMacros();
        std::erase_if(p.master.lanes,[&](auto& l){return l.slot&&!findSlot(p.master.fx,l.slot);});
        return {{"before",report(study.original.wet)},{"after",report(result.report.wet)},{"limited",result.limited},
            {"max_reduction",result.maxReduction},{"added",result.rack.size()}};
    }
    p.capturePlugins(true);
    if(op=="master.level"){
        p.target=float(number(j,"target",-36,-5,p.target));p.ceiling=float(number(j,"ceiling",-12,0,p.ceiling));
        auto before=analyze(p,env.paths,{},[&](float v){progress(.5f*v);});
        autoMaster(p,before);
        auto after=analyze(p,env.paths,{},[&](float v){progress(.5f+.5f*v);});
        return {{"before",report(before.wet)},{"after",report(after.wet)},{"max_reduction",after.maxReduction}};
    }
    ensure(op=="master.match","Unknown processing operation");
    auto& chain=p.master.fx;
    ensure(chain.size()<maxSlots,"Rack full");
    ensure(bool(p.ref().src),"No active reference");
    if(!p.ref().analysis)p.ref().analysis=make_shared<Analysis>(scanSource(*p.ref().src,[&](float v){progress(.4f*v);},p.ref().start,p.ref().end));
    auto analysis=analyze(p,env.paths,{},[&](float v){progress(.4f+.6f*v);});
    float low=float(number(j,"low",20,20000,20)),high=float(number(j,"high",low,20000,20000));
    auto eq=matchEqualizer(analysis,*p.ref().analysis,float(number(j,"amount",0,1,.5)),whole(j,"smooth",0,5,2),
        float(number(j,"limit",0,12,5)),low,high);
    auto at=chain.end();
    if(!chain.empty()&&chain.back().type==Fx::Limiter&&!chain.back().parent)--at;
    chain.insert(at,eq);
    return {{"id",uid(eq.id)},{"kind","graphic"},{"reference",p.referenceIndex}};
}
}
