#include "studio.hpp"
#include "audio/space.hpp"
#include "audio/field_scan.hpp"
namespace ml::ui {
void Studio::setReference(const Analysis& referenceAnalysis){
    auto& freq=graphicHz;
    for(int i=0;i<HistoryMeter::bins;++i){
        float f=HistoryMeter::freq(float(i)/(HistoryMeter::bins-1));
        int j=clamp(int(std::upper_bound(freq.begin(),freq.end(),f)-freq.begin()),1,19);
        auto k=clamp((f-freq[j-1])/(freq[j]-freq[j-1]),0.f,1.f);
        meters.reference[i]=std::lerp(referenceAnalysis.spectrum[j-1],referenceAnalysis.spectrum[j],k)+doc.ref().gain;
    }
    meters.hasReference=true;
}
void Studio::analyzeMix(bool autoLevel,bool match){
    if(recorder.active()||recordMidi||recordingSession)return;
    if(doc.duration()<=0){message(tr("Сначала добавьте материал на таймлайн","Add material to the arrangement first"),true);return;}
    if(doc.missingPlugins()){info(tr("Отключённые плагины","Unavailable plug-ins"),tr("Переподключите или удалите недоступные плагины перед анализом.","Reconnect or remove unavailable plug-ins before measuring."));return;}
    Range comparison=match&&matchRange&&edit.range()?Range{edit.a,edit.b}:Range{};
    stop();
    job(match?tr("Сравниваю спектры","Matching spectra"):autoLevel?tr("Настраиваю и проверяю уровень","Adjusting and checking loudness"):tr("Измеряю громкость","Measuring loudness"),
        [this,data=doc,autoLevel,match,comparison](const Progress& cb)mutable{
            data.capturePlugins(true);
            float first=autoLevel?.27f:match?.48f:1.f;
            auto measure=[&](Range span,const Progress& step,bool detail){
                std::unique_ptr<FieldScan> field;
                Sink capture;
                if(detail){
                    field=std::make_unique<FieldScan>(data.rate);
                    capture=[&](std::span<const Frame> signal){field->add(signal);};
                }
                auto result=analyze(data,paths,span,step,capture);
                if(field)result.field=field->finish();
                return result;
            };
            auto scan=measure(comparison,[&](float v){progress(cb,v*first);},!autoLevel&&!match);
            if(autoLevel){
                for(int trial=0;trial<3;++trial){
                    autoMaster(data,scan);
                    auto range=[&](float v){progress(cb,first+(1-first)*(trial+v)/3);};
                    scan=measure({},range,true);
                    if(std::abs(data.target-scan.wet.integrated)<.15f||scan.wet.truePeak>data.ceiling+.3f)break;
                }
            }
            if(match){
                auto ref=referenceTarget(data,matchMany);
                auto eq=matchEqualizer(scan,ref,matchAmount,int(matchSmooth),matchLimit,matchLow,matchHigh);
                auto& fx=data.master.fx;
                if(fx.size()>=maxSlots)throw Error(tr("Мастер-цепь заполнена","Master rack is full"));
                fx.insert(!fx.empty()&&!fx.back().parent&&fx.back().type==Fx::Limiter?fx.end()-1:fx.end(),std::move(eq));
                scan=measure({},[&](float v){progress(cb,.48f+.52f*v);},true);
            }
            progress(cb,1);
            return [this,scan=std::move(scan),fx=std::move(data.master.fx),autoLevel,match]()mutable{
                if(autoLevel||match){
                    rememberChange(autoLevel?tr("Автоуровень","Auto level"):"Match EQ");
                    doc.master.fx=std::move(fx);focusBus(0,true);
                    int idx=int(doc.master.fx.size())-1;
                    if(match&&idx>0&&!doc.master.fx[idx].parent&&doc.master.fx[idx].type==Fx::Limiter)--idx;
                    if(idx>=0)focusFx(doc.master.fx[idx].id);
                }
                report=std::move(scan);hasScan=true;scanIsExport=false;
                if(report.dry.valid()&&report.wet.valid())monitor.matchDb=clamp(report.wet.integrated-report.dry.integrated,-36.f,24.f);
                show(Window::Report);
            };
        });
}
void Studio::initExport(){
    settings={};settings.format=prefs.format;settings.rate=doc.rate;settings.verify=prefs.verify;
    settings.dither=prefs.dither;settings.shaped=prefs.shaped;settings.guard=prefs.guard;settings.span.tail=prefs.tail;
    exportMode=doc.duration()>0?0:2;exportRegion=0;
    exportTarget=doc.target;exportCeiling=doc.ceiling;
}
void Studio::startExport(){
    if(recorder.active()||recordMidi||recordingSession){message(tr("Завершите запись","Finish recording first"));return;}
    show(Window::Export);
}
void Studio::exportPanel(R b){
    auto format=formats[settings.format];
    auto nav=b.top(35);
    const char* names[]={tr("Мастер","Master"),tr("Стемы","Stems"),tr("Пакет","Batch"),tr("Маркеры","Markers"),tr("Группы","Groups"),tr("Возвраты","Returns")};
    const char* sym[]={ic::AudioWaveform,ic::Rows3,ic::Files,ic::Flag,ic::FolderTree,ic::CornerDownRight};
    for(int i=0;i<6;++i){
        float w=nav.w/6;
        if(button(nav.sub(i*w,0,w-6,35),sym[i],names[i],i==4&&doc.groups.empty()?Disabled:exportMode==i?Active:Fill,
                  i==4?tr("Экспорт групп. Настройте их клавишей F3","Set up groups with F3 before exporting"):"",13)){
            exportMode=i;if(i==2||i==3)exportRegion=0;
        }
    }
    R left{b.x,b.y+54,(b.w-43)/2,b.h-131};
    R right=left.shift(left.w+43);
    box({left.right()+21,left.y,1,left.h},pal.line);
    auto fieldLabel=[&](R r,float y,const char* s){
        text(r.sub(0,y,r.w,19),s,13,pal.muted,Strong);
        return r.sub(0,y+23,r.w,33);
    };
    R f=fieldLabel(left,0,tr("Формат файла","File format"));
    if(select(f,format.name)){
        vector<string> names;for(auto& it:formats)names.emplace_back(it.name);
        options(f,names,settings.format,[this](int i){settings.format=i;});
    }
    R rate=fieldLabel(left,72,tr("Частота дискретизации","Sample rate"));
    bool encoded=limitedRates(settings.format);
    auto sr=formatRate(settings.format,settings.rate);
    if(!format.fixedRate){
        if(select(rate,fmt("%d Hz",sr))){
            Choices list;
            for(int rate:{32000,44100,48000,88200,96000,176400,192000}){
                if(encoded&&rate!=44100&&rate!=48000)continue;
                list.emplace_back(fmt("%d Hz",rate),[this,rate]{settings.rate=rate;},nullptr,rate==doc.rate?tr("Проект","Project"):"",rate==sr);
            }
            pop(std::move(list),rate);
        }
    }else button(rate,nullptr,fmt("%d Hz",sr),Subtle);
    R range=fieldLabel(left,144,exportMode==2?tr("Исходники","Source files"):tr("Диапазон","Render range"));
    settings.span.start=settings.span.end=0;
    if(exportMode==2){
        if(button(range,ic::Files,batchFiles.empty()?tr("Выбрать файлы…","Choose files…"):fmt(tr("Файлов · %d","Files · %d"),int(batchFiles.size())),Fill)){
            choose(Pick::Open,tr("Медиафайлы","Media"),mediaFilter(),prefs.mediaPath,true,[this](Files files){batchFiles=std::move(files);});
        }
    }else if(exportMode==3){
        button(range,ic::Flag,fmt(tr("Маркеров · %d","Markers · %d"),int(doc.markers.size())),Subtle);
    }else{
        const char* items[]={tr("Весь проект","Whole arrangement"),tr("Выделение","Selection"),tr("Цикл","Loop"),tr("По границам клипа","Clip boundaries")};
        if(select(range,items[exportRegion])){
            Choices list;
            for(int i=0;i<4;++i)list.emplace_back(items[i],[this,i]{exportRegion=i;},nullptr,"",i==exportRegion,
                (i==1&&!edit.range())||(i==2&&doc.loopEnd<=doc.loopStart)||(i==3&&(!current()||current()->sessionOnly)));
            pop(std::move(list),range);
        }
        if(exportRegion==1){settings.span.start=edit.a;settings.span.end=edit.b;}
        if(exportRegion==2){settings.span.start=doc.loopStart;settings.span.end=doc.loopEnd;}
        if(exportRegion==3&&current()){settings.span.start=current()->start;settings.span.end=current()->end();}
    }
    R tail=fieldLabel(left,216,tr("Добавить хвост эффектов","Include effect tail"));
    if(select(tail,fmt(tr("%.1f с","%.1f s"),settings.span.tail))){
        Choices rows;
        double hint=effectTail(doc,exportRegion!=0||exportMode!=0);
        rows.emplace_back(tr("По эффектам","Estimate from FX"),[this,hint]{settings.span.tail=hint;},ic::WandSparkles,fmt(tr("%.1f с","%.1f s"),hint));
        for(float t:{0.f,.5f,1.f,2.f,3.f,5.f,8.f,10.f,15.f,30.f})rows.emplace_back(fmt(tr("%.1f с","%.1f s"),t),[this,t]{settings.span.tail=t;},nullptr,"",settings.span.tail==t);
        pop(std::move(rows),tail);
    }
    if(exportMode<2||exportMode>=4){
        double seconds=(settings.span.end>settings.span.start?settings.span.end:doc.duration())-settings.span.start+settings.span.tail;
        text(left.sub(0,291,left.w,26),timecode(seconds)+"    ·    Stereo",13,pal.muted,Mono);
    }
    toggle(right.top(33),tr("Нормализация по LUFS","Loudness normalization"),settings.normalize);
    R target=right.sub(0,44,right.w,32);
    text(target.left(target.w-116),tr("Цель LUFS-I","Target LUFS-I"),14,pal.text);
    field(target.end(111),exportTarget,valueParam("LUFS",-36,-5,-14,.1f,Unit::LUFS),false,{},pal.accent,false);
    R ceiling=target.shift(0,41);
    text(ceiling.left(ceiling.w-116),tr("Потолок dBTP","Ceiling dBTP"),14,pal.text);
    field(ceiling.end(111),exportCeiling,valueParam("dBTP",-12,0,-1,.1f,Unit::TruePeak),false,{},pal.gold,false);
    if(!settings.normalize)toggle(right.sub(0,126,right.w,35),tr("Защита True Peak","True peak protection"),settings.guard);
    else text(right.sub(0,126,right.w,35),tr("Лимитер True Peak включён","True peak limiter enabled"),14,pal.mint,Strong);
    bool dither=settings.format==0||settings.format==1||settings.format==3||settings.format==4||settings.format==10||settings.format==11;
    if(dither){
        auto row=right.sub(0,168,right.w,32);
        text(row.left(row.w-154),tr("Дизеринг","Dither"),14,pal.text);
        const vector<string> names={tr("Нет","Off"),"TPDF",tr("TPDF · форма","TPDF · shaped")};
        auto box=row.end(150);
        int index=settings.dither?1+int(settings.shaped):0;
        if(select(box,names[index],tr("Формирование шума сдвигает часть энергии к высоким частотам","Noise shaping shifts energy towards higher frequencies")))
            options(box,names,index,[this](int i){settings.dither=i!=0;settings.shaped=i==2;});
    }
    else text(right.sub(0,168,right.w,35),tr("Без дополнительного дизеринга","No additional dither"),13,pal.muted);
    toggle(right.sub(0,210,right.w,35),tr("Измерить готовый файл","Measure exported file"),settings.verify,
        tr("При нормализации или защите True Peak повторить кодирование с запасом, если в готовом файле превышен потолок",
           "With normalization or true peak protection, re-encode at a lower level if the decoded result exceeds the ceiling"));
    toggle(right.sub(0,252,right.w,35),tr("Сохранить отчёт TXT","Save TXT report"),settings.report);
    box(b.foot(66).top(1),pal.line);
    const char* descriptions[]={tr("Экспорт с мастер-цепью. Настройки прослушивания не влияют на результат.","Includes the master rack. Monitoring controls have no effect on export."),
        tr("Каждая дорожка отдельно, с обработкой канала, без посылов и мастера.","Individual tracks with channel processing, without sends or the master rack."),
        tr("Каждый исходник пройдёт через мастер-цепь текущего проекта.","Each input file goes through the current master rack."),
        tr("От каждого маркера до следующего или до конца проекта.","From each marker to the next or to the end of the project."),
        tr("Каждая группа, включая вложенные, отдельным файлом с её эффектами, без возвратов и мастера.","One file for each group, including nested groups, with its devices and without returns or the master."),
        tr("Каждый активный возврат отдельным файлом с его эффектами. Мастер отключён.","One file per active return, with its own effects. Master processing is bypassed.")};
    bool queueMode=exportMode==0||exportMode==2;
    bool hardware=exportMode!=2&&std::any_of(doc.tracks.begin(),doc.tracks.end(),[](auto& t){
        return !t.mute&&!t.frozen&&t.midiOut.enabled()&&std::any_of(t.clips.begin(),t.clips.end(),[](auto& c){return c.midi&&!c.muted;});
    });
    const char* explanation=hardware?tr("Звук внешнего MIDI-инструмента попадает в экспорт только с записанной аудиодорожки.",
                                 "Only recorded audio from external MIDI devices will be included."):descriptions[exportMode];
    paragraph(b.foot(49).left(b.w-(queueMode?350:220)),explanation,queueMode?13:14,hardware?pal.gold:pal.muted);
    if(queueMode&&button(b.foot(43).end(337).left(130),ic::ListMusic,tr("В очередь","Queue"),Fill,
            tr("Открыть фоновый экспорт с этими настройками","Open background export with these settings"),14)){
        openQueue(true);return;
    }
    auto go=b.foot(43).end(198);
    bool ready=exportMode==2?!batchFiles.empty():doc.duration()>0&&(exportMode!=3||!doc.markers.empty());
    if(button(go,ic::Upload,exportMode?tr("Выбрать папку","Choose folder"):tr("Экспортировать","Export"),ready?Primary:Disabled,{},14)){
        if(doc.missingPlugins()){info(tr("Утеряны плагины","Missing plug-ins"),tr("Переподключите или удалите отсутствующие плагины.","Reconnect or remove unavailable plug-ins."));return;}
        string suffix=format.suffix;
        if(exportMode==0){
            auto file=prefs.renderPath/path(safeName(doc.title)+" - Master"+suffix);
            choose(Pick::Save,format.name,suffix.substr(1),file,false,[this,suffix](Files files){
                Path dest=files.front();if(ext(dest)!=suffix)dest+=path(suffix);
                if(dest!=files.front()&&fs::exists(dest))ask(tr("Заменить файл?","Replace file?"),utf8(dest),[this,dest]{render(dest);},tr("Заменить","Replace"));
                else render(dest);
            });
        }else choose(Pick::Folder,"","",prefs.renderPath,false,[this](Files files){render(files.front());});
    }
}
void Studio::render(Path file){
    stop();
    prefs.renderPath=exportMode?file:file.parent_path();
    job(tr("Экспорт аудио","Exporting audio"),[this,file,data=doc,mode=exportMode,opts=settings](const Progress& cb)mutable->Action{
        data.capturePlugins(true);
        data.target=exportTarget;data.ceiling=exportCeiling;
        if(!mode){
            auto result=exportMix(std::move(data),paths,file,opts,cb);
            return [this,file,a=std::move(result)]()mutable{
                lastExport=file;report=std::move(a);scanIsExport=hasScan=true;show(Window::Report);
            };
        }
        Multiple result;
        if(mode==1)result=exportTracks(std::move(data),paths,file,opts,cb);
        if(mode==5){
            result=exportReturns(std::move(data),paths,file,opts,cb);
            if(!result.count&&result.errors.empty())throw Error(tr("Сначала настройте посылы · Ctrl Alt S","Set up sends first · Ctrl Alt S"));
        }
        if(mode==4)result=exportGroups(std::move(data),paths,file,opts,cb);
        if(mode==2)result=batchMaster(batchFiles,std::move(data),paths,file,opts,cb);
        if(mode==3){
            auto markers=data.markers;std::sort(markers.begin(),markers.end(),[](auto& a,auto& b){return a.time<b.time;});
            for(int i=0;i<int(markers.size());++i){
                auto& m=markers[i];
                auto end=i+1<int(markers.size())?markers[i+1].time:data.duration();
                opts.span.start=m.time;opts.span.end=std::min(data.duration(),end);
                if(opts.span.end<=m.time)continue;
                auto dest=availableName(file,fmt("%02d ",i+1)+m.title,formats[opts.format].suffix);
                exportMix(data,paths,dest,opts,[&](float v){progress(cb,(i+v)/markers.size());});
                ++result.count;
            }
        }
        return [this,file,res=std::move(result)]{
            string text=fmt(tr("Записано файлов · %d\nПропущено с ошибкой · %d\n","Files written · %d\nFailed · %d\n"),res.count,int(res.errors.size()))+utf8(file)+"\n\n";
            for(auto& error:res.errors)if(text.size()<650)text+=error+"\n";
            info(tr("Результат экспорта","Export results"),text);
        };
    });
}
}
