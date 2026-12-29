#include "studio.hpp"

namespace ml::ui {
void Studio::openTune(){
    if(recording()){message(tr("Сначала завершите запись","End recording first"),true);return;}
    auto* c=current();
    if(!c||!c->src||c->midi||!track()||track()->frozen||c->duration<.04){
        message(tr("Выберите аудиоклип от 40 мс на незамороженной дорожке","Choose an audio clip over 40 ms on an unfrozen track"),true);return;
    }
    if(transport.playing())pause();
    tune={};tune.scan.key=doc.key;
    tuneJob(TuneTask::Open);
}
void Studio::tuneJob(TuneTask task){
    if(!current())return;
    stopCue();
    auto title=task==TuneTask::Apply?tr("Корректирую высоту","Rendering pitch edits"):
        task==TuneTask::Compare?tr("Готовлю сравнение A/B","Rendering A/B comparison"):tr("Определяю высоту звука","Detecting pitches");
    job(title,[this,s=std::move(tune),c=*current(),task](const Progress& cb)mutable->Action{
        try{
            s.warning.clear();
            if(task==TuneTask::Apply){
                auto result=bakeTuning(c,*s.study,paths,paths.data/"Processed",cb);
                return [this,result=std::move(result)]()mutable{
                    editClip(result.id,tr("Коррекция высоты","Pitch correction"),[&](Clip& clip){clip=std::move(result);});
                    message(tr("Высота изменена. Повторная правка · Ctrl Shift W","Pitch edited. Reopen with Ctrl Shift W"));
                };
            }
            if(task==TuneTask::Compare){
                auto duration=s.study->map.duration;
                double from=clamp(s.head-.65,0.,std::max(0.,duration-12.));
                s.preview=auditionTuning(*s.study,{from,std::min(duration,from+12.)},paths,cb);
                s.head=clamp(s.head,from,std::max(from,s.preview.end-.03));
            }else{
                bool again=task==TuneTask::Rescan;
                if(again)c=s.study->map.original(c);
                s.study=make_shared<PitchStudy>(studyPitch(c,s.scan,!again,cb));
                s.scan=s.study->map.opt;s.preview={};s.past.clear();s.future.clear();s.changed=again;
                s.selected=s.study->map.notes.empty()?-1:0;
                s.head=s.selected>=0?s.study->map.notes.front().start():0;
                s.tab=s.selected<0?1:0;
            }
            return [this,s=std::move(s),task]()mutable{
                tune=std::move(s);show(Window::Tune);
                if(task==TuneTask::Compare)tunePlay();else tuneFit(false);
            };
        }catch(const Cancelled&){}
        catch(const std::exception& e){s.warning=e.what();}
        return [this,s=std::move(s)]()mutable{
            if(s.study){tune=std::move(s);show(Window::Tune);}
            else if(!s.warning.empty())message(s.warning,true);
        };
    });
}
void Studio::tunePlay(){
    auto& q=tune;
    auto& p=q.preview;
    if(!p.before||q.head<p.start||q.head>=p.end-.001){tuneJob(TuneTask::Compare);return;}
    Project test;test.rate=doc.rate;test.master.fx.clear();test.loop=true;
    test.addTrack("A").clips.push_back(Clip::audio(p.before));test.ref().src=p.after;test.loopEnd=test.duration();
    Monitor listen;
    listen.mode=q.compare==0?Monitor::Mode::Master:q.compare==1?Monitor::Mode::Reference:Monitor::Mode::CodecDiff;
    listen.gainDb=monitor.gainDb;listen.dim=monitor.dim;listen.mute=monitor.mute;
    transport.publish(test,listen);graphDirty=true;
    if(!cuePlay||!transport.playing()){
        pauseAt=edit.cursor;cuePlay=true;
        transport.play(clamp(q.head-p.start,0.,std::max(0.,test.loopEnd-.001)));
    }
}
void Studio::tuneMIDI(){
    if(!current()||doc.tracks.size()>=maxTracks){message(tr("Слишком много дорожек","Track limit reached"),true);return;}
    auto result=tune.study->midi(*current(),doc,tune.expression);
    if(result.notes.empty()){message(tr("Нет активных нот","No active notes"),true);return;}
    auto n=result.notes.size();close();
    rememberChange(tr("Мелодия в MIDI","Melody to MIDI"));
    auto& track=doc.addTrack(result.name);
    track.instrument=Instrument::Keys;track.mute=true;
    if(result.scene<0)result.scene=0;
    track.clips.push_back(std::move(result));
    edit.clear();selectClip(track.clips[0].id,true);
    laneScroll=std::max(0,int(doc.tracks.size())-std::max(1,int(laneArea.h/laneH)));
    tabId=Tab::Piano;expand=false;
    message(fmt(tr("MIDI · %zu нот. Снимите M для прослушивания.","MIDI · %zu notes. Unmute with M to listen."),n));
}
void Studio::tuneOriginal(){
    auto* c=current();if(!c||!c->tuning||!c->tuning->src||!c->tuning->fits(*c))return;
    auto old=c->tuning->original(*c);close();
    editClip(old.id,tr("Вернуть высоту исходника","Restore original pitch"),[&](Clip& clip){clip=std::move(old);});
}
void Studio::tuneFit(bool all){
    auto& s=tune;auto& m=s.study->map;
    s.length=all?m.duration:std::min(m.duration,9.);
    s.left=all?0.:clamp(s.head-s.length*.17,0.,m.duration-s.length);
    float low=128,high=-1;
    for(auto& note:m.notes)if(note.end()>s.left&&note.start()<s.left+s.length){
        float target=note.target+m.opt.transpose;
        low=std::min({low,note.center,target});high=std::max({high,note.center,target});
    }
    if(low>high){low=54;high=66;}
    s.center=std::round((low+high)*.5f-m.opt.offset());
    s.bars=clamp(int(high-low+7),15,52);
}
void Studio::tuneSelect(int i,bool moveHead){
    auto& s=tune;auto& m=s.study->map;
    if(m.notes.empty())return;
    s.selected=clamp(i,0,int(m.notes.size())-1);
    auto& n=m.notes[s.selected];
    if(!moveHead)return;
    s.head=n.start();
    if(s.head<s.left||s.head>=s.left+s.length-.1)
        s.left=clamp(s.head-.1*s.length,0.,m.duration-s.length);
    if(std::abs(n.target-m.opt.offset()-s.center)>.4*s.bars)s.center=std::round(n.target-m.opt.offset());
    if(cuePlay){
        if(s.head>=s.preview.start&&s.head<s.preview.end-.001)transport.seek(s.head-s.preview.start);
        else stopCue();
    }
}
void Studio::tuneRemember(){
    auto& s=tune;auto& m=s.study->map;
    size_t max=clamp<size_t>(250000/std::max<size_t>(1,m.notes.size()),2,48);
    if(s.past.size()>=max)s.past.erase(s.past.begin());
    s.past.push_back({m.opt,m.notes,s.selected});s.future.clear();
}
void Studio::tuneUpdate(){
    stopCue();tune.warning.clear();tune.preview={};
    tune.study->correct();tune.changed=true;
}
void Studio::tuneHistory(bool forward){
    auto& s=tune;auto& m=s.study->map;
    auto& src=forward?s.future:s.past;
    if(src.empty())return;
    auto& dst=forward?s.past:s.future;
    dst.push_back({m.opt,std::move(m.notes),s.selected});
    auto change=std::move(src.back());src.pop_back();
    m.notes=std::move(change.notes);m.opt=change.opt;s.selected=change.index;
    tuneUpdate();tuneSelect(s.selected,true);
}
void Studio::tuneGuide(R pos){
    Choices choices;
    for(auto& track:doc.tracks)if(std::any_of(track.clips.begin(),track.clips.end(),[](auto& c){return c.midi&&!c.muted&&!c.sessionOnly&&!c.notes.empty();})){
        choices.emplace_back(track.name,[this,id=track.id]{
            auto* t=doc.track(id);
            if(!t||!current())return;
            tuneRemember();
            auto n=tune.study->guide(*t,current()->start,doc);
            if(n){tuneUpdate();tuneFit(false);message(fmt(tr("Согласовано с MIDI · %d","Aligned to MIDI · %d"),n));}
            else{tune.past.pop_back();message(tr("Нет пересечения по времени или разница больше двух октав","No overlapping notes within two octaves"),true);}
        },ic::Piano);
    }
    if(choices.empty())message(tr("Добавьте MIDI-партию в аранжировку","Add a MIDI part to the arrangement first"));
    else pop(std::move(choices),pos,239);
}
}
