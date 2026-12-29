#include "session.hpp"
#include "audio/editing.hpp"
#include "audio/fades.hpp"
#include "audio/linked.hpp"
#include "audio/rider.hpp"

namespace ml::ctl {
namespace {
void requireAudio(const Clip& c){ensure(!c.midi&&c.src,"This operation needs an online audio clip");}
void ensureSpace(const Track& t){ensure(t.clips.size()<50000,"Clip limit reached");}
void place(const Timebase& p,Track& t,Clip& c,const J& j,int defaultScene,bool defaultSession){
    c.scene=whole(j,"scene",-1,63,defaultScene);
    c.sessionOnly=flag(j,"session_only",defaultSession);
    auto* occupied=t.sceneAt(c.scene);
    ensure(!occupied||occupied->id==c.id,"This scene slot is occupied. Choose another scene");
    ensure(!c.sessionOnly||c.scene>=0,"A session-only clip needs a free scene");
    c.name=word(j,"name",c.name);
    auto target=scriptPosition(j,p,"start",c.start);
    if(j.contains("duration"))c.start=target;else c.moveTo(target,p);
    ensure(c.duration>minSpan&&c.end()<=86400,"Clip position or duration is invalid");
}
void settings(Track& t,const J& j){
    t.color=whole(j,"color",0,7,t.color);
    t.attack=float(number(j,"attack",.1,4000,t.attack));
    t.release=float(number(j,"release",1,8000,t.release));
    t.tune=float(number(j,"tune",-48,48,t.tune));
    if(j.contains("instrument")){
        auto voice=Instrument(choice(j,"instrument",instruments));
        ensure(voice!=Instrument::Poly&&voice!=Instrument::External,"Activate a generator using effect.add or effect.set");
        if(voice==Instrument::Sample)ensure(bool(t.sampler),"No sample loaded");
        t.activate(voice);
    }
}
}
J Script::timeline(const J& j,const string& op){
    auto output=[&]{
        Id target=j.contains("output")?id(j,"output"):0;
        if(target==p.master.id)target=0;
        ensure(!target||p.group(target),"Output must be master or a group");
        return target;
    };
    if(op=="id.bind"){
        ensure(j.contains("as"),"Choose an alias with as");
        int kind=choice(j,"kind","track group device clip");
        ensure((kind>=2)==j.contains("bus"),"Only a device or clip binding needs a bus");
        auto at=[&](auto& list){
            ensure(!list.empty(),"No objects of this kind");
            return list[whole(j,"index",0,int(list.size())-1)].id;
        };
        Id key=kind==0?at(p.tracks):kind==1?at(p.groups):kind==2?at(bus(j).fx):at(track(j,"bus").clips);
        alias(j,key);
        return {{"id",uid(key)},{"kind",word(j,"kind")}};
    }
    if(op=="project.set"){
        auto tempo=number(j,"bpm",30,320,p.bpm);
        auto meter=Signature{whole(j,"numerator",1,32,p.signature.numerator),whole(j,"denominator",1,32,p.signature.denominator)};
        ensure(meter.valid(),"Denominator must be 1, 2, 4, 8, 16 or 32");
        if(tempo!=p.bpm||meter!=p.signature)conform(p.rebased(tempo,meter),J{{"move_loop",false}});
        p.title=word(j,"title",p.title);
        p.target=float(number(j,"target",-36,-5,p.target));
        p.ceiling=float(number(j,"ceiling",-12,0,p.ceiling));
        p.key.root=whole(j,"root",0,11,p.key.root);
        p.key.scale=whole(j,"scale",0,scaleCount-1,p.key.scale);
        p.loop=flag(j,"loop",p.loop);
        p.loopStart=number(j,"loop_start",0,86400,p.loopStart);
        p.loopEnd=number(j,"loop_end",0,86400,p.loopEnd);
        ensure(!p.loop||p.loopEnd-p.loopStart>=.01,"Loops must last at least 10 ms");
        return overview(p);
    }
    if(op=="track.add"){
        auto out=output();
        auto& t=p.addTrack(word(j,"name",string{}));t.output=out;settings(t,j);
        alias(j,t.id);
        return {{"id",uid(t.id)},{"name",t.name},{"instrument",optionAt(int(t.instrument),instruments)}};
    }
    if(op=="track.set"){
        auto& t=track(j);editable(t.id);settings(t,j);
        return {{"id",uid(t.id)},{"instrument",optionAt(int(t.instrument),instruments)},{"attack",t.attack},{"release",t.release},{"tune",t.tune},{"color",t.color}};
    }
    if(op=="track.move"){
        auto& t=track(j);
        auto index=whole(j,"index",0,int(p.tracks.size())-1);
        auto from=int(&t-p.tracks.data());
        auto ref=t.id;
        if(from<index)std::rotate(p.tracks.begin()+from,p.tracks.begin()+from+1,p.tracks.begin()+index+1);
        if(from>index)std::rotate(p.tracks.begin()+index,p.tracks.begin()+from,p.tracks.begin()+from+1);
        return {{"id",uid(ref)},{"index",index}};
    }
    if(op=="track.remove"){
        auto& t=track(j);auto ref=t.id;
        auto row=J{{"id",uid(ref)},{"name",t.name},{"removed_clips",t.clips.size()}};
        p.tracks.erase(p.tracks.begin()+(&t-p.tracks.data()));p.pruneLinks();
        for(auto& input:p.inputs)if(input.track==ref){input.armed=false;input.track=0;}
        p.eachBus([&](Bus& b){for(auto& m:b.fx)if(m.sidechain==ref)m.sidechain=0;});
        return row;
    }
    if(op=="group.add"){
        auto& g=p.addGroup(word(j,"name",string{}),output());alias(j,g.id);
        return {{"id",uid(g.id)},{"name",g.name}};
    }
    if(op=="group.remove"){
        auto ref=id(j,"bus");
        ensure(p.group(ref),"Group not found");
        p.ungroup(ref);return {{"id",uid(ref)}};
    }
    if(op=="gain.ride"){
        auto& b=bus(j);
        int mode=choice(j,"mode","balance follow duck",0);
        auto guide=j.contains("guide")?id(j,"guide"):Id{};
        ensure((mode==0)==(guide==0),"Use a separate guide with follow or duck only");
        auto from=scriptPosition(j,p,"from",0),to=scriptPosition(j,p,"to",p.duration());
        ensure(to>from&&from>=0&&to<=p.duration()+.0001,"Invalid analysis range");
        ride::Options o;o.preset(mode==1?4:mode==2?5:0);
        o.automatic=!j.contains("target");
        o.target=float(number(j,"target",-48,-6,o.target));
        o.floor=float(number(j,"floor",-84,-18,o.floor));
        o.up=float(number(j,"up",0,24,o.up));o.down=float(number(j,"down",0,24,o.down));
        o.amount=float(number(j,"amount",0,100,o.amount));
        o.speed=float(number(j,"speed",40,4000,o.speed));o.hold=float(number(j,"hold",0,2000,o.hold));
        o.guide=float(number(j,"sensitivity",0,100,o.guide));
        o.protect=float(number(j,"protect",0,100,o.protect));
        o.headroom=float(number(j,"headroom",-12,0,o.headroom));
        o.precision=float(number(j,"precision",.02,1,o.precision));
        auto scan=ride::analyze(p,b.id,guide,from,to,env.paths,progress);
        auto result=ride::design(scan,o);
        ensure(!result.silent,"No audible source in this range");
        ensure(!result.noGuide,"No guide above the threshold");
        ride::apply(b,scan,result);
        return {{"bus",uid(b.id)},{"lane","trim"},{"points",result.correction.points.size()},
            {"active_seconds",result.activeSeconds},{"boost_db",result.boost},{"cut_db",result.cut},
            {"spread_before",result.spreadIn},{"spread_estimate",result.spreadOut}};
    }
    if(op=="return.add"){
        auto kind=j.contains("kind")?Fx(choice(j,"kind",effects)):Fx::Count;
        ensure(kind!=Fx::Arp&&kind!=Fx::Poly&&kind!=Fx::Plugin,"Use an audio effect, or omit kind for an empty rack");
        auto& b=p.addReturn(word(j,"name",string{}),kind);alias(j,b.id);
        auto result=busInfo(b,"return");
        result["shortcut"]=fmt("return_%c",'a'+int(p.returns.size())-1);
        return result;
    }
    if(op=="return.remove"){
        Id key=id(j,"bus");
        ensure(p.returnIndex(key)>=2,"Choose a return C through L");
        p.removeReturn(key);
        return {{"id",uid(key)},{"removed",true}};
    }
    if(op=="send.set"){
        auto& b=bus(j);
        ensure(p.track(b.id)||p.group(b.id),"Only tracks and groups can feed returns");
        int k=p.returnIndex(id(j,"destination"));
        ensure(k>=0,"Select a return for destination");
        auto& s=b.sends[k];
        ensure(!(j.contains("amount")&&j.contains("db")),"Choose amount or db");
        if(j.contains("db"))s.amount=toGain(float(number(j,"db",-100,0)));
        else s.amount=float(number(j,"amount",0,1,s.amount));
        s.pan=float(number(j,"pan",-1,1,s.pan));
        s.mute=flag(j,"mute",s.mute);s.pre=flag(j,"pre",s.pre);
        return {{"bus",uid(b.id)},{"destination",uid(p.returns[k].id)},{"amount",s.amount},{"pan",s.pan},{"mute",s.mute},{"pre",s.pre}};
    }
    if(op=="bus.set"){
        auto& b=bus(j);
        bool master=b.id==p.master.id,track=p.track(b.id),group=p.group(b.id);
        if(j.contains("output")||j.contains("send_a")||j.contains("send_b")||j.contains("pre_a")||j.contains("pre_b"))
            ensure(track||group,"Only tracks and groups have output sends");
        if(j.contains("output")){
            auto out=output();
            ensure(p.canRoute(b.id,out),"Invalid or cyclic output routing");b.output=out;
        }
        if(j.contains("crossfade"))ensure(master,"The crossfader belongs to the master");
        if(j.contains("delay_ms"))ensure(track,"Only tracks have track delay");
        if(j.contains("cross_group"))ensure(!master,"Master cannot join a crossfade group");
        b.name=word(j,"name",b.name);
        b.volume=float(number(j,"volume",-100,24,b.volume));
        b.trim=float(number(j,"trim",-24,24,b.trim));
        b.pan=float(number(j,"pan",-1,1,b.pan));b.width=float(number(j,"width",0,2,b.width));
        b.sends[0].amount=float(number(j,"send_a",0,1,b.sends[0].amount));b.sends[1].amount=float(number(j,"send_b",0,1,b.sends[1].amount));
        b.sends[0].pre=flag(j,"pre_a",b.sends[0].pre);b.sends[1].pre=flag(j,"pre_b",b.sends[1].pre);
        b.mute=flag(j,"mute",b.mute);b.solo=flag(j,"solo",b.solo);
        b.mono=flag(j,"mono",b.mono);b.invert=flag(j,"invert",b.invert);b.bypass=flag(j,"bypass",b.bypass);
        b.trackDelay=number(j,"delay_ms",-250,250,b.trackDelay);
        b.crossGroup=whole(j,"cross_group",-1,1,b.crossGroup);
        b.crossfade=float(number(j,"crossfade",-1,1,b.crossfade));
        if(j.contains("cross_law")){
            ensure(master,"Only the master sets a crossfader curve");
            b.crossLaw=CrossLaw(choice(j,"cross_law",crossLaws));
        }
        return busInfo(b,master?"master":track?"track":group?"group":"return");
    }
    if(op=="marker.add"){
        Marker m{scriptPosition(j,p,"time",-1),word(j,"title"),word(j,"artist",string{}),word(j,"isrc",string{},32)};
        ensure(p.markers.size()<50000,"Marker limit reached");
        auto at=std::upper_bound(p.markers.begin(),p.markers.end(),m.time,[](double t,const Marker& b){return t<b.time;});
        auto i=at-p.markers.begin();p.markers.insert(at,m);
        return {{"index",i},{"time",m.time},{"title",m.title}};
    }
    if(op=="marker.remove"){
        auto i=whole(j,"index",0,int(p.markers.size())-1);
        auto name=p.markers[i].title;p.markers.erase(p.markers.begin()+i);
        return {{"removed",name}};
    }
    if(op=="track.crossfade"){
        auto& t=track(j);editable(t.id);
        autoCrossfade(t,number(j,"seconds",.001,60));return {{"id",uid(t.id)},{"clips",t.clips.size()}};
    }
    if(op=="clip.add"){
        auto& t=track(j);editable(t.id);ensureSpace(t);
        Clip c=Clip::pattern(0,number(j,"beats",.001,864000),p);
        place(p,t,c,j,t.freeScene(),false);
        alias(j,c.id);t.clips.push_back(c);t.sort();return clipInfo(c,t.id);
    }
    auto [t,original]=clip(j);
    editable(t.id);
    auto key=original.id;
    if(op=="clip.remove"){
        auto name=original.name;
        std::erase_if(t.clips,[&](auto& c){return c.id==key;});
        return {{"id",uid(key)},{"removed",name}};
    }
    if(op=="clip.crossfade"){
        requireAudio(original);
        Clip* next=nullptr;
        if(j.contains("next"))next=t.find(id(j,"next"));
        else for(auto& c:t.clips){
            if(c.start<=original.start||c.sessionOnly||!fade::available(c))continue;
            if(!next||c.start<next->start)next=&c;
        }
        ensure(next&&next->id!=key&&next->start>=original.start&&next->src&&!next->midi&&!next->sessionOnly&&!original.sessionOnly,
               "Use two ordered arrangement audio clips on the same track");
        auto o=fade::initial(original,*next,fade::Mode::Join,p.rate);
        o.slide=flag(j,"slide",false);
        ensure(!o.slide||!j.contains("shift"),"Anchored shift and sliding cannot be combined");
        o.shiftMs=float(number(j,"shift",-86400,86400,0)*1000);
        auto max=fade::bounds(original,*next,o,p.rate).maximum();
        ensure(max>=std::max(minSpan,1./p.rate),"Insufficient audio at this join. To move the second clip, set slide=true");
        double requested=number(j,"length",std::max(minSpan,1./p.rate),86400,std::min(max,o.lengthMs*.001));
        ensure(requested<=max+.5/p.rate,"Crossfade is too long for the source handles");
        o.lengthMs=float(requested*1000);
        o.a=Curve(choice(j,"curve",curveNames,int(o.a)));
        o.bendA=float(number(j,"bend_out",-.98,.98,o.bendA));
        o.linked=!j.contains("curve_in")&&!j.contains("bend_in");
        o.b=Curve(choice(j,"curve_in",curveNames,int(o.a)));
        o.bendB=float(number(j,"bend_in",-.98,.98,-o.bendA));
        bool suggest=flag(j,"auto",false);
        ensure(!suggest||(!j.contains("curve")&&o.linked&&!j.contains("bend_out")),"Use either auto or explicit curves and bends");
        auto join=fade::prepare(original,*next,o,p,p.rate);
        ensure(join.valid&&join.b.end()<=86400,"Requested join is outside the available audio");
        fade::measure(join,o.mode,p.rate);
        if(suggest){
            o.a=fade::suggest(join);o.bendA=0;
            join=fade::prepare(original,*next,o,p,p.rate);fade::measure(join,o.mode,p.rate);
        }
        double delta=join.b.start-next->start;
        auto peers=flag(j,"linked",false);
        if(peers){
            ensure(linked::group(p,t.id,linked::Scope::Edges),"Enable linked fades on this group first");
            linked::commitFade(p,t.id,original,*next,o);
        }else fade::commit(t,join,o.mode);
        return {{"affected_tracks",peers?linked::tracks(p,t.id,linked::Scope::Edges).size():size_t(1)},{"left",clipInfo(join.a,t.id)},{"right",clipInfo(join.b,t.id)},{"from",join.from},{"to",join.to},
            {"b_start_change",delta},{"sampled_correlation",join.measured?J(join.correlation):J(nullptr)},{"sampled_peak_dbfs",toDb(join.peak)}};
    }
    if(op=="clip.split"){
        ensureSpace(t);
        auto at=number(j,"at",0,86400);
        ensure(at>original.start+minSpan&&at<original.end()-minSpan,"Split must be inside the clip");
        if(j.contains("zero_ms")){
            requireAudio(original);
            at=fade::zero(original,at,p.rate,number(j,"zero_ms",0,100)*.001);
        }
        auto right=original.section(at,original.end(),p);
        auto left=original.section(original.start,at,p);
        left.id=key;right.scene=t.freeScene();
        ensure(!right.sessionOnly||right.scene>=0,"No free scene for right section");
        alias(j,right.id);
        original=std::move(left);t.clips.push_back(right);t.sort();
        return clipInfo(right,t.id);
    }
    if(op=="clip.trim"){
        auto from=number(j,"from",original.start,original.end()),to=number(j,"to",from,original.end());
        ensure(to-from>minSpan,"Empty trim interval");
        original=original.section(from,to,p);original.id=key;
        auto row=clipInfo(original,t.id);t.sort();return row;
    }
    if(op=="clip.silence"){
        requireAudio(original);trimSilence(original,float(number(j,"threshold",-100,-3,-55)),number(j,"margin",0,3,.02),p);
        auto row=clipInfo(original,t.id);t.sort();return row;
    }
    if(op=="clip.copy"||op=="clip.set"){
        bool duplicate=op=="clip.copy";
        Track& to=j.contains("track")?track(j):t;editable(to.id);
        bool move=t.id!=to.id;
        if(duplicate||move)ensureSpace(to);
        Clip c=original;
        if(duplicate){c.id=newId();for(auto& note:c.notes.edit())note.id=newId();alias(j,c.id);}
        if(c.midi)for(auto f:{"offset","speed","reverse"})ensure(!j.contains(f),"Audio-only field on a MIDI clip");
        c.gain=float(number(j,"gain",-96,36,c.gain));c.muted=flag(j,"mute",c.muted);
        c.offset=number(j,"offset",0,86400,c.offset);c.speed=number(j,"speed",.0625,16,c.speed);
        if(!j.contains("duration")&&c.speed!=original.speed)c.duration*=original.speed/c.speed;
        c.duration=number(j,"duration",minSpan,86400,c.duration);
        c.reverse=flag(j,"reverse",c.reverse);
        c.fadeIn=float(number(j,"fade_in",0,c.duration,c.fadeIn));c.fadeOut=float(number(j,"fade_out",0,c.duration,c.fadeOut));
        if(j.contains("curve"))c.bothCurves(Curve(choice(j,"curve",curveNames)));
        if(j.contains("fade_in"))c.inShape.resetRange();
        if(j.contains("fade_out"))c.outShape.resetRange();
        if(j.contains("curve_in")||j.contains("bend_in"))
            c.fade(true,c.fadeIn,Curve(choice(j,"curve_in",curveNames,int(c.edgeCurve(true)))),float(number(j,"bend_in",-.98,.98,c.inShape.bend)));
        if(j.contains("curve_out")||j.contains("bend_out"))
            c.fade(false,c.fadeOut,Curve(choice(j,"curve_out",curveNames,int(c.edgeCurve(false)))),float(number(j,"bend_out",-.98,.98,c.outShape.bend)));
        if(c.src&&!c.midi)ensure(c.offset+c.duration*c.speed<=c.src->duration()+1.e-6,"Clip extends past source audio");
        c.constrain();
        place(p,to,c,j,duplicate||move?to.freeScene():original.scene,original.sessionOnly);
        if(move&&!duplicate)std::erase_if(t.clips,[&](auto& x){return x.id==key;});
        if(duplicate||move)to.clips.push_back(c);else original=c;
        to.sort();return clipInfo(c,to.id);
    }
    reject("Unsupported timeline operation");
}
}
