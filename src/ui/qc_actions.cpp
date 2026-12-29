#include "studio.hpp"
#include "audio/field_scan.hpp"

namespace ml::ui {
void Studio::qcReset(){
    qc={};
    qc.rules.ceiling=scanIsExport?exportCeiling:doc.ceiling;
    qc.check=inspect(report,qc.rules);
    qcFilter(-1);
    qc.serial=revision;
    qc.span=report.wet.seconds;
    qcFocus(peakTime(report.wet.peakQuarter,report.rate));
}
void Studio::qcFilter(int filter){
    qc.filter=filter;qc.rows.clear();qc.offset=0;qc.selected=-1;
    auto& list=qc.check.list;
    for(int i=0;i<int(list.size());++i)if(filter<0||int(list[i].kind)==filter)qc.rows.push_back(i);
}
void Studio::qcFocus(double t,bool jump){
    double duration=report.wet.seconds;
    if(duration<=0)return;
    qc.focus=clamp(t,0.,duration);
    qc.from=clamp(qc.focus-1.6,0.,std::max(0.,duration-4.));
    qc.to=std::min(qc.from+4.,duration);
    if(qc.focus<qc.left||qc.focus>qc.left+qc.span)qc.left=clamp(qc.focus-qc.span*.5,0.,std::max(0.,duration-qc.span));
    if(jump&&cuePlay){qcPlay();if(cuePlay)transport.seek(qc.from);}
}
void Studio::qcPlay(){
    if(recording()){message(tr("Сначала завершите запись","End recording first"));return;}
    if(report.wet.seconds<=0||qc.to-qc.from<=.001)return;
    if(!cuePlay&&transport.playing())pause();
    if(scanIsExport&&!qc.decoded){
        auto view=qc;
        auto back=returnTo;returnTo=Window::None;
        job(tr("Открываю отрендеренный файл","Opening rendered file"),
            [this,file=lastExport,view=std::move(view),back](const Progress& cb)mutable->Action{
                bool ok=true;string error;
                try{view.decoded=importMedia(file,paths,cb);}
                catch(const Cancelled&){ok=false;}
                catch(const std::exception& e){ok=false;error=e.what();}
                return [this,view=std::move(view),ok,back,error]()mutable{
                    show(Window::Report);qc=std::move(view);returnTo=back;
                    if(ok)qcPlay();else if(!error.empty())message(error,true);
                };
            });
        return;
    }
    if(!scanIsExport&&qc.serial!=revision){
        stopCue();message(tr("Микс изменён. Повторите анализ F6.","The mix changed. Run F6 again."),true);
        return;
    }
    Project p;
    if(qc.decoded){
        p.rate=qc.decoded->rate;p.master.fx.clear();
        p.addTrack("QC").clips.push_back(Clip::audio(qc.decoded));
    }else p=doc;
    p.loop=true;p.loopStart=qc.from;p.loopEnd=std::min(qc.to,p.duration());
    if(p.loopStart+.001>=p.loopEnd){message(tr("Проверьте длину файла","Check the file duration"),true);return;}
    Monitor listen;
    listen.gainDb=monitor.gainDb;listen.dim=monitor.dim;listen.mute=monitor.mute;
    listen.channel=qc.mono?Monitor::Channel::Mono:Monitor::Channel::Stereo;
    transport.publish(p,listen);graphDirty=true;
    if(!cuePlay||!transport.playing()){
        pauseAt=edit.cursor;cuePlay=true;transport.play(qc.from);
    }
}
void Studio::qcGo(bool marker){
    if(scanIsExport||report.wet.seconds<=0)return;
    if(qc.serial!=revision){message(tr("Повторите анализ после правок","Analyze the edited mix again"),true);return;}
    stopCue();
    auto when=qc.focus;
    double a=qc.from,b=qc.to;
    string name="QC";
    if(qc.selected>=0&&qc.selected<int(qc.check.list.size())){
        auto& item=qc.check.list[qc.selected];a=item.begin;b=item.end;
        name+=" · "+string(findingName(item.kind).get());
    }
    if(qc.page==3&&report.field){
        if(qc.fieldPeak>=0&&qc.fieldPeak<int(report.field->peaks.size()))
            name+=fmt(" · %.1f Hz",report.field->peaks[qc.fieldPeak].hz);
        if(qc.fieldEvent>=0&&qc.fieldEvent<int(report.field->events.size())){
            const auto& e=report.field->events[qc.fieldEvent];
            a=e.begin;b=e.end;name+=tr(" · Противофаза"," · Negative correlation");
        }
    }
    if(marker){
        rememberChange(tr("Метка проверки","Review marker"));
        doc.markers.push_back({when,name});
        std::stable_sort(doc.markers.begin(),doc.markers.end(),[](auto& a,auto& b){return a.time<b.time;});
        hasScan=true;qc.serial=revision;
        message(tr("Метка добавлена · ","Marker added · ")+timecode(when));
        return;
    }
    close();session=false;expand=false;autoFit=false;
    edit.a=a;edit.b=b;edit.allRows=true;edit.through=0;
    seek(when);
    span=clamp((b-a)*2.5,4.,28.);viewStart=std::max(0.,when-span*.4);
}
void Studio::qcSave(bool csv){
    if(cuePlay)stopCue();
    string suffix=csv?"csv":"txt";
    auto dest=scanIsExport?lastExport.parent_path():prefs.renderPath;
    auto base=scanIsExport?utf8(lastExport.stem()):safeName(doc.title);
    choose(Pick::Save,csv?"CSV":"MasterLab",suffix,dest/path(base+" - QC."+suffix),false,[this,csv](Files files){
        if(files.empty())return;
        auto dest=files.front();
        auto back=returnTo;returnTo=Window::None;
        job(tr("Записываю отчёт","Writing report"),
            [this,csv,dest,back,view=qc](const Progress& cb)mutable->Action{
                bool ok=true;string error;
                try{if(csv)saveMeasurements(report,dest,cb);else writeReport(report,dest,&view.check);}
                catch(const Cancelled&){ok=false;}
                catch(const std::exception& e){ok=false;error=e.what();}
                return [this,back,view=std::move(view),ok,error]()mutable{
                    show(Window::Report);qc=std::move(view);returnTo=back;
                    if(ok)message(tr("Отчёт сохранён","Report saved"));else if(!error.empty())message(error,true);
                };
            },csv);
    });
}
}
