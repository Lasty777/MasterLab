#include "session.hpp"
#include "audio/converter.hpp"
#include "audio/editing.hpp"
#include "audio/sampler.hpp"
#include "audio/multisample.hpp"
#include "audio/tuning.hpp"

namespace ml::ctl {
namespace {
constexpr string_view playModes="gate one_shot loop ping_pong";
constexpr string_view filters="off low_pass high_pass band_pass";
void update(SampleZone& o,const J& j){
    o.mode=SampleMode(choice(j,"mode",playModes,int(o.mode)));
    o.filter=SampleFilter(choice(j,"filter",filters,int(o.filter)));
    o.start=number(j,"start",0,1,o.start);o.end=number(j,"end",0,1,o.end);
    ensure(o.end-o.start>=1.e-9,"Empty sample region");
    o.loopStart=number(j,"loop_start",o.start,o.end,clamp(o.loopStart,o.start,o.end));
    o.loopEnd=number(j,"loop_end",o.start,o.end,clamp(o.loopEnd,o.start,o.end));
    if(o.loopEnd-o.loopStart<1.e-9){
        ensure(!j.contains("loop_start")&&!j.contains("loop_end"),"Empty sample loop");
        o.loopStart=o.start;o.loopEnd=o.end;
    }
    o.speed=number(j,"speed",1./32.,32,o.speed);o.reverse=flag(j,"reverse",o.reverse);
    o.crossfade=float(number(j,"crossfade",0,500,o.crossfade));
    o.gain=float(number(j,"gain",-72,24,o.gain));o.pan=float(number(j,"pan",-100,100,o.pan));
    o.tune=float(number(j,"tune",-48,48,o.tune));o.root=float(whole(j,"root",0,127,int(o.root)));
    o.attack=float(number(j,"attack",0,4000,o.attack));o.decay=float(number(j,"decay",1,9000,o.decay));
    o.sustain=float(number(j,"sustain",0,100,o.sustain));o.release=float(number(j,"release",1,9000,o.release));
    o.fadeIn=float(number(j,"fade_in",0,2000,o.fadeIn));o.fadeOut=float(number(j,"fade_out",0,2000,o.fadeOut));
    o.cutoff=float(number(j,"cutoff",20,21000,o.cutoff));o.resonance=float(number(j,"resonance",.3,12,o.resonance));
    o.velocity=float(number(j,"velocity",0,100,o.velocity));o.choke=whole(j,"choke",0,16,o.choke);
    o.constrain();
}
J describe(Id id,int key,const Pad& pad){
    auto& z=pad.zone;
    J v={{"track",uid(id)},{"type",key<0?"keyboard":"pad"},{"name",pad.name},{"source",utf8(pad.file.filename())},
        {"online",bool(pad.src)},{"duration",pad.src?pad.src->duration():0},{"stream",z.stream},{"mode",optionAt(int(z.mode),playModes)},
        {"filter",optionAt(int(z.filter),filters)},{"start",z.start},{"end",z.end},{"loop_start",z.loopStart},{"loop_end",z.loopEnd},
        {"speed",z.speed},{"reverse",z.reverse},{"crossfade",z.crossfade},{"gain",z.gain},{"pan",z.pan},{"root",int(z.root)},
        {"tune",z.tune},{"attack",z.attack},{"decay",z.decay},{"sustain",z.sustain},{"release",z.release},{"fade_in",z.fadeIn},{"fade_out",z.fadeOut},
        {"velocity",z.velocity},{"cutoff",z.cutoff},{"resonance",z.resonance},{"choke",z.choke}};
    if(key>=0)v["key"]=key;
    return v;
}
J describeLayer(Id track,int index,const SampleLayer& l){
    auto value=describe(track,-1,l);
    value.update(J{{"index",index},{"type","layer"},{"lo",l.keys.lo},{"hi",l.keys.hi},
        {"vel_lo",l.vel.lo},{"vel_hi",l.vel.hi},{"tracking",l.tracking},{"mute",l.muted},
        {"fade_key_in",l.keys.fadeIn},{"fade_key_out",l.keys.fadeOut},{"key_curve",l.keys.linear?"gain":"power"},
        {"fade_vel_in",l.vel.fadeIn},{"fade_vel_out",l.vel.fadeOut},{"vel_curve",l.vel.linear?"gain":"power"},
        {"seq_length",l.sequence},{"seq_position",l.step},{"group",l.group},{"off_by",l.offBy},
        {"on_release",l.releaseKey},{"loop_sustain",l.sustainLoop},{"quadratic",l.quadratic}});
    return value;
}
Pad keyboard(const Track& t){return {t.sampleFile,t.sampler,t.sample,utf8(t.sampleFile.stem())};}
}
J Script::samples(const J& j,const string& op){
    auto& t=track(j);editable(t.id);
    int key=whole(j,"key",0,127,-1);
    if(op=="sample.clear"){
        if(key>=0)ensure(t.pads.erase(key)>0,"Pad already empty");
        else{
            ensure(t.sampler||!t.sampleFile.empty(),"Keyboard sampler already empty");
            t.sampler.reset();t.sampleFile.clear();t.sample=SampleZone{.gain=-3.54f,.mode=SampleMode::Gate};
            if(t.instrument==Instrument::Sample)t.activate(Instrument::Keys);
        }
        return {{"track",uid(t.id)},{"key",key},{"cleared",true}};
    }
    ensure(key>=0||!j.contains("name"),"Only pad cells have names");
    Pad value;
    if(op=="sample.load"){
        auto file=sourcePath(j);
        ensure(supported(file),"Only audio or video samples are supported");
        auto stream=whole(j,"stream",0,127,0);
        auto src=importMedia(file,env.paths,progress,stream);
        value={file,src,{},utf8(file.stem())};
        if(key<0)value.zone=SampleZone{.gain=-3.54f,.mode=SampleMode::Gate};
        value.zone.stream=stream;
    }else if(j.contains("clip")){
        auto [src,c]=clip(j);
        ensure(!c.midi&&c.src,"Choose an online audio clip");
        auto single=sliceToPads(c,p,std::array<double,1>{0.});
        value=single.pads.begin()->second;
        value.name=c.name;
        if(key<0)value.zone.mode=SampleMode::Gate;
    }else if(key<0)value=keyboard(t);
    else if(auto i=t.pads.find(key);i!=t.pads.end())value=i->second;
    ensure(bool(value.src),"Load a sample or pass an audio clip ID first");
    update(value.zone,j);
    if(key>=0){
        value.name=word(j,"name",value.name);
        t.pads[key]=value;t.activate(Instrument::Pads);
    }else{
        t.sampler=value.src;t.sampleFile=value.file;t.sample=value.zone;
        t.activate(Instrument::Sample);
        value.name=utf8(t.sampleFile.stem());
    }
    return describe(t.id,key,value);
}
J Script::layers(const J& j,const string& op){
    auto& t=track(j);
    editable(t.id);
    using namespace multisample;
    int count=int(t.layers.size());
    auto room=[&](int size){ensure(size<=maxLayers,"A multisampler supports up to 1024 zones");};
    auto index=[&](const char* key){
        ensure(count>0,"No layers in the multisampler");
        return whole(j,key,0,count-1);
    };
    if(op=="layer.remove"){
        int pos=index("index");
        t.layers.erase(t.layers.begin()+pos);
        if(t.layers.empty()&&t.instrument==Instrument::Multi)t.activate(Instrument::Keys);
        return {{"track",uid(t.id)},{"removed",pos},{"layers",count-1}};
    }
    if(op=="layer.map"){
        ensure(count>0,"Add samples before mapping");
        auto layout=Layout(choice(j,"layout","auto roots chromatic velocity round_robin stack"));
        int key=whole(j,"first",0,127,60),width=whole(j,"fade",0,64,0);
        auto& layers=t.layers.edit();
        if(layout==Layout::Root||layout==Layout::Velocity)spread(layers,width,layout==Layout::Velocity);
        else{
            ensure(!j.contains("fade"),"Automatic overlap requires roots or velocity");
            multisample::arrange(layers,layout,key);
        }
        t.activate(Instrument::Multi);
        return {{"track",uid(t.id)},{"layers",count}};
    }
    if(op=="layer.import"){
        auto bank=loadSfz(sourcePath(j),env.paths,progress);
        if(flag(j,"replace",false))t.layers.clear();
        room(int(t.layers.size()+bank.layers.size()));
        int first=int(t.layers.size());
        for(auto& row:bank.layers)t.layers.push_back(std::move(row));
        t.activate(Instrument::Multi);
        return {{"track",uid(t.id)},{"layers",t.layers.size()},{"first",first},{"warnings",bank.messages}};
    }
    SampleLayer layer;
    int n=count;
    if(op=="layer.set"){
        n=index("index");layer=t.layers[n];
        auto range=[&](LayerRange& a,bool vel){
            int min=vel?1:0;
            a.lo=whole(j,vel?"vel_lo":"lo",min,127,a.lo);
            a.hi=whole(j,vel?"vel_hi":"hi",min,127,a.hi);
            ensure(a.hi>=a.lo,"Layer ends before it starts");
            a.fadeIn=whole(j,vel?"fade_vel_in":"fade_key_in",0,a.hi-a.lo,a.fadeIn);
            a.fadeOut=whole(j,vel?"fade_vel_out":"fade_key_out",0,a.hi-a.lo,a.fadeOut);
            a.linear=choice(j,vel?"vel_curve":"key_curve","power gain",int(a.linear))!=0;
        };
        range(layer.keys,false);range(layer.vel,true);
        layer.sequence=whole(j,"seq_length",1,128,layer.sequence);
        layer.step=whole(j,"seq_position",1,layer.sequence,layer.step);
        ensure(layer.step<=layer.sequence,"Sequence position exceeds length");
        layer.tracking=float(number(j,"tracking",-200,200,layer.tracking));
        layer.group=whole(j,"group",0,2147483647,layer.group);layer.offBy=whole(j,"off_by",0,2147483647,layer.offBy);
        layer.muted=flag(j,"mute",layer.muted);layer.releaseKey=flag(j,"on_release",layer.releaseKey);
        layer.sustainLoop=flag(j,"loop_sustain",layer.sustainLoop);layer.quadratic=flag(j,"quadratic",layer.quadratic);
        update(layer.zone,j);
    }else{
        room(count+1);
        if(op=="layer.load"){
            auto file=sourcePath(j);
            ensure(supported(file),"Choose audio or video");
            int stream=whole(j,"stream",0,127,0);
            auto source=importMedia(file,env.paths,progress,stream);
            int guess=guessRoot(utf8(file.stem()));
            layer=create({file,source,{.gain=-3.f,.stream=stream,.mode=SampleMode::Gate},utf8(file.stem())},guess<0?60:guess);
        }else{
            ensure(int(j.contains("clip"))+int(j.contains("copy"))+int(j.contains("key"))<=1,"Use a single source per zone");
            if(j.contains("copy")){
                layer=t.layers[index("copy")];layer.token=newId();
            }else if(j.contains("clip")){
                auto [owner,c]=clip(j);
                ensure(!c.midi&&c.src,"Choose an online audio clip");
                auto bank=sliceToPads(c,p,std::array<double,1>{0.});
                layer=create(bank.pads.begin()->second);layer.name=c.name;layer.zone.mode=SampleMode::Gate;
            }else if(j.contains("key")){
                int k=whole(j,"key",0,127);auto it=t.pads.find(k);
                ensure(it!=t.pads.end(),"The pad is empty");
                layer=create(it->second,k);layer.keys={k,k};
            }else{
                layer=create(keyboard(t),int(t.sample.root));layer.zone.attack=t.attack;layer.zone.release=t.release;
            }
            ensure(bool(layer.src),"Load a sample or pass a clip, a pad or an existing layer");
        }
        layer.zone.root=float(whole(j,"root",0,127,int(layer.zone.root)));
    }
    layer.name=word(j,"name",layer.name);
    layer.constrain();
    if(n==count)t.layers.push_back(layer);else t.layers.edit()[n]=layer;
    t.activate(Instrument::Multi);
    return describeLayer(t.id,n,layer);
}
J Script::readAudio()const{
    auto& j=request;
    auto view=word(j,"view");
    Page page(j);
    if(view=="layers"){
        auto& t=track(j,"bus");
        for(int i=0;i<int(t.layers.size());++i)if(page.next())page.values.push_back(describeLayer(t.id,i,t.layers[i]));
        auto data=page.finish(view);
        data["active"]=t.instrument==Instrument::Multi;
        return data;
    }
    if(view=="samples"){
        auto& t=track(j,"bus");
        if((t.sampler||!t.sampleFile.empty())&&page.next())page.values.push_back(describe(t.id,-1,keyboard(t)));
        for(auto& [key,pad]:t.pads)if(page.next())page.values.push_back(describe(t.id,key,pad));
        return page.finish(view);
    }
    auto [t,c]=clip(j);
    ensure(!c.midi&&c.src,"Choose an online audio clip");
    if(view=="warp"){
        auto w=makeWarp(c,p);
        for(auto& m:w.markers)if(page.next())page.values.push_back({{"source",m.source},{"beat",m.beat}});
        auto data=page.finish(view);
        data.update(J{{"clip",uid(c.id)},{"active",bool(c.warp)},{"source_seconds",w.duration},{"beats",w.beats},
            {"semitones",w.transpose},{"formants",w.formant},{"follow",w.follow}});
        return data;
    }
    auto map=c.tuning;
    ensure(map&&map->valid()&&map->fits(c),"Use measure with type pitch for a clip without saved tuning");
    int i=0;
    for(auto& note:map->notes){
        if(page.next())page.values.push_back({{"index",i},{"from",note.start()},{"to",note.end()},{"pitch",note.center},
            {"target",note.target},{"confidence",note.confidence},{"level",note.level},{"manual",note.manual},{"bypass",note.bypass}});
        ++i;
    }
    auto data=page.finish(view);
    data.update(J{{"clip",uid(c.id)},{"strength",map->opt.strength},{"flatten",map->opt.flatten},{"glide",map->opt.glide},
        {"transpose",map->opt.transpose},{"reference",map->opt.reference},{"preserve",map->opt.preserve},{"formants",map->opt.formants}});
    return data;
}
}
