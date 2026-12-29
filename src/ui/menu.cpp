#include "studio.hpp"
#include "display_mode.hpp"
namespace ml::ui {
Choices Studio::menuFile(){
    Choices list;
    list.emplace_back(Text{"Новый проект","New project"},[this]{abandon([this]{newDocument();});},ic::FilePlus,"Ctrl N");
    list.emplace_back(Text{"Шаблоны проектов…","Project templates…"},[this]{openTemplates();},ic::LayoutTemplate,"Ctrl Shift N");
    list.emplace_back(Text{"Открыть проект…","Open project…"},[this]{load({});},ic::FolderOpen,"Ctrl O");
    if(!prefs.recent.empty())list.emplace_back(Text{"Недавние проекты","Recent projects"},[this]{
        Choices recent;
        for(auto f:prefs.recent)recent.emplace_back(utf8(f.filename()),[this,f]{load(f);},ic::FileAudio);
        recent.emplace_back();recent.emplace_back(tr("Очистить список","Clear recent files"),[this]{prefs.recent.clear();},ic::ListX);
        popup(std::move(recent),mouse);
    },ic::History,"›");
    list.emplace_back(Text{"Сохранить","Save"},[this]{save();},ic::Save,"Ctrl S");
    list.emplace_back(Text{"Сохранить как…","Save as…"},[this]{save(true);},ic::SaveAll,"Ctrl Shift S");
    list.emplace_back(Text{"История проектов…","Project history…"},[this]{openArchive();},ic::History,"Ctrl Alt H");
    list.emplace_back(Text{"Файлы проекта…","Project media…"},[this]{openMedia();},ic::FolderSearch,"Ctrl Alt O");
    list.emplace_back(Text{"Собрать проект с медиа…","Collect project and media…"},[this]{save(true,true);},ic::FolderArchive);
    list.emplace_back();
    list.emplace_back(Text{"Импорт аудио, видео, MIDI…","Import audio, video, MIDI…"},[this]{importFiles();},ic::FolderPlus,"Ctrl I");
    list.emplace_back(Text{"Выбрать поток из видео…","Import video audio stream…"},[this]{
        prompt(tr("Номер звуковой дорожки","Audio stream number"),"1",[this](string value){
            importStream=clamp(std::stoi(value)-1,0,127);importFiles();
        },tr("1 — первая звуковая дорожка файла, 2 — вторая и так далее.","1 selects the first audio stream, 2 the second and so on."));
    },ic::Film);
    list.emplace_back(Text{"Альбом и выпуск…","Album montage…"},[this]{openAlbum();},ic::Disc3,"F4");
    list.emplace_back(Text{"Экспорт аудио…","Export audio…"},[this]{startExport();},ic::Upload,"Ctrl E");
    list.emplace_back(Text{"Фоновый экспорт…","Background export…"},[this]{openQueue();},ic::ListMusic,"Ctrl Shift E");
    list.emplace_back(Text{"Экспорт MIDI…","Export MIDI…"},[this]{
        choose(Pick::Save,"MIDI","mid",prefs.renderPath/path(safeName(doc.title)+".mid"),false,[this](Files files){
            auto f=files.front();if(ext(f)!=".mid"&&ext(f)!=".midi")f+=path(".mid");
            writeMidi(doc,f);message(tr("MIDI сохранён","MIDI saved"));
        });
    },ic::Piano);
    list.emplace_back();
    list.emplace_back(Text{"ИИ и скрипты…","AI & Scripts…"},[this]{openControl();},ic::Bot,"Ctrl Shift Y");
    list.emplace_back(Text{"Настройки","Preferences"},[this]{show(Window::Settings);},ic::Settings2,"Ctrl ,");
    list.emplace_back(Text{"Завершить работу","Quit"},[this]{requestQuit();},ic::LogOut,"Ctrl Q");
    return list;
}
Choices Studio::menuEdit(){
    Choices list;
    list.emplace_back(Text{"Отменить","Undo"},[this]{undo();},ic::Undo2,"Ctrl Z",false,!history.canUndo());
    list.emplace_back(Text{"Вернуть","Redo"},[this]{undo(true);},ic::Redo2,"Ctrl Shift Z",false,!history.canRedo());
    list.emplace_back();
    bool selected=current()||edit.range();
    list.emplace_back(Text{"Вырезать","Cut"},[this]{copy(true);},ic::Scissors,"Ctrl X",false,!selected);
    list.emplace_back(Text{"Копировать","Copy"},[this]{copy();},ic::Copy,"Ctrl C",false,!selected);
    list.emplace_back(Text{"Вставить","Paste"},[this]{paste();},ic::Clipboard,"Ctrl V",false,clipboard.material.empty());
    list.emplace_back(Text{"Дублировать","Duplicate"},[this]{paste(true);},ic::CopyPlus,"Ctrl D",false,!selected);
    list.emplace_back(Text{"Разделить у курсора","Split at cursor"},[this]{splitClip();},ic::Split,"Ctrl B");
    list.emplace_back(Text{"Разделить по нулю","Split at zero crossing"},[this]{splitClip(true);},ic::Scissors,"Ctrl Alt B");
    list.emplace_back(Text{"Объединить клипы","Consolidate"},[this]{joinSelection();},ic::Merge,"Ctrl Shift J",false,!selected||session);
    list.emplace_back(Text{"Удалить","Delete"},[this]{remove();},ic::Trash2,"Del",false,!selected);
    list.emplace_back(Text{"Удалить со сдвигом","Ripple delete"},[this]{remove(true);},ic::ListMinus,"Shift Del",false,!selected);
    list.emplace_back(Text{"Обрезать по выделению","Crop track to selection"},[this]{slice();},ic::Crop,"",false,!edit.range());
    list.emplace_back(Text{"Удалить время","Delete time"},[this]{timeEdit(TimeEdit::Erase);},ic::Clock,"Ctrl Shift Del",false,!edit.range());
    list.emplace_back(Text{"Вставить тишину","Insert silence"},[this]{timeEdit(TimeEdit::Insert);},ic::Clock3,"Ctrl Shift I",false,!edit.range());
    list.emplace_back(Text{"Повторить время","Duplicate time"},[this]{timeEdit(TimeEdit::Repeat);},ic::CopyPlus,"Ctrl Shift D",false,!edit.range());
    list.emplace_back(Text{"Вставить со сдвигом","Paste time"},[this]{timeEdit(TimeEdit::Paste);},ic::Clipboard,"Ctrl Shift V",false,clipboard.material.empty());
    list.emplace_back();
    list.emplace_back(Text{"Запись автоматизации…","Automation recording…"},[this]{openWriter();},ic::Spline,"Ctrl Alt A",writer.settings.mode!=WriteMode::Read);
    list.emplace_back(Text{"Добавить маркер","Add marker"},[this]{addMarker(cursor);},ic::Flag,"M");
    list.emplace_back(Text{"Зациклить выделение","Loop selection"},[this]{toggleLoop();},ic::Repeat2,"Ctrl L",doc.loop);
    return list;
}
Choices Studio::menuTrack(){
    Choices list;
    list.emplace_back(Text{"Аудиодорожка","Audio track"},[this]{addTrack(false);},ic::AudioLines,"Ctrl T");
    list.emplace_back(Text{"Инструмент MIDI","MIDI instrument"},[this]{addTrack(true);},ic::Piano,"Ctrl Shift T");
    list.emplace_back(Text{"Синтезатор Poly","Poly synth"},[this]{openInstrument(Fx::Poly);},ic::Piano,"Ctrl Shift P");
    list.emplace_back(Text{"Арпеджиатор","Arpeggiator"},[this]{openInstrument(Fx::Arp);},ic::AudioLines,"Ctrl Shift A");
    list.emplace_back(Text{"Паттерны","Patterns"},[this]{openPatterns();},ic::Grid2x2,"Ctrl Alt P",false,recording());
    list.emplace_back(Text{"Драм-машина","Drum machine"},[this]{addTrack(true,true);},ic::Grid2x2);
    list.emplace_back(Text{"Мультисэмплер","Multisampler"},[this]{openZones();},ic::Piano,"Ctrl Alt J",false,recording());
    list.emplace_back(Text{"Сэмплер","Sampler"},[this]{addTrack(true);selectSampler(edit.track);},ic::AudioWaveform);
    list.emplace_back(Text{"Новый MIDI-клип у курсора","New MIDI clip at cursor"},[this]{createMidi(edit.track,snap(cursor));},ic::Music,"Ctrl Shift M");
    list.emplace_back();
    list.emplace_back(Text{"Посылы и возвраты","Sends and returns"},[this]{openSends();},ic::Grid2x2,"Ctrl Alt S");
    list.emplace_back(Text{"Группы и маршрутизация","Groups and routing"},[this]{openRoutes();},ic::Network,"F3");
    list.emplace_back(Text{"Связанный монтаж","Linked editing"},[this]{openLinks();},ic::Link2,"Ctrl Alt L",false,doc.tracks.empty()||recording());
    list.emplace_back(Text{"Объединить в группу","Group track"},[this]{createGroup(edit.track);},ic::FolderPlus,"Ctrl G");
    list.emplace_back(Text{"Мастер-цепь","Master rack"},[this]{focusBus(0,true);},ic::SlidersHorizontal);
    list.emplace_back(Text{"Добавить эффект…","Add device…"},[this]{effectsPage=0;show(Window::Effects);},ic::Blocks,"Ctrl F");
    list.emplace_back(Text{"Добавить VST…","Add VST…"},[this]{effectsPage=1;show(Window::Effects);},ic::Plug);
    list.emplace_back(Text{"Автоматизация","Automation"},[this]{chooseAutomation({mouse.x,mouse.y,185,0},bus());},ic::Spline,"A",false,doc.tracks.empty());
    list.emplace_back(Text{"Меню дорожки","Track options"},[this]{trackMenu(edit.track,mouse);},ic::Ellipsis,"›",false,!track());
    return list;
}
Choices Studio::menuAudio(){
    Choices list;
    list.emplace_back(Text{"Стереоанализ и осциллограф","Stereo field and oscilloscope"},[this]{openImaging();},ic::Radar,"Ctrl Alt I");
    list.emplace_back(Text{"Измерить весь микс","Analyze entire mix"},[this]{analyzeMix();},ic::Activity,"F6");
    list.emplace_back(Text{"Ассистент мастеринга","Mastering assistant"},[this]{openAssistant();},ic::WandSparkles,"Ctrl Shift L");
    list.emplace_back(Text{"Автоуровень","Auto level"},[this]{analyzeMix(true);},ic::WandSparkles);
    list.emplace_back(Text{"Автомикс · DJ-переходы","AutoMix · DJ transitions"},[this]{openDJ();},ic::Disc3,"F12");
    list.emplace_back(Text{"Референс и Match EQ","Reference and Match EQ"},[this]{show(Window::Reference);},ic::GitCompareArrows,"F5");
    list.emplace_back(Text{"Прослушивание кодеков","Codec preview"},[this]{openCodec();},ic::Headphones,"F8");
    list.emplace_back(Text{"Варианты микса","Mix snapshots"},[this]{show(Window::Versions);},ic::GitCompareArrows,"F7");
    list.emplace_back(Text{"Баланс микса","Mix balance"},[this]{openBalance();},ic::SlidersVertical,"Ctrl Alt G",false,doc.tracks.empty()||recording());
    list.emplace_back(Text{"Выравнивание громкости","Gain riding"},[this]{openRider();},ic::ChartSpline,"Ctrl Alt R",false,doc.tracks.empty()||recording());
    list.emplace_back(Text{"Выравнивание дорожек…","Track alignment…"},[this]{openPhase();},ic::AlignHorizontalSpaceAround,"Ctrl Shift F",false,doc.tracks.empty());
    list.emplace_back(Text{"Параллельные цепи","Parallel chains"},[this]{openParallel();},ic::GitFork,"Ctrl Shift K");
    list.emplace_back(Text{"Фейды и переходы","Fades and crossfades"},[this]{openFades();},ic::GitMerge,"Ctrl Alt F",false,recording());
    list.emplace_back(Text{"Огибающие клипа","Clip envelopes"},[this]{openClipCurves();},ic::Spline,"Ctrl Alt E",false,!current()||recording());
    list.emplace_back(Text{"Карта темпа","Tempo map"},[this]{openTempoMap();},ic::ChartSpline,"Ctrl Alt T",false,recording());
    list.emplace_back(Text{"Модуляция","Modulation"},[this]{openMotion();},ic::Waves,"Ctrl Shift U");
    list.emplace_back(Text{"Макросы цепочки","Rack macros"},[this]{openMacros();},ic::CircleGauge,"Ctrl M");
    list.emplace_back(Text{"Пресеты цепочки","Rack presets"},[this]{show(Window::Presets);},ic::Layers);
    list.emplace_back(Text{"Тестовый сигнал","Test signal"},[this]{show(Window::Generator);},ic::AudioWaveform);
    list.emplace_back();
    bool audio=current()&&current()->src;
    list.emplace_back(Text{"Определить ритм","Detect tempo and hits"},[this]{analyzeTempo();},ic::Timer,"",false,!audio);
    list.emplace_back(Text{"Разделить на дорожки…","Separate into stems…"},[this]{stemDialog();},ic::Split,"",false,!audio);
    list.emplace_back(Text{"Спектральная чистка…","Spectral cleanup…"},[this]{openRepair();},ic::ScanLine,"Ctrl H",false,!audio);
    list.emplace_back(Text{"Высота и ноты MIDI…","Pitch and MIDI notes…"},[this]{openTune();},ic::ChartSpline,"Ctrl Shift W",false,!audio);
    list.emplace_back(Text{"Метки Warp","Warp markers"},[this]{warpDialog();},ic::AlignHorizontalSpaceAround,"Ctrl W",false,!audio);
    list.emplace_back(Text{"Темп и высота","Time and pitch"},[this]{stretch();},ic::MoveHorizontal,"",false,!audio);
    list.emplace_back(Text{"Реверс","Reverse clip"},[this]{editClip(edit.clip,tr("Реверс","Reverse"),[](Clip& c){c.reverse=!c.reverse;});},ic::FlipHorizontal,"R",false,!audio);
    list.emplace_back();
    list.emplace_back(Text{"Настройка записи","Recording setup"},[this]{recordSettings();},ic::Settings2,"Ctrl R");
    list.emplace_back(Text{"Монтаж дублей","Comp takes"},[this]{openTakes();},ic::Layers,"Ctrl Shift R");
    list.emplace_back(Text{"Запись","Record"},[this]{record();},ic::CircleDot,"F9",recorder.active()||recordMidi||recordingSession);
    list.emplace_back(Text{"Сэмплер и нарезка на пэды","Sampler and slice to pads"},[this]{samplerCommand();},ic::Grid2x2,"Ctrl J");
    list.emplace_back(Text{"Выразительность нот · MPE","Note expression · MPE"},[this]{openExpression();},ic::ChartSpline,"Ctrl Alt M",false,recording());
    list.emplace_back(Text{"Преобразования MIDI","MIDI transformations"},[this]{openTransform();},ic::WandSparkles,"Ctrl P");
    list.emplace_back(Text{"Недавнее аудио…","Recent audio…"},[this]{openReplay();},ic::History,"Ctrl Alt C",transport.replay().armed(),recording());
    list.emplace_back(Text{"Захват сыгранных нот","Capture recent MIDI"},[this]{captureMidi();},ic::ScanLine,"Ctrl Shift C",false,!captured.available(clock));
    list.emplace_back(Text{"Назначения MIDI и клавиш…","MIDI and key mapping…"},[this]{openDesk();},ic::SlidersVertical,"Ctrl Alt K",prefs.controls.enabled,recording());
    list.emplace_back(Text{"Выходы MIDI и синхронизация…","MIDI outputs and sync…"},[this]{openMidiOut();},ic::Cable,"Ctrl Shift O",false,recording());
    list.emplace_back(Text{"Захват с подбором BPM","Capture and estimate BPM"},[this]{captureMidi(true);},ic::Timer,"",false,!captured.available(clock));
    list.emplace_back(Text{"Компьютерная MIDI-клавиатура","Computer MIDI keyboard"},[this]{panic();keyboard=!keyboard;if(keyboard)monitor.armed=edit.track;graphDirty=true;},ic::Keyboard,"K",keyboard);
    list.emplace_back(Text{"Метроном","Metronome"},[this]{monitor.metronome=!monitor.metronome;graphDirty=true;},ic::Timer,"C",monitor.metronome);
    list.emplace_back(Text{"Отключить все ноты","All notes off"},[this]{panic();},ic::VolumeX,"Esc");
    list.emplace_back(Text{"Мониторинг и выход Cue…","Monitoring and Cue…"},[this]{settingsPage=6;show(Window::Settings);},ic::Headphones,"Ctrl Shift H");
    list.emplace_back(Text{"Настроить устройства…","Audio devices…"},[this]{settingsPage=1;show(Window::Settings);},ic::Headphones);
    return list;
}
Choices Studio::menuView(){
    Choices list;
    list.emplace_back(Text{"Аранжировка","Arrangement"},[this]{session=false;expand=false;},ic::Rows3,"Tab",!session);
    list.emplace_back(Text{"Сцены","Session"},[this]{session=true;expand=false;},ic::LayoutGrid,"Tab",session);
    list.emplace_back(Text{"Библиотека","Browser"},[this]{toggleBrowser();},ic::PanelLeft,"B",browser);
    list.emplace_back(Text{"Мастер-секция","Master section"},[this]{masterVisible=!masterVisible;},ic::PanelRight,"",masterVisible);
    list.emplace_back(Text{"Кроссфейдер A/B","A/B crossfader"},[this]{showCross();},ic::ArrowRightLeft,"Ctrl Shift X",expand&&tabId==Tab::Mixer);
    list.emplace_back(Text{"Редактор на всё окно","Expand editor"},[this]{expand=!expand;},ic::Expand,"Shift Tab",expand);
    list.emplace_back(Text{"Обзор проекта","Arrangement overview"},[this]{toggleOverview();},ic::PanelBottom,"Ctrl Alt V",navigator.visible);
    list.emplace_back(Text{"К выделению или циклу","Zoom to selection or loop"},[this]{showRegion();},ic::ScanLine,"Z");
    list.emplace_back(Text{"Предыдущий вид","Previous view"},[this]{stepView();},ic::Undo2,"X");
    list.emplace_back(Text{"Весь проект","Fit project"},[this]{navigator.history.save(currentView());fit();},ic::Maximize2,"F");
    list.emplace_back(Text{"Полный экран","Full screen"},[this]{display::toggle(window);},ic::Maximize,"F11",display::fullscreen(window));
    list.emplace_back();
    list.emplace_back(Text{"Нагрузка и задержка…","Performance and latency…"},[this]{show(Window::Performance);},ic::Cpu,"Ctrl Shift B");
    list.emplace_back(Text{"Экономичный режим","Low power mode"},[this]{prefs.eco=!prefs.eco;},ic::Leaf,"",prefs.eco);
    list.emplace_back("Русский",[this]{prefs.english=english=false;},nullptr,"RU",!english);
    list.emplace_back("English",[this]{prefs.english=english=true;},nullptr,"EN",english);
    return list;
}
Choices Studio::menuHelp(){
    Choices list;
    list.emplace_back(Text{"Поиск команд…","Find commands…"},[this]{openCommands();},ic::Search,"Ctrl K");
    list.emplace_back(Text{"Клавиши и управление","Controls and shortcuts"},[this]{show(Window::Help);},ic::Keyboard,"F1");
    list.emplace_back(Text{"Руководство","User guide"},[this]{
        auto file=paths.assets/(english?"Guide-EN.html":"Guide-RU.html");
        if(!fs::exists(file)||!SDL_OpenURL(fileUrl(file).c_str()))show(Window::Help);
    },ic::BookOpen);
    list.emplace_back(Text{"О программе","About MasterLab"},[this]{
        info("MasterLab 2.0",string(tr("Монтаж, сведение и мастеринг\n","Production, mixing and mastering\n"))+
             "C++20  ·  SDL3  ·  Dear ImGui\n"+SDL_GetPlatform()+"  ·  "+SDL_GetRendererName(renderer)+"\n\n"+
             tr("Сведения о библиотеках и лицензиях находятся в папке licenses рядом с программой.","See the licenses folder in the app for credits and third-party notices."));
    },ic::Info);
    return list;
}
void Studio::shortcuts(){
    namespace I=ImGui;
    auto press=[](ImGuiKey key){return ImGui::IsKeyPressed(key,false);};
    if(I::GetIO().WantTextInput)return;
    if(browser&&catalog.keyFocus){
        if(press(ImGuiKey_Escape)){catalog.keyFocus=false;catalog.requestPlay=false;catalog.player.stop();return;}
        if(press(ImGuiKey_Enter)||press(ImGuiKey_Space)||I::IsKeyPressed(ImGuiKey_UpArrow)||I::IsKeyPressed(ImGuiKey_DownArrow)){
            browserKeys();return;
        }
    }
    if(!ctrl&&!alt&&!keyboard&&deskKeys())return;
    const bool notes=notesVisible&&(tabId==Tab::Piano||tabId==Tab::Steps)&&current()&&current()->midi;
    if(press(ImGuiKey_Space)){
        if(transport.playing()&&!monitor.audition)pause();else play();
        return;
    }
    if(press(ImGuiKey_Escape)){panic();edit.clear();selectedNotes.clear();if(expand)expand=false;}
    if(press(ImGuiKey_Enter)){stop(!transport.playing());return;}
    if(press(ImGuiKey_F3)){openRoutes();return;}
    if(press(ImGuiKey_F4)){openAlbum();return;}
    if(press(ImGuiKey_F5)){show(Window::Reference);return;}
    if(press(ImGuiKey_F8)){openCodec();return;}
    if(press(ImGuiKey_F7)){show(Window::Versions);return;}
    if(press(ImGuiKey_F9)){record();return;}
    if(press(ImGuiKey_F10)){openQueue();return;}
    if(press(ImGuiKey_F12)){openDJ();return;}
    if(press(ImGuiKey_F11)){display::toggle(window);return;}
    if(press(ImGuiKey_F1)){show(Window::Help);return;}
    if(press(ImGuiKey_Tab)){if(shift)expand=!expand;else session=!session;return;}
    if(press(ImGuiKey_Home))seek(0);
    if(press(ImGuiKey_End))seek(doc.duration());
    if(ctrl){
        if(press(ImGuiKey_K)){if(alt)openDesk();else if(shift)openParallel();else openCommands();}
        else if(alt&&press(ImGuiKey_S))openSends();
        else if(press(ImGuiKey_S))save(shift);
        else if(press(ImGuiKey_R)){if(alt)openRider();else if(shift)openTakes();else recordSettings();}
        else if(press(ImGuiKey_W)){if(shift)openTune();else warpDialog();}
        else if(press(ImGuiKey_H)){if(alt)openArchive();else if(shift){settingsPage=6;show(Window::Settings);}else openRepair();}
        else if(press(ImGuiKey_P)){if(alt)openPatterns();else if(shift)openInstrument(Fx::Poly);else openTransform();}
        else if(alt&&press(ImGuiKey_A))openWriter();
        else if(shift&&press(ImGuiKey_A))openInstrument(Fx::Arp);
        else if(press(ImGuiKey_J)){if(alt)openZones();else if(shift)joinSelection();else samplerCommand();}
        else if(press(ImGuiKey_N)){if(shift)openTemplates();else abandon([this]{newDocument();});}
        else if(press(ImGuiKey_O)){if(alt)openMedia();else if(shift)openMidiOut();else load({});}
        else if(press(ImGuiKey_I)){if(alt)openImaging();else if(shift)timeEdit(TimeEdit::Insert);else importFiles();}
        else if(press(ImGuiKey_E)){if(alt)openClipCurves();else if(shift)openQueue();else startExport();}
        else if(press(ImGuiKey_T)){if(alt)openTempoMap();else addTrack(shift);}
        else if(press(ImGuiKey_M)){if(alt)openExpression();else if(shift)createMidi(edit.track,snap(cursor));else openMacros();}
        else if(press(ImGuiKey_G)){
            if(alt)openBalance();
            else if(shift){if(auto* t=track())if(auto* g=doc.group(t->output))setOutput(t->id,g->output);}
            else createGroup(edit.track);
        }
        else if(alt&&press(ImGuiKey_F))openFades();
        else if(shift&&press(ImGuiKey_F))openPhase();
        else if(press(ImGuiKey_F)){effectsPage=0;show(Window::Effects);}
        else if(press(ImGuiKey_Comma))show(Window::Settings);
        else if(press(ImGuiKey_Q))requestQuit();
        else if(press(ImGuiKey_Z))undo(shift);
        else if(press(ImGuiKey_Y)){if(shift)openControl();else undo(true);}
        else if(press(ImGuiKey_B)){if(shift)show(Window::Performance);else splitClip(alt);}
        else if(press(ImGuiKey_L)){if(alt)openLinks();else if(shift)openAssistant();else toggleLoop();}
        else if(alt&&press(ImGuiKey_C))openReplay();
        else if(press(ImGuiKey_C)&&shift)captureMidi();
        else if(press(ImGuiKey_C)){if(notes)noteSelection(NCopy);else copy();}
        else if(press(ImGuiKey_V)){if(alt)toggleOverview();else if(notes)noteSelection(NPaste);else if(shift)timeEdit(TimeEdit::Paste);else paste();}
        else if(shift&&press(ImGuiKey_X))showCross();
        else if(press(ImGuiKey_X)){if(notes)noteSelection(NCut);else copy(true);}
        else if(press(ImGuiKey_D)){if(notes)noteSelection(NDuplicate);else if(shift)timeEdit(TimeEdit::Repeat);else paste(true);}
        else if(shift&&press(ImGuiKey_Delete))timeEdit(TimeEdit::Erase);
        else if(press(ImGuiKey_A)){if(notes)noteSelection(NAll);else{edit.clear();edit.allRows=true;edit.a=0;edit.b=doc.duration();}}
        else if(shift&&press(ImGuiKey_U))openMotion();
        else if(press(ImGuiKey_U)&&current()&&current()->midi)noteSelection(NQuantize);
        return;
    }
    if(press(ImGuiKey_K)){panic();keyboard=!keyboard;if(keyboard)monitor.armed=edit.track;graphDirty=true;}
    if(keyboard){
        const auto& keys=pianoKeys;
        if(press(ImGuiKey_Z))octave=std::max(-1,octave-1);
        if(press(ImGuiKey_X))octave=std::min(8,octave+1);
        for(int i=0;i<int(std::size(keys));++i){
            if(keys[i]==ImGuiKey_None)continue;
            if(press(keys[i])){liveNotes[i]=clamp((octave+1)*12+i,0,127);key(liveNotes[i],int(noteVelocity),true);}
        }
        status=fmt(tr("MIDI · A–J  /  W E T Y U     Октава %d · Z / X     K — выйти","MIDI · A–J  /  W E T Y U     Octave %d · Z / X     K to exit"),octave);
    }else{
        if(press(ImGuiKey_A))automation=!automation;
        if(press(ImGuiKey_B)){toggleBrowser();}
        if(press(ImGuiKey_C)){monitor.metronome=!monitor.metronome;graphDirty=true;}
        if(press(ImGuiKey_G))prefs.snap=!prefs.snap;
        if(press(ImGuiKey_F)){navigator.history.save(currentView());fit();}
        if(press(ImGuiKey_Z))showRegion();
        if(press(ImGuiKey_X))stepView(shift);
        if(press(ImGuiKey_M))addMarker(cursor);
        if(press(ImGuiKey_R)&&current())changeGroup(true);
    }
    if(press(ImGuiKey_F6))analyzeMix();
    if(press(ImGuiKey_F2)){
        if(auto* c=current())prompt(tr("Название клипа","Clip name"),c->name,[this](string v){editClip(edit.clip,tr("Название","Name"),[&](Clip& c){c.name=v;});});
        else if(auto* t=track())prompt(tr("Название дорожки","Track name"),t->name,[this](string v){editTrack(edit.track,tr("Название","Name"),[&](Track& t){t.name=v;});});
    }
    if(press(ImGuiKey_Delete)||press(ImGuiKey_Backspace)){if(notes)noteSelection(NDelete);else remove(shift);}
    if(press(ImGuiKey_0)){if(notes)noteSelection(NMute);else changeGroup();}
    if(press(ImGuiKey_1)){tool=Tool::Select;automation=false;}
    if(press(ImGuiKey_2)){tool=Tool::Range;automation=false;}
    if(press(ImGuiKey_3)){tool=Tool::Split;automation=false;}
    if(press(ImGuiKey_4)){tool=Tool::Draw;automation=false;}
    if(press(ImGuiKey_Equal)||press(ImGuiKey_KeypadAdd))zoom(.7f,laneArea.nx(xAt(cursor)));
    if(press(ImGuiKey_Minus)||press(ImGuiKey_KeypadSubtract))zoom(1.43f,laneArea.nx(xAt(cursor)));
    if(notes){
        if(I::IsKeyPressed(ImGuiKey_UpArrow))noteSelection(NShift,shift?12:1);
        if(I::IsKeyPressed(ImGuiKey_DownArrow))noteSelection(NShift,shift?-12:-1);
        if(I::IsKeyPressed(ImGuiKey_LeftArrow))noteSelection(NMove,-1);
        if(I::IsKeyPressed(ImGuiKey_RightArrow))noteSelection(NMove,1);
    }else{
        if(I::IsKeyPressed(ImGuiKey_LeftArrow))seek(shift?cursor-.01:doc.advance(cursor,-4./grid));
        if(I::IsKeyPressed(ImGuiKey_RightArrow))seek(shift?cursor+.01:doc.advance(cursor,4./grid));
    }
}
}
