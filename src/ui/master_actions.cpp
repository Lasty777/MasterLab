#include "studio.hpp"

namespace ml::ui {
void Studio::openAssistant(){
    if(recording()){message(tr("Сначала завершите запись","End recording first"));return;}
    if(doc.duration()<.4){message(tr("Добавьте в аранжировку хотя бы 400 мс звука","Add at least 400 ms of audio to the arrangement"),true);return;}
    if(transport.playing())pause();
    assistant={};assistant.config.target=doc.target;assistant.config.ceiling=doc.ceiling;
    calculateMaster(true);
}
void Studio::calculateMaster(bool first){
    if(cuePlay)stopCue();
    auto next=assistant;
    next.result.reset();next.wave.clear();
    first=first||!next.study||next.serial!=revision;
    std::optional<Project> project;
    if(first){
        next.study.reset();next.serial=revision;
        next.from=edit.range()?clamp(edit.a,0.,doc.duration()):0;
        next.to=edit.range()?clamp(edit.b,next.from,doc.duration()):0;
        next.autoLoop=next.to-next.from<.35;
        project=doc;
    }
    job(first?tr("Измеряю микс и готовлю вариант мастера","Measuring the mix and preparing a master"):
            tr("Проверяю новый вариант","Checking the revised master"),
        [this,next=std::move(next),source=std::move(project)](const Progress& cb)mutable{
            float part=source?.47f:0;
            if(source){
                next.study=make_shared<MasterStudy>(measureMaster(std::move(*source),paths,[&](float x){progress(cb,x*part);}));
                if(next.autoLoop){
                    double end=next.study->before->duration();
                    next.from=clamp(next.study->loudest-7.,0.,std::max(0.,end-12.));
                    next.to=std::min(end,next.from+12.);
                }
                next.head=next.from;
            }
            next.result=make_shared<MasterResult>(makeMaster(*next.study,next.config,paths,[&](float x){progress(cb,part+(1-part)*x);}));
            next.config=next.result->options;
            return [this,next=std::move(next)]()mutable{
                assistant=std::move(next);show(Window::Assistant);
            };
        });
}
void Studio::assistantPlay(){
    auto& view=assistant;
    if(!view.result||view.config!=view.result->options||!view.study||view.serial!=revision)return;
    const auto& original=*view.study;
    auto& variant=*view.result;
    Project test;test.rate=original.before->rate;test.master.fx.clear();
    auto& track=test.addTrack("A");
    auto& clip=track.clips.emplace_back(Clip::audio(original.before));
    test.ref().src=variant.after;
    // Match to the quieter version. Identical gain changes apply when
    // switching to the null signal. Monitoring never changes the rack.
    if(view.match){
        float delta=original.original.wet.integrated-variant.report.wet.integrated;
        clip.gain=clamp(-delta,-72.f,0.f);test.ref().gain=clamp(delta,-72.f,0.f);
    }
    test.loop=true;test.loopStart=view.from;test.loopEnd=view.to;
    Monitor out;out.mode=view.mode==0?Monitor::Mode::Master:view.mode==1?Monitor::Mode::Reference:Monitor::Mode::CodecDiff;
    out.gainDb=monitor.gainDb;out.mute=monitor.mute;out.dim=monitor.dim;out.channel=monitor.channel;
    transport.publish(test,out);graphDirty=true;
    if(!transport.playing()||!cuePlay){
        if(view.head<view.from||view.head>=view.to)view.head=view.from;
        pauseAt=edit.cursor;cuePlay=true;transport.play(view.head);
    }
}
void Studio::assistantApply(){
    if(!assistant.result||!assistant.study||assistant.result->options!=assistant.config||assistant.serial!=revision||assistant.result->over)return;
    auto view=assistant;
    stopCue();
    Project updated=doc;
    applyMaster(updated,*view.study,*view.result);
    rememberChange(tr("Мастеринг с проверкой","Verified master"));
    doc.master.fx=std::move(updated.master.fx);doc.target=updated.target;doc.ceiling=updated.ceiling;
    report=view.result->report;hasScan=true;scanIsExport=false;
    if(report.wet.valid()&&report.dry.valid())monitor.matchDb=clamp(report.wet.integrated-report.dry.integrated,-36.f,24.f);
    close();focusBus(0,true);
    int n=view.study->keep;
    if(n>=0&&n<int(doc.master.fx.size())){focusFx(doc.master.fx[n].id);rackScroll=std::max(0,n-1);}
    message(tr("Мастер обновлён · ","Master updated · ")+report.summary(),false,5);
}
}
