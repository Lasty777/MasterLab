#include "studio.hpp"
#include "display_mode.hpp"
namespace ml::ui {
void Studio::frame(){
    compact=W<1290||H<730;
    float left=browser?clamp(catalog.width?catalog.width:W*.196f,224.f,std::max(224.f,std::min(W-850,398.f))):0.f;
    float right=masterVisible&&(!browser||W-left>=1080)?clamp(W*.159f,206.f,264.f):0.f;
    float gutter=6,top=compact?99.f:107.f,floor=H-(compact?25:29);
    const float h=floor-top;
    float mid=expand?0:std::round(clamp(h*split,160.f,h-286));
    R lane{gutter+(left?left+gutter:0),top,W-left-right-gutter*2-(left?gutter:0)-(right?gutter:0),mid};
    R bottom{lane.x,top+mid+(mid?gutter:0),lane.w,h-mid-(mid?gutter:0)};
    titleBar({0,0,W,40});
    toolBar({6,41,W-12,top-47});
    if(left){
        library({gutter,top,left,h});
        R splitBar{gutter+left,top,gutter,h};
        if(hit(splitBar))startDrag(618,left);
        if(hot(splitBar)||active(618)){
            pointer(ImGuiMouseCursor_ResizeEW);box(splitBar.pad(2,h*.45f),pal.muted,2);
            if(active(618)&&down)catalog.width=clamp(drag.value+mouse.x-drag.from.x,224.f,std::max(224.f,std::min(W-850,398.f)));
            if(dbl)catalog.width=0;
        }
    }
    if(mid){
        arrange(lane);
        R border{lane.x,top+mid,bottom.w,gutter};
        Id id=611;
        if(hit(border))startDrag(id,split);
        if(hot(border)||active(id)){
            pointer(ImGuiMouseCursor_ResizeNS);box(border.pad(border.w*.46f,2),pal.muted,2);
            if(active(id)&&down)split=clamp(drag.value+(mouse.y-drag.from.y)/h,.18f,.72f);
            if(dbl)split=.452f;
        }
    }else laneArea={};
    if(right)master({W-right-gutter,top,right,h});
    rack(bottom);
    if(left)libraryDrop();
    statusBar({0,floor,W,H-floor});
    if(ImGui::GetFrameCount()%120==0){
        auto stale=[](auto& item){return item.second.seen<ImGui::GetFrameCount()-120;};
        std::erase_if(waves,stale);
        std::erase_if(miniatures,stale);
    }
}
void Studio::titleBar(R r){
    box(r,pal.base);
    float x=17;
    constexpr float height[]={7,15,25,17,9,16,6};
    for(int i=0;i<7;++i){
        float px=x+i*4.4f,py=r.cy()+(i==3?-1:0),h=height[i]*.5f;
        C c=blend(pal.mint,pal.accent,i/6.f);
        box({px,py-h,2.95f,h*2},c,1.48f);
    }
    text(r.sub(56,0,105,40),"MasterLab",18,pal.ink,Bold);
    float left=165;
    auto item=[&](const char* title,auto fn){
        float w=width(title,13.4f)+22;
        R b{left,6,w,28};
        if(button(b,nullptr,title,Plain,{},13.4f)) pop((this->*fn)(),b);
        left+=w;
    };
    item(tr("Файл","File"),&Studio::menuFile);
    item(tr("Правка","Edit"),&Studio::menuEdit);
    item(tr("Дорожки","Tracks"),&Studio::menuTrack);
    item(tr("Звук","Audio"),&Studio::menuAudio);
    item(tr("Вид","View"),&Studio::menuView);
    item(tr("Справка","Help"),&Studio::menuHelp);
    float end=r.right()-14;
#ifndef __APPLE__
    bool full=display::fullscreen(window),maxed=SDL_GetWindowFlags(window)&SDL_WINDOW_MAXIMIZED;
    if(icon({end-32,6,32,28},ic::X,tr("Закрыть","Close"),false,0,17))defer([this]{requestQuit();});
    if(icon({end-68,6,32,28},full?ic::Minimize:maxed?ic::Copy:ic::Square,full?tr("Выйти из полного экрана · F11","Exit full screen · F11"):tr("Развернуть или восстановить","Maximize or restore"),false,0,14)){
        if(full)display::toggle(window);else if(maxed)SDL_RestoreWindow(window);else SDL_MaximizeWindow(window);
    }
    if(icon({end-104,6,32,28},ic::Minus,tr("Свернуть","Minimize")))SDL_MinimizeWindow(window);
    end-=121;box({end,11,1,18},pal.line);
#endif
    if(icon({end-45,4,34,32},ic::Settings2,tr("Настройки · Ctrl + ,","Preferences · Ctrl + ,"),false,pal.text,18))show(Window::Settings);
    if(icon({end-82,4,34,32},ic::Search,tr("Поиск команд · Ctrl + K","Find commands · Ctrl + K"),false,pal.text,17))openCommands();
    end-=93;
    controlBadge(end);
    int count=renders.pending();
    if(count||renders.observing()){
        R item{end-103,6,99,28};
        if(button(item,renders.paused()?ic::Pause:count?ic::ListMusic:ic::FolderSync,count?fmt(tr("В фоне · %d","Jobs · %d"),count):tr("Папка","Folder"),
                  Active,tr("Фоновый экспорт · F10","Background export · F10"),12))openQueue();
        auto progress=item.foot(2).pad(5,0);
        if(count)box(progress.left(progress.w*renders.fraction()),pal.mint,1);
        end-=111;
    }
    titleDragEnd=end;
    float w=std::min(width(doc.title,13.5f,Strong)+33,std::min(400.f,end-left-35));
    if(w>70){
        R label{clamp(r.cx()-w*.5f,left+19,end-w),0,w,40};
        glyph(label.left(20),ic::FileAudio,pal.faint,14);
        text(label.sub(24,0,w-32,40),doc.title,13.5f,pal.muted,Strong);
        if(dirty)circ(label.right()-2,label.cy(),2.6f,pal.accent);
        hint(label,document.empty()?tr("Проект ещё не сохранён","Unsaved project"):utf8(document));
    }
}
void Studio::toolBar(R r){
    panel(r);
    const float y=r.cy()-17;
    float x=r.x+10;
    auto take=[&](float w,float gap=3.f){R a{x,y,w,34};x+=w+gap;return a;};
    auto sep=[&]{x+=6;box({x,r.cy()-12,1,24},pal.border);x+=10;};
    if(button(take(compact?36:116),ic::FolderPlus,compact?"":tr("Импорт","Import"),Fill,tr("Импорт аудио, видео и MIDI · Ctrl + I","Import audio, video or MIDI · Ctrl + I"),compact?18:14))importFiles();
    if(icon(take(34),ic::Save,tr("Сохранить · Ctrl + S","Save · Ctrl + S"),false,0,17))save();
    sep();
    if(button(take(30),ic::Undo2,{},history.canUndo()?Plain:Disabled,tr("Отменить · Ctrl + Z","Undo · Ctrl + Z"),17))undo();
    if(button(take(30),ic::Redo2,{},history.canRedo()?Plain:Disabled,tr("Повторить · Ctrl + Shift + Z","Redo · Ctrl + Shift + Z"),17))undo(true);
    sep();
    bool playing=transport.playing()&&!monitor.audition,recording=recordMidi||recorder.active()||recordingSession;
    if(icon(take(30),ic::SkipBack,tr("В начало · Home","Go to start · Home"),false,0,18))seek(doc.loop?doc.loopStart:0);
    R playBox=take(compact?42:48,5);
    bool go=button(playBox,nullptr,{},Bright,tr("Воспроизведение / пауза · Пробел","Play or pause · Space"));
    float cx=playBox.cx(),cy=playBox.cy();
    if(playing){box({cx-6,cy-7,4.4f,14},pal.graph,1.1f);box({cx+2,cy-7,4.4f,14},pal.graph,1.1f);}
    else dl->AddTriangleFilled({cx-5,cy-8},{cx-5,cy+8},{cx+8,cy},pal.graph);
    if(go){if(playing)pause();else play();}
    R halt=take(33);
    if(button(halt,nullptr,{},Plain,tr("Стоп · Enter","Stop · Enter")))stop(!playing);
    box({halt.cx()-6,halt.cy()-6,12,12},pal.text,2);
    R rec=take(32);
    if(button(rec,nullptr,{},recording?Danger:Plain,tr("Запись · F9    Настройка · правый клик","Record · F9    Setup · right click")))record();
    if(hot(rec)&&rightClick)recordSettings();
    circ(rec.cx(),rec.cy(),recording?8:6.5f,pal.red);
    if(recording)circ(rec.cx(),rec.cy(),3,pal.panel);
    if(icon(take(34),ic::Repeat2,tr("Зациклить выделение · Ctrl + L","Loop selection · Ctrl + L"),doc.loop,doc.loop?pal.accent:0,19))toggleLoop();
    x+=7;
    R display=take(compact?151:183);
    box(display,pal.graph,5);
    bool countIn=(recordMidi||recorder.active())&&cursor<recordStart;
    text(display,countIn?string("−")+timecode(recordStart-cursor):timecode(cursor),countIn?18:compact?21:23,recording?pal.red:pal.ink,Mono,Center);
    if(hit(display)){
        prompt(tr("Курсор в секундах","Position in seconds"),fmt("%.3f",cursor),[this](string value){
            std::replace(value.begin(),value.end(),',','.');seek(std::stod(value));
        });
    }
    hint(display,tr("Перейти ко времени","Jump to time"));
    x+=4;
    R tempo=take(91);
    auto mapped=bool(doc.tempoMap);
    float bpm=tempoPreview?tempoPreview:float(doc.tempoAt(cursor));
    if(!recording&&!mapped&&modify(tempo,bpm,valueParam(tr("Темп","Tempo"),30,320,120,.1f),false,0,false)){
        tempoPreview=bpm;commitTempoAt=clock+.16;
    }
    if(live&&!down&&tempoPreview&&clock>=commitTempoAt)applyTempo(tempoPreview);
    box(tempo,hot(tempo)?pal.hot:pal.graph,5);
    text(tempo.sub(9,0,51,tempo.h),fmt("%.1f",bpm),15,tempoPreview?pal.gold:pal.ink,Mono);
    if(mapped)glyph(tempo.end(32),ic::ChartSpline,pal.mint,17);
    else text(tempo.end(32),"BPM",11,pal.muted,Strong);
    if(!recording&&(context(tempo)||(mapped&&hit(tempo))||(hot(tempo)&&dbl)))openTempoMap();
    else
    if(!recording&&hit(tempo)&&ctrl)prompt(tr("Темп в BPM","Tempo in BPM"),fmt("%.1f",doc.bpm),[this](string str){
        std::replace(str.begin(),str.end(),',','.');double v=std::stod(str);
        if(std::isfinite(v))applyTempo(v);
    });
    hint(tempo,mapped?tr("Карта темпа · Ctrl + Alt + T","Tempo map · Ctrl + Alt + T"):
        tr("Тяните для изменения · Ctrl + щелчок для ввода · ПКМ для карты темпа","Drag to adjust · Ctrl + click to enter · Right click for tempo map"));
    if(!compact&&button(take(46),nullptr,mapped?tr("Карта","Map"):"TAP",recording?Disabled:mapped?Active:Plain,mapped?tr("Карта темпа","Tempo map"):tr("Нажимайте в ритм для определения BPM","Tap in time to set BPM"),12)){
        if(mapped)openTempoMap();else tapTempo();
    }
    if(icon(take(32),ic::Timer,tr("Метроном · C","Metronome · C"),monitor.metronome)){
        monitor.metronome=!monitor.metronome;graphDirty=true;
    }
    auto sigNow=doc.meterAt(cursor);
    auto meter=take(sigNow.text().size()>3?65:50);
    if(button(meter,nullptr,sigNow.text(),recording?Disabled:Fill,tr("Размер такта","Time signature"),13,pal.text)){
        if(mapped)openTempoMap();
        else{
        Choices list;
        auto apply=[this](Signature sig){
            if(!sig.valid())throw Error(tr("Допустимы 1–32 доли с длительностью 1, 2, 4, 8, 16 или 32","Use 1–32 beats and a denominator of 1, 2, 4, 8, 16 or 32"));
            if(sig==doc.signature)return;
            rememberChange(tr("Размер такта","Time signature"));doc.signature=sig;
        };
        for(auto sig:{Signature{2,2},Signature{2,4},Signature{3,4},Signature{4,4},Signature{5,4},Signature{6,4},
                      Signature{5,8},Signature{6,8},Signature{7,8},Signature{9,8},Signature{12,8}}){
            list.emplace_back(sig.text(),[apply,sig]{apply(sig);},nullptr,"",sig==doc.signature);
        }
        list.emplace_back(tr("Другой…","Custom…"),[this,apply]{
            prompt(tr("Размер такта","Time signature"),doc.signature.text(),[apply](string s){
                auto slash=s.find('/');
                if(slash==string::npos)throw Error(tr("Укажите размер, например 7/8","Enter a time signature such as 7/8"));
                apply({std::stoi(s.substr(0,slash)),std::stoi(s.substr(slash+1))});
            });
        },ic::Pencil);
        list.emplace_back(tr("Карта темпа…","Tempo map…"),[this]{openTempoMap();},ic::ChartSpline);
        pop(std::move(list),meter,166);
        }
    }
    float right=r.right()-11;
    auto exp=R{right-136,y,136,34};
    if(button(exp,ic::Upload,tr("Экспорт","Export"),Primary,tr("Экспорт микса, стемов и пакета файлов · Ctrl + E","Export mix, stems or a batch of files · Ctrl + E"),14))startExport();
    right=exp.x-10;
    R analyze{right-(compact?37:112),y,compact?37:112,34};
    if(button(analyze,ic::ChartNoAxesCombined,compact?"":tr("Анализ","Analyze"),Fill,tr("Полный анализ громкости и пиков · F6","Analyze loudness and peaks · F6"),compact?18:14))analyzeMix();
    right=analyze.x-16;
    if(right-x>=85){
        bool ready=captured.available(clock)&&!recording&&doc.track(captured.track());
        if(button({x+1,y,36,34},ic::ScanLine,{},ready?Active:Disabled,
            tr("Захват MIDI без записи · Ctrl + Shift + C","Capture recent MIDI · Ctrl + Shift + C"),17))captureMidi();
        x+=40;
    }
    if(right-x>=42){
        float width=right-x>=194?79.f:36.f;
        string label=width>40?(mixFocus<0?"A / B":fmt(" ·  %c",'A'+mixFocus)):"";
        if(button({x+4,y,width,34},ic::GitCompareArrows,label,mixFocus>=0?Active:Plain,tr("Варианты микса · F7","Mix snapshots · F7"),14))
            show(Window::Versions);
        x+=width+11;
    }
    if(right-x>=90){
        R cpu{right-87,y,87,34};
        auto load=playing?clamp(transport.load(),0.f,9.99f):0.f;
        text(cpu.top(21).left(32),"DSP",11,pal.muted,Strong);
        text(cpu.top(21).end(54),percent(load),12,load>.85?pal.gold:pal.text,Mono,Right);
        box(cpu.foot(9).top(4),pal.control,3);
        box(cpu.foot(9).top(4).left(87*std::min(1.f,load)),load>.85?pal.gold:pal.mint,3);
        hint(cpu,fmt(tr("Нагрузка по дорожкам · Пропуски %d · ПКМ — устройство","Track load · %d underruns · Right-click for audio settings"),transport.glitches()));
        if(hot(cpu))pointer();
        if(hit(cpu))show(Window::Performance);
        if(context(cpu)){settingsPage=1;show(Window::Settings);}
    }
}
void Studio::statusBar(R r){
    R left=r.pad(15,0);
    float end=left.right();
    auto right=[&](string label,C col){
        float w=width(label,12,Mono)+2;
        text({end-w,r.y,w,r.h},label,12,col,Mono,Right);end-=w+23;
    };
    right(fmt("%d %s",prefs.audio.block,tr("сэмпл.","samples")),pal.muted);
    right(fmt("%g kHz",doc.rate*.001),pal.muted);
    right("32-bit float",pal.muted);
    if(transport.glitches()>0)right(fmt("XRUN %d",transport.glitches()),pal.gold);
    if(!compact)right(fmt("%s  %s",tr("Длина","Length"),timecode(doc.duration()).c_str()),pal.muted);
    if(prefs.eco)right("ECO",pal.mint);
    auto& memory=transport.replay();
    if(memory.armed()){
        if(memory.rate()!=doc.rate)memory.clear();
        else{
            R marker{end-143,r.y,143,r.h};
            if(button(marker,ic::History,fmt(tr("Память %.1f с","History %.1f s"),float(memory.framesReady())/doc.rate),
                recording()?Disabled:Plain,tr("Последнее аудио проекта   ·   Ctrl + Alt + C","Recent project audio   ·   Ctrl + Alt + C"),12,pal.mint))openReplay();
            end-=156;
        }
    }
    string label;
    if((recordMidi||recorder.active())&&transport.timeline()<recordStart)
        label=fmt(tr("Отсчёт    ·    осталось долей  %d","Count-in    ·    beats remaining  %d"),int(std::ceil((recordStart-transport.timeline())/(60./doc.tempoAt(recordStart)*doc.meterAt(recordStart).unit()))));
    else if(recorder.active()){
        label=fmt(tr("Идёт запись   %s    Пик %+.1f dB","Recording   %s    Peak %+.1f dB"),timecode(recorder.seconds()).c_str(),toDb(recorder.peak()));
        if(!monitor.recording.inputs.empty())label+=fmt(tr("    ·    Дорожек  %d","    ·    %d tracks"),int(monitor.recording.inputs.size()));
    }
    else if(recordMidi)label=tr("Запись MIDI","Recording MIDI");
    else if(writer.settings.mode!=WriteMode::Read){
        string mode=writer.settings.mode==WriteMode::Touch?"Touch":"Latch";
        label=mode+"    ·    "+tr("Запись автоматизации","Automation recording");
        if(writer.settings.punch&&!edit.range())label+=tr("    ·    Нет выделения","    ·    No selection");
        else if(!writer.active.empty()){
            const auto& it=writer.active.back();
            if(auto* b=doc.bus(it.bus))label+="    ·    "+b->name+"   /   "+it.target.name(*b)+"    ·    "+it.target.range(*b).value(it.take.value());
        }
        else label+="    ·    Ctrl + Alt + A";
    }
    else if(edit.range())label=string(tr("Выделено   ","Selection   "))+timecode(edit.a)+"    —    "+timecode(edit.b)+"     ·     "+timecode(edit.b-edit.a);
    else if(doc.missingPlugins())label=fmt(tr("В обходе из-за недоступности · %d VST","Unavailable and bypassed · %d VST"),doc.missingPlugins());
    else if(!status.empty())label=status;
    else if(auto* clip=current())label=clip->name+"    ·    "+(clip->midi?fmt(tr("%d нот","%d notes"),int(clip->notes.size())):timecode(clip->duration));
    else label=tr("Готово   ·   F1 для подсказок","Ready   ·   F1 for shortcuts");
    if((recordMidi||recorder.active())&&monitor.recording.loop&&transport.timeline()>=recordStart)
        label=fmt(tr("Дубль %d    ·    ","Take %d    ·    "),1+int((transport.timeline()-recordStart)/(monitor.recording.end-recordStart)))+label;
    circ(left.x+4,r.cy(),3.4f,recorder.active()||recordMidi||!writer.active.empty()?pal.red:doc.missingPlugins()?pal.gold:pal.mint);
    text(left.sub(17,0,end-left.x-26,r.h),label,12,pal.muted);
    status.clear();
}
void Studio::notifyPanel(){
    if(notice.empty()||clock>=noticeEnd||modal!=Window::None||busy())return;
    float w=std::min(W-100,width(notice,14)+68);
    R b{(W-w)*.5f,H-84,w,40};
    lift(b);glyph(b.left(42),noticeBad?ic::CircleAlert:ic::CircleCheck,noticeBad?pal.red:pal.mint,18);
    text(b.sub(43,0,w-58,b.h),notice,14,pal.ink,Strong);
}
}
