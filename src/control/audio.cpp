#include "session.hpp"
#include "audio/alignment.hpp"
#include "audio/editing.hpp"
#include "audio/restoration.hpp"
#include "audio/sampler.hpp"
#include "audio/stems.hpp"
#include "audio/tuning.hpp"

namespace ml::ctl {
namespace {
constexpr string_view phaseChannels="auto mid left right side";
constexpr string_view stemModes="vocals four six mid_side transients bands";
constexpr string_view parts[]={"vocals backing","drums bass other vocals","drums bass other vocals guitar piano",
    "mid side","percussive harmonic","low mid high"};
double firstClip(const Track& t){
    double first=t.end();
    for(auto& c:t.clips)if(!c.muted&&!c.sessionOnly)first=std::min(first,c.start);
    return first;
}
TuneOptions tuning(const J& j,Tonality key,TuneOptions opt={}){
    opt.key=key;
    opt.strength=float(number(j,"strength",0,100,opt.strength));opt.flatten=float(number(j,"flatten",0,100,opt.flatten));
    opt.glide=float(number(j,"glide",0,300,opt.glide));opt.transpose=float(number(j,"transpose",-12,12,opt.transpose));
    opt.formants=float(number(j,"formants",-12,12,opt.formants));
    opt.reference=float(number(j,"reference",400,480,opt.reference));opt.gate=float(number(j,"gate",-84,-18,opt.gate));
    opt.minimum=float(number(j,"minimum",30,350,opt.minimum));opt.preserve=flag(j,"preserve",opt.preserve);
    opt.range=choice(j,"range","auto voice bass high",opt.range);opt.channel=choice(j,"channel","auto left right side",opt.channel);
    opt.certainty=float(number(j,"certainty",50,95,opt.certainty));opt.constrain();
    return opt;
}
RepairOptions repairSettings(const Clip& c,const J& j,const Progress& notify){
    RepairOptions o;
    o.kind=RepairKind(choice(j,"mode","band noise click hum dc declip"));
    o.channel=RepairChannel(choice(j,"channel","stereo left right mid side",0));
    o.start=number(j,"from",0,c.duration,0);o.end=number(j,"to",o.start,c.duration,c.duration);
    ensure(o.end>o.start,"Empty repair range");
    o.fadeMs=float(number(j,"fade_ms",0,500,o.fadeMs));
    o.amount=float(number(j,"amount",0,1,o.amount));
    o.fft=whole(j,"fft",1024,16384,o.fft);
    ensure(std::has_single_bit(unsigned(o.fft)),"FFT must be a power of two");
    auto limit=.5*clamp(c.src->rate,8000,192000);
    o.low=float(number(j,"low",0,limit-1,0));o.high=float(number(j,"high",o.low+1,limit,limit));
    o.feather=float(number(j,"feather",0,50,o.feather));
    o.gain=float(number(j,"db",-96,18,o.gain));
    if(o.kind==RepairKind::Band)ensure(j.contains("db")||j.contains("low")||j.contains("high"),"Provide the spectral band or its gain");
    o.sensitivity=float(number(j,"sensitivity",0,24,o.sensitivity));o.limit=float(number(j,"limit",0,60,o.limit));
    o.mains=float(number(j,"mains",40,400,o.mains));o.harmonics=whole(j,"harmonics",1,16,o.harmonics);
    o.bandwidth=float(number(j,"bandwidth",.5,20,o.bandwidth));o.clipDb=float(number(j,"threshold",-24,0,o.clipDb));
    if(o.kind==RepairKind::Noise){
        auto print=o;
        print.start=number(j,"noise_from",0,c.duration);
        print.end=number(j,"noise_to",print.start,c.duration);
        ensure(print.end>print.start,"Provide a non-empty noise print");
        o.profile=learnNoise(c,print,notify);
    }else ensure(!j.contains("noise_from")&&!j.contains("noise_to"),"Only noise reduction accepts a noise print");
    return o;
}
}
J Script::phase(const J& j,bool apply)const{
    auto& a=track(j,"anchor");auto& b=track(j);
    ensure(a.id!=b.id,"Select two distinct tracks");
    double end=std::min(a.end(),b.end());
    Range span;
    span.start=number(j,"from",0,end,std::max(firstClip(a),firstClip(b)));
    span.end=number(j,"to",span.start,end,std::min(span.start+PhaseSignals::limit,end));
    ensure(span.end-span.start>=.04&&span.end-span.start<=PhaseSignals::limit+1.e-6,"Use 40 ms to 12 seconds of overlapping audio");
    PhaseScan opts;
    opts.window=number(j,"window_ms",.25,250,opts.window);
    opts.channel=PhaseChannel(choice(j,"channel",phaseChannels,0));
    opts.fractional=flag(j,"fractional",true);
    auto signals=phaseSignals(p,a.id,b.id,env.paths,span,[&](float v){progress(.65f*v);});
    auto m=measurePhase(signals,opts,[&](float v){progress(.65f+.35f*v);});
    J data={{"anchor",uid(a.id)},{"track",uid(b.id)},{"from",span.start},{"to",span.end},{"channel",optionAt(int(m.channel),phaseChannels)},
        {"lag_samples",m.lag},{"correlation",m.coefficient},{"runner_up",m.runnerUp},{"confident",m.confident},
        {"boundary",m.boundary},{"out_of_range",m.outside},{"previous_delay_ms",b.trackDelay},{"previous_invert",b.invert},
        {"delay_ms",m.delayMs},{"invert",m.invert}};
    if(apply){
        ensure(!m.outside,"Required track delay exceeds 250 ms");
        bool force=flag(j,"force",false);
        ensure(m.confident||force,"Alignment is ambiguous. Use measure with type phase and review before overriding");
        b.trackDelay=clamp(m.delayMs,-250.,250.);b.invert=m.invert;
    }
    return data;
}
J Script::advanced(const J& j,const string& op){
    auto [source,c]=clip(j);
    editable(source.id);
    ensure(c.src&&!c.midi&&c.duration>0,"Select an online audio clip");
    if(op=="clip.stems"){
        StemOptions o;
        o.mode=StemMode(choice(j,"mode",stemModes));
        o.reconstruct=flag(j,"reconstruct",true);o.threads=whole(j,"threads",1,8,2);
        o.low=float(number(j,"low",30,800,o.low));o.high=float(number(j,"high",1600,16000,o.high));
        auto n=stemNames(o.mode).size();
        ensure(p.tracks.size()+n<=maxTracks,"Not enough free tracks for separation");
        ensure(!usesModel(o.mode)||modelInstalled(env.paths),"The local separation model is unavailable");
        auto input=c;
        Id group=p.addGroup(word(j,"name",c.name+" · Stems"),source.output).id;
        alias(j,group);
        for(auto key:{"track_as","clip_as"})if(j.contains(key))rows(j,key,n,n);
        auto paths=env.paths;paths.data=destination();
        auto separated=separateClip(input,paths,o,progress);
        ensure(separated.size()==n,"Incomplete separation");
        if(flag(j,"mute",true))c.muted=true;
        J items=J::array();
        // Adding a track may invalidate all previous references into p.tracks.
        for(size_t i=0;i<n;++i){
            auto& lane=p.addTrack(separated[i].name);lane.output=group;
            auto cut=Clip::audio(separated[i].src,input.start);
            cut.name=input.name+" · "+separated[i].name;cut.gain=input.gain;
            cut.fadeIn=input.fadeIn;cut.fadeOut=input.fadeOut;cut.curve=input.curve;cut.inShape=input.inShape;cut.outShape=input.outShape;
            cut.scene=input.scene<0?0:input.scene;cut.sessionOnly=input.sessionOnly;cut.follow=input.follow;
            if(j.contains("track_as"))alias({{"as",j.at("track_as")[i]}},lane.id);
            if(j.contains("clip_as"))alias({{"as",j.at("clip_as")[i]}},cut.id);
            items.push_back({{"part",optionAt(int(i),parts[int(o.mode)])},{"track",uid(lane.id)},{"clip",uid(cut.id)}});
            lane.clips.push_back(std::move(cut));
        }
        return {{"group",uid(group)},{"parts",std::move(items)}};
    }
    if(op=="clip.to_midi"||op=="clip.slice"){
        ensure(p.tracks.size()<maxTracks,"Track limit reached");
        Track t;
        if(op=="clip.slice"){
            ensure(!j.contains("count")||!j.contains("points"),"Specify either count or points");
            int root=whole(j,"root",0,127,36);
            int count=whole(j,"count",1,std::min(128-root,maxSlices),0);
            vector<double> points;
            if(j.contains("points")){
                points.push_back(0);
                for(const auto& item:rows(j,"points",0,std::min(127-root,maxSlices-1))){
                    double a=number(J{{"point",item}},"point",points.back()+.002,c.duration-.002);
                    points.push_back(a);
                }
            }else{
                auto gap=number(j,"gap_ms",2,5000,50)*.001;
                auto beats=count?Rhythm{}:detectRhythm(c,progress);
                points=slicePoints(c,beats.hits,count,gap);
            }
            ensure(root+int(points.size())<=128,"Reduce the number of slices or choose a lower root key");
            t=sliceToPads(c,p,points,root);
            if(flag(j,"mute",true))c.muted=true;
        }else{
            int mode=choice(j,"mode","melody hits",0);
            Clip pattern;
            if(mode){
                pattern=Clip::pattern(c.start,p.spanBeats(c.start,c.duration),p);
                pattern.name=c.name+" · MIDI";pattern.notes=notesForHits(detectRhythm(c,progress),p,whole(j,"key",0,127,36),c.start);
                pattern.sessionOnly=c.sessionOnly;t.instrument=Instrument::Drums;
            }else{
                auto o=tuning(j,p.key);
                o.strength=o.flatten=0;
                auto study=studyPitch(c,o,false,progress);
                pattern=study.midi(c,p,flag(j,"expression",true));
            }
            ensure(!pattern.notes.empty(),"No notes were detected");
            t.name=pattern.name;t.mute=flag(j,"mute",true);t.clips.push_back(std::move(pattern));
        }
        t.name=word(j,"name",t.name);t.color=(source.color+1)%8;t.output=source.output;
        auto& pattern=t.clips.front();
        pattern.name=t.name;pattern.scene=c.scene<0?0:c.scene;pattern.follow=c.follow;
        alias(j,t.id);
        if(j.contains("clip_as"))alias({{"as",j.at("clip_as")}},pattern.id);
        auto result=clipInfo(pattern,t.id);result["pads"]=t.pads.size();
        p.tracks.push_back(std::move(t));return result;
    }
    Id original=c.id;
    if(op=="clip.repair"){
        auto opts=repairSettings(c,j,[&](float v){progress(.15f*v);});
        float offset=opts.profile?.15f:0;
        c=restoreAudio(c,opts,env.paths,destination(),[&](float v){progress(offset+(1-offset)*v);});
    }else if(op=="clip.tune"){
        auto saved=c.tuning;
        bool mapped=saved&&saved->fits(c)&&saved->valid();
        auto previous=mapped?saved->opt:TuneOptions{};
        auto opt=tuning(j,p.key,previous);
        bool rescan=!mapped||previous.minimum!=opt.minimum||previous.certainty!=opt.certainty||
            previous.channel!=opt.channel||previous.range!=opt.range||previous.gate!=opt.gate;
        auto input=mapped&&rescan?saved->original(c):c;
        auto pitch=studyPitch(input,opt,!rescan,[&](float v){progress(v*.54f);});
        if(!rescan){pitch.map.opt=opt;pitch.correct();}
        if(j.contains("guide"))ensure(pitch.guide(track(j,"guide"),c.start,p)>0,"No matching notes on the MIDI guide track");
        if(j.contains("notes")){
            std::set<int> seen;
            for(const auto& change:rows(j,"notes",1,10000)){
                keys(change,"index target bypass");
                int i=whole(change,"index",0,int(pitch.map.notes.size())-1);
                ensure(seen.insert(i).second,"Repeated pitch note");
                auto& n=pitch.map.notes[i];
                if(change.contains("target")){
                    n.target=float(number(change,"target",std::max(0.f,n.center-24),std::min(127.f,n.center+24)));
                    n.manual=true;
                }else ensure(change.contains("bypass"),"Choose target or bypass");
                n.bypass=flag(change,"bypass",n.bypass);
            }
            pitch.correct();
        }
        c=bakeTuning(c,pitch,env.paths,destination(),[&](float v){progress(.54f+.46f*v);});
    }else if(op=="clip.untune"){
        auto map=c.tuning;
        ensure(map&&map->valid()&&map->fits(c),"The original untrimmed tuning source is unavailable");
        c=map->original(c);
    }else if(op=="clip.warp"||op=="clip.unwarp"){
        auto map=makeWarp(c,p);
        if(op=="clip.unwarp"){
            ensure(c.warp&&c.warp->valid(),"This clip has no Warp source");
            c=originalAudio(c,map);
        }else{
            map.setBeats(number(j,"beats",.01,p.between(c.start,86400),map.beats));
            map.transpose=float(number(j,"semitones",-24,24,map.transpose));map.formant=flag(j,"formants",map.formant);
            map.follow=flag(j,"follow",map.follow);
            float offset=0;
            ensure(!j.contains("strength")||j.contains("quantize"),"Strength needs a quantize step");
            if(j.contains("markers")){
                ensure(!j.contains("quantize"),"Choose explicit markers or transient quantize");
                map.markers.clear();
                for(const auto& m:rows(j,"markers",0,4096)){
                    keys(m,"source beat");
                    map.markers.push_back({number(m,"source",0,map.duration),number(m,"beat",0,map.beats)});
                }
            }else if(j.contains("quantize")){
                auto step=number(j,"quantize",1./128,16);
                auto strength=float(number(j,"strength",0,1,1));
                offset=.2f;
                auto hits=detectRhythm(originalAudio(c,map),[&](float v){progress(offset*v);});
                ensure(!hits.hits.empty(),"No transients detected");
                quantizeWarp(map,hits.hits,step,strength);
            }
            ensure(map.valid(),"Warp markers must increase on both axes between the clip edges");
            c=applyWarp(c,map,p,env.paths,destination(),[&](float v){progress(offset+(1-offset)*v);});
        }
    }else reject("Unknown audio clip operation");
    c.id=original;
    ensure(c.end()<=86400.1,"Clip exceeds the project limit");
    return clipInfo(c,source.id);
}
}
