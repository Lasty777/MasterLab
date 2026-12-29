#include "studio.hpp"

namespace ml::ui {
void Studio::openBalance(){
    if(recording()){message(tr("Сначала завершите запись","End recording first"),true);return;}
    if(doc.tracks.empty()||doc.duration()<.01){
        message(tr("Добавьте материал в аранжировку","Add audio or notes to the arrangement"),true);return;
    }
    if(transport.playing())pause();
    closeWriting();
    balancing={};
    if(edit.range()&&edit.a<doc.duration()-.01)balancing.scope=1;
    for(int i=0;i<int(doc.tracks.size());++i)if(doc.tracks[i].id==edit.track)balancing.selected=i;
    balanceMeasure();
}
void Studio::balanceMeasure(bool verify){
    auto& d=balancing;
    stopCue();
    if(verify&&(!d.study||d.serial!=revision||!d.plan.count))return;
    double from=verify?d.study->from:d.scope==1?edit.a:d.scope==2?doc.loopStart:0.;
    double end=verify?d.study->to:d.scope==1?edit.b:d.scope==2?doc.loopEnd:doc.duration();
    from=clamp(from,0.,doc.duration());
    if(!verify)end=clamp(end,from,doc.duration());
    if(end-from<.005){message(tr("Слишком короткий фрагмент","Region is too short"),true);return;}
    d.serial=revision;
    if(!verify){
        d.head=edit.cursor>=from&&edit.cursor<end?edit.cursor:from;
        d.scroll=0;
        d.study.reset();d.plan={};d.verified.reset();
    }
    auto work=std::move(d);
    job(verify?tr("Проверяю мастер после коррекции","Checking the adjusted master"):
               tr("Измеряю каналы и мастер","Analyzing channels and master"),
        [this,p=doc,d=std::move(work),from,end,verify](const Progress& cb)mutable->Action{
        try{
            p.capturePlugins(true);
            if(verify){
                applyBalance(p,*d.study,d.plan);
                d.verified=analyze(std::move(p),paths,{from,end},cb).wet;
            }else{
                d.study=make_shared<MixStats>(scanChannels(std::move(p),paths,{from,end},cb));
                d.selected=clamp(d.selected,0,int(d.study->channels.size())-1);
                d.config.constrain();
                if(auto* f=d.study->find(d.config.focus);!f||!f->sound.valid()||!f->audible)d.config.focus=0;
                d.plan=suggestBalance(*d.study,d.config);d.computed=d.config;
            }
        }catch(const Cancelled&){if(!verify)throw;}
        return [this,d=std::move(d)]()mutable{
            balancing=std::move(d);show(Window::Balance);
        };
    });
}
void Studio::balancePlan(){
    auto& d=balancing;
    if(!d.study)return;
    d.config.constrain();
    if(d.config!=d.computed){
        d.plan=suggestBalance(*d.study,d.config);
        d.computed=d.config;d.verified.reset();
        d.refresh=cuePlay;
    }
    if(d.refresh&&cuePlay&&(!drag.key||clock-d.published>=.06))balancePlay();
}
void Studio::balancePlay(){
    auto& d=balancing;
    if(!d.study||d.serial!=revision){stopCue();return;}
    auto preview=doc;
    if(d.after)applyBalance(preview,*d.study,d.plan);
    if(d.solo){
        auto id=d.study->channels.at(d.selected).id;
        preview.eachBus([&](Bus& b){b.solo=b.id==id;});
    }
    preview.loop=true;preview.loopStart=d.study->from;preview.loopEnd=d.study->to;
    Monitor listen;
    listen.gainDb=monitor.gainDb;listen.dim=monitor.dim;listen.mute=monitor.mute;
    if(d.match&&d.verified&&!d.solo&&d.verified->valid()&&d.study->master.wet.valid()){
        float delta=d.study->master.wet.integrated-d.verified->integrated;
        listen.gainDb+=clamp(d.after?delta:-delta,-24.f,0.f);
    }
    d.published=clock;d.refresh=false;
    transport.publish(preview,listen);graphDirty=true;
    if(!cuePlay||!transport.playing()){
        pauseAt=edit.cursor;cuePlay=true;
        transport.play(clamp(d.head,preview.loopStart,std::max(preview.loopStart,preview.loopEnd-.01)));
        wasPlaying=true;
    }
}
void Studio::balanceCommit(){
    auto& d=balancing;
    if(!d.study||!d.plan.count||d.serial!=revision)return;
    auto copy=doc;
    applyBalance(copy,*d.study,d.plan);
    int count=d.plan.count;
    stopCue();rememberChange(tr("Баланс микса","Mix balance"));
    for(auto& move:d.plan.moves)if(move.change())doc.bus(move.id)->trim=copy.bus(move.id)->trim;
    close();
    message(fmt(tr("Скорректировано каналов  %d   ·   Ctrl + Z для отмены","Adjusted %d channels   ·   Ctrl + Z to undo"),count));
}
void Studio::balanceCsv(){
    auto& d=balancing;
    if(!d.study)return;
    stopCue();
    auto folder=document.empty()?prefs.renderPath:document.parent_path();
    choose(Pick::Save,"CSV","csv",folder/path(safeName(doc.title)+" - Levels.csv"),false,
        [this,study=d.study,plan=d.plan](Files files){
            writeBalanceTable(*study,plan,files.front());
            message(tr("Таблица уровней сохранена","Saved the channel report"));
        });
}
}
