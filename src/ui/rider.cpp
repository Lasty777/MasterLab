#include "studio.hpp"

namespace ml::ui {
void Studio::openRider(Id id){
    if(recording()){message(tr("Сначала завершите запись","End recording first"),true);return;}
    if(doc.tracks.empty()){message(tr("Добавьте аудио или инструмент","Add audio or an instrument"),true);return;}
    if(transport.playing())pause();
    if(!id)id=doc.track(rackId)||doc.group(rackId)?rackId:edit.track;
    if(!doc.track(id)&&!doc.group(id))id=doc.tracks.front().id;
    rider={};
    riderSource(id,0,edit.range()?1:0);
    show(Window::Rider);
}
void Studio::riderSource(Id id,Id guide,int range){
    stopCue();
    auto& d=rider;
    if(guide&&(id==guide||doc.memberOf(id,guide)||doc.memberOf(guide,id)))guide=0;
    if(!guide){
        for(auto& t:doc.tracks)if(t.id!=id&&!doc.memberOf(t.id,id)&&!t.mute&&t.end()>.1){
            guide=t.id;break;
        }
    }
    d.channel=id;d.guide=guide;d.scope=range;
    auto length=doc.duration();
    d.start=range==1?edit.a:range==2?doc.loopStart:0.;
    d.end=range==1?edit.b:range==2?doc.loopEnd:length;
    d.start=clamp(d.start,0.,length);
    d.end=clamp(d.end,d.start,length);
    d.left=d.start;d.span=d.end-d.start;
    d.head=edit.cursor>=d.start&&edit.cursor<d.end-.1?edit.cursor:d.start;
    d.scan.reset();d.draft.reset();d.warning.clear();d.dirty=false;
}
void Studio::riderAnalyze(){
    auto& s=rider;
    if(!s.channel||s.end<s.start+.1)return;
    if(!s.guide&&s.options.mode!=ride::Mode::Balance){s.warning=tr("Нужен второй канал","Choose a second channel");return;}
    stopCue();
    s.draft.reset();s.scan.reset();s.warning.clear();
    auto work=std::move(s);
    job(tr("Измеряю громкость по фразам","Measuring phrase levels"),[this,d=std::move(work),p=doc](const Progress& cb)mutable->Action{
        try{
            auto guide=d.options.mode==ride::Mode::Balance?0:d.guide;
            d.scan=make_shared<ride::Analysis>(ride::analyze(std::move(p),d.channel,guide,d.start,d.end,paths,[&](float v){progress(cb,v*.9f);}));
            d.draft=make_shared<ride::Result>(ride::design(*d.scan,d.options,[&](float v){progress(cb,.9f+v*.1f);}));
            d.calculated=d.options;d.dirty=false;d.left=d.scan->start;
            d.span=d.scan->end-d.scan->start;d.head=clamp(d.head,d.scan->start,std::max(d.scan->end-.1,d.scan->start));
        }catch(const Cancelled&){d.scan.reset();d.draft.reset();}
        catch(const std::exception& e){d.warning=e.what();}
        return [this,d=std::move(d)]()mutable{
            rider=std::move(d);show(Window::Rider);
        };
    });
}
void Studio::riderRebuild(){
    auto& s=rider;
    s.options.constrain();
    if(!s.scan)return;
    if(s.scan->guide!=(s.options.mode==ride::Mode::Balance?0:s.guide)){
        riderSource(s.channel,s.guide,s.scope);return;
    }
    if(s.calculated==s.options&&s.draft){s.dirty=false;return;}
    s.dirty=true;
    if(drag.key&&down&&(s.scan->bins.size()>30000||clock-s.lastUpdate<.05))return;
    s.draft=make_shared<ride::Result>(ride::design(*s.scan,s.options));
    s.calculated=s.options;s.dirty=false;s.lastUpdate=clock;
    if(cuePlay){
        if(!s.draft->ready())stopCue();
        else if(s.after)riderPlay();
    }
}
void Studio::riderPlay(){
    auto& d=rider;
    if(!d.scan||!d.draft||!d.draft->ready())return;
    auto test=doc;
    if(d.after)ride::apply(*test.bus(d.channel),*d.scan,*d.draft);
    if(d.solo)test.eachBus([&](Bus& b){b.solo=b.id==d.channel;});
    test.loop=true;test.loopStart=d.start;test.loopEnd=d.end;
    Monitor listen;
    listen.gainDb=monitor.gainDb;listen.dim=monitor.dim;listen.mute=monitor.mute;
    transport.publish(test,listen);graphDirty=true;
    if(!cuePlay||!transport.playing()){
        pauseAt=edit.cursor;cuePlay=true;
        transport.play(clamp(d.head,d.start,std::max(d.start,d.end-.02)));
        wasPlaying=true;
    }
}
void Studio::riderCommit(){
    auto& d=rider;
    riderRebuild();
    if(!d.draft||!d.draft->ready()||!d.scan||d.dirty)return;
    auto* b=doc.bus(d.channel);if(!b)return;
    Bus copy=*b;
    ride::apply(copy,*d.scan,*d.draft);
    auto id=b->id;
    stopCue();rememberChange(tr("Выравнивание громкости","Gain riding"));
    b->lanes=std::move(copy.lanes);
    close();setAutomation(id,{Target::Trim});
    message(tr("Коррекция записана в отдельную кривую · Ctrl + Z для отмены","Wrote a gain trim lane · Undo with Ctrl + Z"));
}
}
