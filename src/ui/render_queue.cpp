#include "studio.hpp"
#include "audio/space.hpp"

namespace ml::ui {
void Studio::openQueue(bool fromExport){
    auto& edit=queueUi;
    if(!edit.initialized||fromExport){
        if(!fromExport)initExport();
        edit.preset={};
        edit.preset.settings=settings;
        if(!fromExport)edit.preset.settings.rate=0;
        edit.preset.mask=1u<<settings.format;
        edit.preset.target=exportTarget;edit.preset.ceiling=exportCeiling;
        edit.region=exportRegion;
        edit.source=exportMode==2;
        if(fromExport&&exportMode==2)edit.files=batchFiles;
        edit.folder=prefs.renderPath;
        edit.initialized=true;
    }
    edit.formats=false;
    show(Window::Queue);
}
void Studio::pollRenders(){
    if(renders.jobs().empty()&&!renders.observing())return;
    int before=renders.pending();
    renders.poll(paths,prefs.queueWorkers,prefs.videoImport);
    if(!renders.warning.empty()){
        message(std::exchange(renders.warning,string{}),true,6);
    }else if(before&&!renders.pending()){
        int failed=0;
        for(auto& t:renders.jobs())failed+=t->state==RenderState::Failed;
        message(failed?fmt(tr("Ошибок экспорта · %d   F10","Failed exports · %d   F10"),failed):
            tr("Очередь завершена · F10","Render queue finished · F10"),failed>0);
    }
}
void Studio::queueFiles(Files files){
    std::erase_if(files,[&](auto& f){return !supported(f)||(!prefs.videoImport&&isVideo(f));});
    if(files.empty()){message(tr("Выберите аудио или видео","Choose audio or video files"),true);return;}
    queueUi.files=std::move(files);queueUi.source=1;
}
void Studio::addQueueJobs(){
    if(recording()||recordingSession){message(tr("Завершите запись","End recording first"),true);return;}
    auto& ui=queueUi;
    bool watch=ui.source==2;
    if(watch&&renders.observing()){renders.stopObserving();return;}
    if(ui.folder.empty()){
        choose(Pick::Folder,"","",prefs.renderPath,false,[this](Files files){queueUi.folder=files.front();addQueueJobs();});return;
    }
    auto preset=ui.preset;
    if(!ui.source){
        auto& span=preset.settings.span;
        span.start=span.end=0;
        if(ui.region==1){span.start=edit.a;span.end=edit.b;}
        if(ui.region==2){span.start=doc.loopStart;span.end=doc.loopEnd;}
        if(ui.region==3&&current()){span.start=current()->start;span.end=current()->end();}
        if(ui.region&&span.end<=span.start){message(tr("Укажите область экспорта","Set a valid render range"),true);return;}
    }
    auto folder=ui.folder;
    auto sources=ui.source==1?ui.files:Files{};
    if(ui.source==1&&sources.empty())return;
    job(tr("Сохраняю состояние микса","Capturing mix state"),
        [this,p=doc,preset,folder,sources=std::move(sources),watch,root=ui.inbox,include=ui.includeExisting](const Progress& cb)mutable{
            auto plan=RenderPlan::capture(std::move(p),preset,folder,watch||!sources.empty());
            progress(cb,1);
            return [this,plan=std::move(plan),watch,root,include,files=std::move(sources)]{
                prefs.renderPath=plan.folder;
                if(watch)renders.observe(plan,root,include);
                else{
                    renders.add(plan,files);
                    queueUi.offset=std::max(0,int(renders.jobs().size())-6);
                    if(!files.empty())queueUi.files.clear();
                }
                show(Window::Queue);
            };
        });
}
void Studio::queuePresets(R r){
    auto& p=queueUi.preset;
    auto drop=r.left(r.w-78);
    if(select(drop,p.name.empty()?tr("Профиль экспорта","Export preset"):p.name)){
        Choices rows;
        auto builtin=[&](string name,uint32_t mask,int sr,float lufs,bool normalize,bool guard){
            RenderPreset profile;
            profile.name=name;profile.mask=mask;
            profile.settings.rate=sr;profile.settings.report=profile.settings.verify=true;
            profile.target=lufs;profile.ceiling=-1;
            profile.settings.normalize=normalize;profile.settings.guard=guard;profile.validate();
            rows.emplace_back(name,[this,profile]{queueUi.preset=profile;},ic::ListChecks,"",p.name==name);
        };
        builtin(tr("Мастер · WAV 24 + FLAC + MP3","Master · WAV 24 + FLAC + MP3"),(1u<<1)|(1u<<4)|(1u<<7),0,-14,false,true);
        builtin(tr("Стриминг · WAV + AAC","Streaming · WAV + AAC"),(1u<<1)|(1u<<8),44100,-14,true,true);
        builtin(tr("Видео · WAV 48 kHz","Video · WAV 48 kHz"),1u<<1,48000,-23,true,true);
        builtin(tr("Для сведения · 32-bit float","Mixdown · 32-bit float"),1u<<2,0,-14,false,false);
        for(auto& item:prefs.renderPresets)
            rows.emplace_back(item.name,[this,item]{queueUi.preset=item;},ic::Bookmark,std::to_string(item.count()),item.name==p.name);
        pop(std::move(rows),drop);
    }
    if(icon(r.end(72).left(33),ic::Save,tr("Сохранить новый профиль","Save a new preset"),false,pal.accent,16)){
        returnTo=Window::Queue;
        prompt(tr("Название профиля","Preset name"),{},[this](string value){
            if(value.empty())return;
            if(prefs.renderPresets.size()>=64)throw Error(tr("Сохранено 64 профиля. Удалите лишние.","64 presets saved. Delete an unused one."));
            for(auto& item:prefs.renderPresets)if(item.name==value)throw Error(tr("Укажите новое имя","Use a unique preset name"));
            auto& profile=queueUi.preset;profile.name=std::move(value);profile.validate();
            prefs.renderPresets.push_back(profile);savePrefs();
        });
        return;
    }
    bool custom=std::any_of(prefs.renderPresets.begin(),prefs.renderPresets.end(),[&](auto& x){return x.name==p.name;});
    if(icon(r.end(33),ic::Trash2,tr("Удалить выбранный профиль","Remove selected preset"),false,custom?pal.red:pal.faint,16)&&custom){
        ask(tr("Удалить профиль?","Remove preset?"),p.name,[this,name=p.name]{
            std::erase_if(prefs.renderPresets,[&](auto& item){return item.name==name;});
            queueUi.preset.name.clear();savePrefs();openQueue();
        },tr("Удалить","Remove"),[this]{openQueue();});
    }
}
void Studio::queueFormats(R r){
    auto& ui=queueUi;
    auto& preset=ui.preset;
    auto top=r.top(36);
    text(top.left(top.w-101),fmt(tr("Форматы · %d","Formats · %d"),preset.count()),16,pal.ink,Strong);
    if(button(top.end(96),ic::Check,tr("Готово","Done"),Primary,{},13))ui.formats=false;
    float w=(r.w-6)*.5f;
    const int order[]={0,1,2,3,4,10,11,9,14,12,16,15,5,6,7,19,8,20,21,13,22,17,18};
    for(int k=0;k<int(formats.size());++k){
        int i=order[k];auto bit=1u<<i;
        auto b=r.sub(k/12*(w+6),46+35*(k%12),w,30);
        bool enabled=preset.mask&bit;
        if(button(b,enabled?ic::Check:nullptr,formats[i].name,enabled?Active:Fill,formats[i].name,12)){
            if(preset.mask!=bit)preset.mask^=bit;
            preset.validate();
        }
    }
    if(button(r.sub(w+6,46+35*11,w,30),ic::RotateCcw,tr("Только WAV 24","WAV 24 only"),Subtle,{},12)){
        preset.mask=2;preset.validate();
    }
    paragraph(r.foot(44),tr("Для каждого формата появится своё задание. Частота подбирается с учётом кодека.",
                           "Each format adds one job. Sample rates follow the selected codec."),13,pal.muted);
}
void Studio::queuePanel(R r){
    auto& ui=queueUi;
    auto& preset=ui.preset;
    auto& s=preset.settings;
    auto a=r.left(349);
    auto b=r.end(r.w-a.w-36);
    box(a.shift(17).end(1),pal.line);
    queueList(b);
    if(ui.formats){queueFormats(a);return;}

    const char* tabs[]={tr("Проект","Project"),tr("Файлы","Files"),tr("Папка","Folder")};
    const char* icons[]={ic::AudioWaveform,ic::Files,ic::FolderSync};
    for(int i=0;i<3;++i){
        auto tab=a.sub(i*118,0,113,33);
        if(button(tab,icons[i],tabs[i],i==ui.source?Active:Fill,{},13))ui.source=i;
        if(i==2&&renders.observing())circ(tab.right()-10,tab.y+9,3,pal.mint);
    }
    auto row=[&](float y){return a.sub(0,y,a.w,32);};
    auto input=row(43);
    bool activeWatch=ui.source==2&&renders.observing();
    if(ui.source==2){
        if(activeWatch){
            auto& plan=*renders.observedPlan();
            auto folder=renders.observed();
            text(input,utf8(folder),13,pal.mint,Strong);hint(input,utf8(folder));
            glyph(a.sub(a.w*.5f-32,109,64,62),ic::FolderSync,pal.mint,38);
            text(row(182),renders.initialized()?tr("Папка подключена","Watching folder"):tr("Чтение папки…","Reading folder…"),17,pal.ink,Strong,Center);
            paragraph(a.sub(0,225,a.w,77),tr("Новые файлы обрабатываются мастер-цепью, сохранённой при запуске. Чтобы изменить настройки, остановите наблюдение.",
                "New files use the captured master rack. Stop watching before changing these settings."),14,pal.text);
            text(row(316),fmt(tr("Форматов на файл · %d","Formats per file · %d"),plan.preset.count()),14,pal.accent,Strong);
            text(row(352),tr("Папка экспорта","Output folder"),13,pal.muted);
            text(row(379),utf8(plan.folder),14,pal.text);hint(row(379),utf8(plan.folder));
            if(button(a.foot(40),ic::Square,tr("Остановить наблюдение","Stop watching"),Danger,{},14))renders.stopObserving();
            return;
        }
        if(button(input,ic::FolderInput,ui.inbox.empty()?tr("Папка с исходниками…","Input folder…"):utf8(ui.inbox),Fill,utf8(ui.inbox),13))
            choose(Pick::Folder,"","",ui.inbox.empty()?prefs.mediaPath:ui.inbox,false,[this](Files files){queueUi.inbox=files.front();});
    }else if(ui.source==1){
        if(button(input,ic::FolderPlus,ui.files.empty()?tr("Выбрать файлы или перетащить сюда","Choose files or drop them here"):
            fmt(tr("Выбрано файлов · %d","Files selected · %d"),int(ui.files.size())),Fill,{},13))
            choose(Pick::Open,tr("Медиафайлы","Media"),mediaFilter(),prefs.mediaPath,true,[this](Files files){queueFiles(std::move(files));});
    }else{
        const char* regions[]={tr("Весь проект","Whole project"),tr("Выделение","Selection"),tr("Цикл","Loop"),tr("Клип","Clip")};
        bool valid[]={true,edit.range(),doc.loopEnd>doc.loopStart,current()&&!current()->sessionOnly};
        if(!valid[ui.region])ui.region=0;
        if(select(input,string(regions[ui.region])+"  ·  "+doc.title)){
            Choices rows;
            for(int i=0;i<4;++i)rows.emplace_back(regions[i],[this,i]{queueUi.region=i;},nullptr,"",i==ui.region,!valid[i]);
            pop(std::move(rows),input);
        }
    }
    box(row(86).top(1),pal.line);
    queuePresets(row(98));
    auto formatsButton=row(141);
    string name;
    for(int i=0;i<int(formats.size());++i)if(preset.mask&(1u<<i)){
        if(!name.empty())name+="  +  ";
        if(preset.count()==1)name=formats[i].name;
        else name+=string(formats[i].name).substr(0,string_view(formats[i].name).find(' '));
    }
    if(button(formatsButton,ic::ListChecks,name,Active,tr("Выбрать один или несколько форматов","Choose one or multiple formats"),13)){ui.formats=true;return;}
    auto rate=row(182).left(171),tail=row(182).end(171);
    if(select(rate,s.rate?fmt("%d Hz",s.rate):tr("Как в проекте","Project rate"))){
        Choices list;
        for(int sr:{0,32000,44100,48000,88200,96000,176400,192000})
            list.emplace_back(sr?fmt("%d Hz",sr):tr("Как в проекте","Project rate"),[this,sr]{queueUi.preset.settings.rate=sr;},nullptr,"",s.rate==sr);
        pop(std::move(list),rate);
    }
    if(select(tail,fmt(tr("Хвост · %.1f с","Tail · %.1f s"),s.span.tail))){
        Choices rows;
        auto hint=effectTail(doc,true);
        rows.emplace_back(tr("По эффектам","Estimate from FX"),[this,hint]{queueUi.preset.settings.span.tail=hint;},ic::WandSparkles,fmt(tr("%.1f с","%.1f s"),hint));
        for(double seconds:{0.,.5,1.,2.,3.,5.,8.,10.,15.,30.})
            rows.emplace_back(fmt(tr("%.1f с","%.1f s"),seconds),[this,seconds]{queueUi.preset.settings.span.tail=seconds;},nullptr,"",s.span.tail==seconds);
        pop(std::move(rows),tail);
    }
    toggle(row(222).left(171),tr("Норма LUFS","Normalize"),s.normalize);
    if(!s.normalize)toggle(row(222).end(164),"True Peak",s.guard);
    else text(row(222).end(171),tr("True Peak включён","True Peak enabled"),13,pal.mint,Strong,Right);
    field(row(262).left(171),preset.target,valueParam("LUFS",-36,-5,-14,.1f,Unit::LUFS),false,{},pal.accent,false);
    field(row(262).end(171),preset.ceiling,valueParam("dBTP",-12,0,-1,.1f,Unit::TruePeak),false,{},pal.gold,false);
    auto dither=row(303);
    text(dither.left(126),tr("Дизеринг PCM","PCM dither"),14,pal.text);
    int index=!s.dither?0:s.shaped?2:1;
    vector<string> kinds={tr("Нет","Off"),"TPDF",tr("TPDF · форма","TPDF · shaped")};
    if(select(dither.end(206),kinds[index]))options(dither.end(206),kinds,index,[this](int i){
        queueUi.preset.settings.dither=i!=0;queueUi.preset.settings.shaped=i==2;
    });
    toggle(row(341).left(171),tr("Проверка","Verify file"),s.verify);
    toggle(row(341).end(164),tr("Отчёт TXT","TXT report"),s.report);
    box(row(382).top(1),pal.line);
    if(ui.source==2)toggle(row(390),tr("Включая текущие файлы","Include existing files"),ui.includeExisting);
    else text(row(390),ui.source?tr("Мастер-цепь для каждого файла","Use the master rack on each file"):
                tr("Сохранить версию микса в момент запуска","Capture the current mix when added"),13,pal.muted);
    auto folder=row(431);
    if(button(folder,ic::FolderOutput,ui.folder.empty()?tr("Папка экспорта…","Output folder…"):utf8(ui.folder),Fill,utf8(ui.folder),13))
        choose(Pick::Folder,"","",ui.folder,false,[this](Files files){queueUi.folder=files.front();});
    int count=preset.count()*(ui.source==1?int(ui.files.size()):1);
    bool ready=ui.source==0?doc.duration()>0:ui.source==1?!ui.files.empty():!ui.inbox.empty();
    auto label=ui.source==2?string(tr("Наблюдать за папкой","Watch folder")):
        fmt(tr("В очередь · %d","Add to queue · %d"),count);
    if(button(a.foot(40),ui.source==2?ic::FolderSync:ic::ListPlus,label,ready?Primary:Disabled,{},14))addQueueJobs();
}
void Studio::queueList(R r){
    auto& jobs=renders.jobs();
    int total=int(jobs.size()),count=renders.pending(),done=0,errors=0;
    for(auto& task:jobs){done+=task->state==RenderState::Done;errors+=task->state==RenderState::Failed;}
    auto header=r.top(34);
    text(header.left(186),fmt(tr("Очередь · %d","Queue · %d"),count),16,pal.ink,Strong);
    auto n=header.end(349).left(146);
    if(select(n,fmt(tr("Одновременно · %d","Parallel jobs · %d"),prefs.queueWorkers),tr("Для слабого ПК выберите 1","Use 1 on slower computers"))){
        Choices options;
        for(int i=1;i<=4;++i)options.emplace_back(fmt("%d",i),[this,i]{prefs.queueWorkers=i;savePrefs();},nullptr,
            i==1?tr("Экономно","Low CPU"):"",i==prefs.queueWorkers);
        pop(std::move(options),n);
    }
    bool pause=renders.paused();
    if(button(header.end(193).left(106),pause?ic::Play:ic::Pause,pause?tr("Пуск","Resume"):tr("Пауза","Pause"),pause?Active:Fill,{},13))renders.pause(!pause);
    if(icon(header.end(79).left(35),ic::ListX,tr("Отменить все незавершённые задания","Cancel all unfinished jobs"),false,count?pal.red:pal.faint,18)&&count){
        ask(tr("Отменить очередь?","Cancel render queue?"),tr("Готовые файлы сохранятся. Прерванные задания можно запустить заново.",
            "Completed files are kept. You can retry cancelled jobs."),[this]{renders.cancelAll();openQueue();},
            tr("Отменить все","Cancel all"),[this]{openQueue();},tr("Назад","Back"));
        return;
    }
    if(icon(header.end(36),ic::Eraser,tr("Очистить список завершённых заданий, сохранив файлы","Clear finished jobs from the list and keep the files"),false,
            total>count?pal.muted:pal.faint,17)&&total>count){renders.clear();return;}
    auto stats=r.sub(0,44,r.w,28);
    text(stats.left(143),fmt(tr("Готово · %d","Completed · %d"),done),13,pal.mint,Strong);
    text(stats.sub(150,0,131,28),fmt(tr("Ошибок · %d","Failed · %d"),errors),13,errors?pal.red:pal.muted,Strong);
    if(renders.observing()){
        if(button(stats.end(207),ic::FolderSync,renders.initialized()?tr("Папка подключена","Watching folder"):tr("Чтение папки…","Reading folder…"),
                    Active,utf8(renders.observed()),12)){
            queueUi.source=2;queueUi.formats=false;
        }
    }else if(count)text(stats.end(200),fmt(tr("В работе · %d","Rendering · %d"),renders.running()),13,pal.accent,Strong,Right);
    auto list=r.sub(0,81,r.w,378);
    if(jobs.empty()){
        box(list,pal.graph,7);
        glyph(list.sub(0,99,list.w,54),ic::ListMusic,pal.accent,35);
        text(list.sub(0,163,list.w,30),tr("Здесь появятся задания","Queued jobs will appear here"),17,pal.ink,Strong,Center);
        text(list.sub(0,204,list.w,24),tr("Добавьте проект или перетащите файлы в окно.","Add your project or drop files into this window."),14,pal.text,Regular,Center);
        text(list.sub(0,230,list.w,24),tr("Можно закрыть это окно и продолжить монтаж.","Close this panel and keep editing during export."),14,pal.muted,Regular,Center);
    }else{
        int& offset=queueUi.offset;
        scroll(list,offset,total,6);scrollbar(list.end(5),offset,total,6);
        for(int j=offset;j<std::min(total,offset+6);++j){
            auto& t=*jobs[j];
            bool ok=t.state==RenderState::Done,failed=t.state==RenderState::Failed,active=t.state==RenderState::Running;
            auto cell=list.sub(0,(j-offset)*63,list.w-(total>6?11:0),57);
            auto ink=failed?pal.red:ok?pal.mint:active?pal.accent:t.pending()?pal.text:pal.faint;
            box(cell,active?blend(pal.graph,pal.accent,.062f):pal.graph,6);
            const char* symbol=failed?ic::TriangleAlert:ok?ic::FileCheck2:active?ic::AudioWaveform:t.pending()?ic::FileClock:ic::X;
            glyph(cell.left(46),symbol,ink,18);
            string title=t.input.empty()?(t.plan.mix?t.plan.mix->title:t.name):utf8(t.input.filename());
            if(ok)title=utf8(t.result.dest.filename());
            text(cell.sub(46,6,cell.w-224,23),title,14,pal.ink,Strong);
            string details=formats[t.format].name;
            int sr=formatRate(t.format,t.plan.preset.settings.rate?t.plan.preset.settings.rate:t.plan.mix?t.plan.mix->rate:t.result.scan.rate);
            if(ok){
                auto& wet=t.result.scan.wet;
                details+=fmt("    ·    %.1f LUFS    %.1f dBTP",wet.integrated,wet.truePeak);
            }else if(failed)details=t.error;
            else details+=fmt("    ·    %d Hz",sr);
            text(cell.sub(46,28,cell.w-142,22),details,12,failed?ink:pal.muted);
            hint(cell.left(cell.w-81),failed?t.error:ok?utf8(t.result.dest):t.input.empty()?t.name:utf8(t.input));
            string label=active?(t.cancel?tr("Отмена…","Cancelling…"):pause?tr("Пауза","Paused"):fmt("%.0f%%",t.progress.load()*100)):
                ok?fmt(tr("%.1f с","%.1f s"),t.duration):failed?tr("Ошибка","Error"):t.pending()?tr("Ожидание","Waiting"):tr("Отменено","Cancelled");
            text(cell.end(171).left(83).sub(0,6,83,23),label,12,ink,Strong,Right);
            if(active)box(cell.foot(3).left(cell.w*t.progress.load()),pal.accent,1.5f);
            auto action=cell.end(80).pad(0,11);
            if(t.pending()){
                if(!active&&icon(action.left(34),ic::ArrowUpToLine,tr("В начало очереди","Move to front"),false,pal.muted,16)){
                    renders.advance(t.id);queueUi.offset=0;return;
                }
                if(icon(action.sub(37,0,34,35),ic::X,tr("Отменить","Cancel"),false,pal.red,16))renders.cancel(t.id);
            }else{
                if(ok&&icon(action.left(34),ic::Activity,tr("Показать отчёт","View report"),false,pal.accent,16)){
                    lastExport=t.result.dest;report=t.result.scan;scanIsExport=hasScan=true;
                    exportTarget=t.plan.preset.target;exportCeiling=t.plan.preset.ceiling;
                    show(Window::Report);returnTo=Window::Queue;return;
                }
                if(!ok&&icon(action.left(34),ic::RotateCcw,tr("Повторить","Retry"),false,pal.accent,16))renders.retry(t.id);
                if(icon(action.sub(37,0,34,35),ic::FolderOpen,tr("Открыть папку","Open folder"),false,pal.muted,16))
                    SDL_OpenURL(fileUrl(t.plan.folder).c_str());
            }
        }
    }
    auto footer=r.foot(40);
    paragraph(footer.left(footer.w-145),tr("Задания продолжают работу, пока открыта программа. Готовые файлы сохраняются под свободными именами.",
            "Jobs continue while the application is open. Existing files are kept and new ones get unique names."),13,pal.muted);
    if(button(footer.end(129),ic::Check,tr("Свернуть","Hide queue"),Fill,tr("Снова открыть · F10","Reopen · F10"),13))close();
}
}