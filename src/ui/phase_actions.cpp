#include "studio.hpp"

namespace ml::ui {
void Studio::openPhase(Id target){
    if(recording()){message(tr("Сначала завершите запись","End recording first"),true);return;}
    if(doc.tracks.empty()){message(tr("Добавьте дорожку","Add a track"),true);return;}
    if(transport.playing())pause();
    alignment={};
    if(!doc.track(target))target=edit.track;
    if(!doc.track(target))target=doc.tracks.back().id;
    Id ref=0;
    for(auto& t:doc.tracks)if(t.id!=target){
        if(!ref)ref=t.id;
        if(t.end()>.04){ref=t.id;break;}
    }
    phasePair(ref,target);
    show(Window::Phase);
}
void Studio::phasePair(Id ref,Id target){
    stopCue();
    auto old=std::move(alignment);
    auto& q=alignment;q={};
    q.reference=ref;q.target=target;q.samples=old.samples;q.overlay=old.overlay;q.mono=old.mono;q.scan=old.scan;
    auto* a=doc.track(ref);auto* b=doc.track(target);
    if(!b)return;
    q.delay=b->trackDelay;q.flip=b->invert;
    if(!a)return;
    double start=edit.cursor,end=std::min(a->end(),b->end());
    if(edit.range()){start=edit.a;end=edit.b;}
    else{
        auto first=[&](Track& t){
            double time=t.end();
            for(auto& c:t.clips)if(!c.muted&&!c.sessionOnly)time=std::min(c.start,time);
            return time;
        };
        double earliest=std::max(first(*a),first(*b));
        if(start<earliest||start>end-.04)start=earliest;
    }
    q.range={start,std::max(start,std::min(start+PhaseSignals::limit,end))};
}
void Studio::phaseRun(bool play){
    if(!doc.track(alignment.reference)||!doc.track(alignment.target))return;
    if(play&&alignment.audio.after){phasePlay();return;}
    stopCue();
    auto title=play?tr("Готовлю сравнение A/B","Rendering A/B comparison"):tr("Сравниваю форму сигналов","Comparing waveforms");
    job(title,[this,s=std::move(alignment),data=doc,play](const Progress& cb)mutable->Action{
        try{
            s.warning.clear();
            if(play&&s.signals){
                s.audio=previewPhase(*s.signals,s.delay,s.flip,cb);
                return [this,s=std::move(s)]()mutable{
                    alignment=std::move(s);show(Window::Phase);phasePlay();
                };
            }
            if(!s.signals){
                auto pair=phaseSignals(std::move(data),s.reference,s.target,paths,s.range,[&](float v){progress(cb,.65f*v);});
                s.signals=make_shared<const PhaseSignals>(std::move(pair));
            }
            auto compare=measurePhase(*s.signals,s.scan,[&](float v){progress(cb,.65f+.35f*v);});
            if(compare.confident){s.delay=compare.delayMs;s.flip=compare.invert;s.audio={};}
            s.result=make_shared<const PhaseResult>(std::move(compare));
        }catch(const Cancelled&){}
        catch(const std::exception& e){s.warning=e.what();}
        return [this,s=std::move(s)]()mutable{
            alignment=std::move(s);show(Window::Phase);phaseFit();
        };
    });
}
void Studio::phaseFit(){
    auto& q=alignment;
    if(!q.signals)return;
    auto& data=*q.signals;
    int peak=0;float best=0;
    for(int i=1;i<data.length;++i){
        auto pos=data.padding+i;
        float strength=((*data.a)[pos]-(*data.a)[pos-1]).peak();
        if(strength>best){best=strength;peak=i;}
    }
    q.span=std::min<double>(data.length,doc.rate*.012);
    q.left=clamp(peak+data.baseMs*doc.rate*.001-q.span*.5,0.,std::max(0.,data.length-q.span));
}
void Studio::phaseEdit(double ms,bool inverted){
    auto& q=alignment;ms=clamp(ms,-250.,250.);
    if(q.delay==ms&&q.flip==inverted)return;
    if(cuePlay)q.head=transport.position();
    stopCue();q.delay=ms;q.flip=inverted;q.audio={};
}
void Studio::phasePlay(){
    auto& q=alignment;auto& pair=q.audio;
    if(!pair.before||!pair.after)return;
    Project test;test.rate=doc.rate;test.master.fx.clear();test.loop=true;
    test.addTrack("A").clips.push_back(Clip::audio(pair.before));test.ref().src=pair.after;test.loopEnd=test.duration();
    Monitor listen;
    listen.mode=q.listen==0?Monitor::Mode::Master:q.listen==1?Monitor::Mode::Reference:Monitor::Mode::CodecDiff;
    listen.channel=q.mono?Monitor::Channel::Mono:Monitor::Channel::Stereo;
    listen.gainDb=monitor.gainDb;listen.dim=monitor.dim;listen.mute=monitor.mute;
    transport.publish(test,listen);graphDirty=true;
    if(!cuePlay||!transport.playing()){
        pauseAt=edit.cursor;cuePlay=true;
        transport.play(clamp(q.head,0.,std::max(0.,test.loopEnd-.001)));
    }
}
}
