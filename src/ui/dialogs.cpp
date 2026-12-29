#include "studio.hpp"

namespace ml::ui {
void Studio::modalPanel(){
    struct Layout{const char* title;const char* sym;int w,h;};
    Layout modalInfo{"","",540,225};
    switch(modal){
        case Window::Assistant:modalInfo={tr("Ассистент мастеринга","Mastering assistant"),ic::WandSparkles,1002,616};break;
        case Window::Archive:modalInfo={tr("История проектов","Project history"),ic::History,1032,622};break;
        case Window::Templates:modalInfo={tr("Шаблоны проектов","Project templates"),ic::LayoutTemplate,900,570};break;
        case Window::MidiOut:modalInfo={tr("Выходы MIDI и синхронизация","MIDI outputs and sync"),ic::Cable,970,614};break;
        case Window::InputMatrix:modalInfo={tr("Входы и дорожки","Recording inputs"),ic::Cable,916,610};break;
        case Window::Record:modalInfo={tr("Настройка записи","Recording setup"),ic::CircleDot,770,541};break;
        case Window::Takes:modalInfo={tr("Монтаж дублей","Comp takes"),ic::Layers,946,594};break;
        case Window::Settings:modalInfo={tr("Настройки","Preferences"),ic::Settings2,840,584};break;
        case Window::Queue:modalInfo={tr("Фоновый экспорт","Background export"),ic::ListMusic,976,608};break;
        case Window::Export:modalInfo={tr("Экспорт аудио","Export audio"),ic::Upload,732,566};break;
        case Window::Effects:modalInfo={tr("Добавить устройство","Add a device"),ic::Blocks,870,582};break;
        case Window::Presets:modalInfo={tr("Цепочки эффектов","Device presets"),ic::Layers,690,534};break;
        case Window::Commands:modalInfo={tr("Поиск команд","Find commands"),ic::Search,697,548};break;
        case Window::Help:modalInfo={tr("Клавиши и управление","Controls and shortcuts"),ic::Keyboard,894,614};break;
        case Window::Report:modalInfo={scanIsExport?tr("Экспорт завершён","Export complete"):tr("Анализ мастера","Master analysis"),ic::Activity,986,614};break;
        case Window::Stretch:modalInfo={tr("Темп и высота","Time and pitch"),ic::MoveHorizontal,600,405};break;
        case Window::Tempo:modalInfo={tr("Темп и транзиенты","Tempo and transients"),ic::Timer,615,368};break;
        case Window::Reference:modalInfo={tr("Референс и сравнение","Reference and matching"),ic::GitCompareArrows,956,608};break;
        case Window::Sampler:modalInfo={tr("Сэмплер и пэды","Sampler and pads"),ic::Grid2x2,965,599};break;
        case Window::Slice:modalInfo={tr("Нарезка на пэды","Slice to pads"),ic::Scissors,906,499};break;
        case Window::Transform:modalInfo={tr("Работа с нотами","MIDI transformations"),ic::WandSparkles,964,603};break;
        case Window::Envelope:modalInfo={tr("Редактор огибающей","Envelope editor"),ic::ChartSpline,858,560};break;
        case Window::Control:modalInfo={tr("ИИ и скрипты","AI & Scripts"),ic::Bot,978,604};break;
        case Window::Parallel:modalInfo={tr("Параллельные цепи","Parallel chains"),ic::GitFork,992,614};break;
        case Window::Expression:modalInfo={tr("Выразительность нот · MPE","Note expression · MPE"),ic::ChartSpline,1024,618};break;
        case Window::Links:modalInfo={tr("Связанный монтаж","Linked editing"),ic::Link2,990,606};break;
        case Window::Fades:modalInfo={tr("Фейды и переходы","Fades and crossfades"),ic::GitMerge,1018,614};break;
        case Window::ClipCurves:modalInfo={tr("Огибающие клипа","Clip envelopes"),ic::Spline,1018,614};break;
        case Window::Conductor:modalInfo={tr("Карта темпа и размера","Tempo and time signatures"),ic::ChartSpline,1018,614};break;
        case Window::Motion:modalInfo={tr("Модуляция","Modulation"),ic::Waves,1018,614};break;
        case Window::Macros:modalInfo={tr("Макросы цепочки","Rack macros"),ic::CircleGauge,982,612};break;
        case Window::Repair:modalInfo={tr("Спектральный редактор","Spectral editor"),ic::ScanLine,995,612};break;
        case Window::Phase:modalInfo={tr("Выравнивание дорожек","Track alignment"),ic::AlignHorizontalSpaceAround,1000,614};break;
        case Window::VstParameters:modalInfo={tr("Параметры плагина","Plug-in parameters"),ic::SlidersHorizontal,840,560};break;
        case Window::Replay:modalInfo={tr("Недавнее аудио","Recent audio"),ic::History,986,578};break;
        case Window::Imaging:modalInfo={tr("Стереоанализ","Stereo field"),ic::Radar,1178,712};break;
        case Window::Performance:modalInfo={tr("Нагрузка и задержка","Performance and latency"),ic::Cpu,963,609};break;
        case Window::Tune:modalInfo={tr("Высота и ноты MIDI","Pitch and MIDI notes"),ic::ChartSpline,1020,614};break;
        case Window::Warp:modalInfo={tr("Warp · Время и сетка","Warp · Timing and grid"),ic::AlignHorizontalSpaceAround,924,583};break;
        case Window::Follow:modalInfo={tr("Действие после запуска","Follow actions"),ic::ChevronsRight,622,486};break;
        case Window::Media:modalInfo={tr("Файлы проекта","Project media"),ic::FolderSearch,1144,680};break;
        case Window::Zones:modalInfo={tr("Мультисэмплер","Multisampler"),ic::Piano,1196,722};break;
        case Window::Balance:modalInfo={tr("Баланс микса","Mix balance"),ic::SlidersVertical,1184,716};break;
        case Window::Patterns:modalInfo={tr("Паттерны","Patterns"),ic::Grid2x2,1180,722};break;
        case Window::Writer:modalInfo={tr("Запись автоматизации","Automation recording"),ic::Spline,958,584};break;
        case Window::Surface:modalInfo={tr("Назначения MIDI и клавиш","MIDI and key mapping"),ic::SlidersVertical,1090,672};break;
        case Window::Rider:modalInfo={tr("Выравнивание громкости","Gain riding"),ic::ChartSpline,1180,706};break;
        case Window::Sends:modalInfo={tr("Посылы и возвраты","Sends and returns"),ic::Grid2x2,1240,722};break;
        case Window::Routes:modalInfo={tr("Группы и маршрутизация","Groups and routing"),ic::Network,850,560};break;
        case Window::AutoMix:modalInfo={tr("Автомикс","AutoMix"),ic::Disc3,1008,614};break;
        case Window::Album:modalInfo={tr("Альбом и выпуск","Album montage"),ic::Disc3,910,599};break;
        case Window::Codec:modalInfo={tr("Прослушивание кодеков","Codec preview"),ic::Headphones,758,572};break;
        case Window::Versions:modalInfo={tr("Варианты микса","Mix snapshots"),ic::GitCompareArrows,732,509};break;
        case Window::Stems:modalInfo={tr("Разделить на дорожки","Separate into stems"),ic::Split,710,521};break;
        case Window::Generator:modalInfo={tr("Тестовый сигнал","Test signal"),ic::AudioWaveform,554,338};break;
        case Window::Path:modalInfo={tr("Путь к файлу или папке","File or folder path"),ic::FolderOpen,655,255};break;
        case Window::Info:case Window::Entry:case Window::Question:
            modalInfo={dialog.title.c_str(),modal==Window::Question?ic::CircleHelp:modal==Window::Entry?ic::Pencil:ic::Info,568,
                modal==Window::Info||modal==Window::Question?clamp(195+int(dialog.body.size()/86)*22+int(std::count(dialog.body.begin(),dialog.body.end(),'\n'))*14,230,515):
                modal==Window::Entry?(dialog.body.empty()?198:242):220};break;
        default:return;
    }
    const auto kind=modal;
    bool first=nextFocus;
    bool allow=!busy()&&!picker&&!menuOpen();
    live=allow;
    bool hold=pressed,oldRight=rightClick;
    if(first)pressed=rightClick=false;
    float w=std::min(float(modalInfo.w),W-36),h=std::min(float(modalInfo.h),H-32);
    R b{std::round((W-w)*.5f),std::round((H-h)*.5f),w,h};
    box({0,0,W,H},alpha(pal.base,176));
    lift(b,10);box(b.inset(1),pal.panel,9);
    auto top=b.top(58).pad(17,0);
    glyph(top.left(28),modalInfo.sym,pal.accent,21);
    text(top.sub(40,0,w-138,top.h),modalInfo.title,19,pal.ink,Strong);
    box({b.x+1,top.bottom(),w-2,1},pal.line);
    if(icon({top.right()-24,top.cy()-14,28,28},ic::X,tr("Закрыть · Esc","Close · Esc"),false,pal.muted,18)||
        (allow&&!first&&ImGui::IsKeyPressed(ImGuiKey_Escape,false))){
        if(modal==Window::AutoMix&&dj.options&&ImGui::IsKeyPressed(ImGuiKey_Escape,false))djReset();
        else close();
        nextFocus=false;return;
    }
    auto content=b.foot(h-59).pad(22,16);
    clip(content.inset(-9));
    switch(kind){
        case Window::Assistant:assistantPanel(content);break;
        case Window::Archive:archivePanel(content);break;
        case Window::Templates:templatePanel(content);break;
        case Window::Record:recordingPanel(content);break;
        case Window::InputMatrix:inputMatrix(content);break;
        case Window::MidiOut:midiOutPanel(content);break;
        case Window::Takes:takesPanel(content);break;
        case Window::Settings:settingsPanel(content);break;
        case Window::Export:exportPanel(content);break;
        case Window::Queue:queuePanel(content);break;
        case Window::Report:reportPanel(content);break;
        case Window::Effects:effectsPanel(content);break;
        case Window::Presets:presetsPanel(content);break;
        case Window::Commands:commandPanel(content);break;
        case Window::Help:helpPanel(content);break;
        case Window::Stretch:stretchPanel(content);break;
        case Window::Tempo:rhythmPanel(content);break;
        case Window::Reference:referencePanel(content);break;
        case Window::Generator:generatorPanel(content);break;
        case Window::Sampler:padPanel(content);break;
        case Window::Slice:slicerPanel(content);break;
        case Window::Transform:transformPanel(content);break;
        case Window::Phase:phasePanel(content);break;
        case Window::VstParameters:pluginFinder(content);break;
        case Window::Replay:replayPanel(content);break;
        case Window::Imaging:imagingPanel(content);break;
        case Window::Performance:performancePanel(content);break;
        case Window::Tune:tunePanel(content);break;
        case Window::Warp:warpPanel(content);break;
        case Window::Repair:repairPanel(content);break;
        case Window::Envelope:envelopePanel(content);break;
        case Window::Parallel:parallelPanel(content);break;
        case Window::Control:controlPanel(content);break;
        case Window::ClipCurves:curvePanel(content);break;
        case Window::Expression:expressionPanel(content);break;
        case Window::Links:linkPanel(content);break;
        case Window::Fades:fadePanel(content);break;
        case Window::Conductor:tempoPanel(content);break;
        case Window::Motion:motionPanel(content);break;
        case Window::Macros:macroPanel(content);break;
        case Window::Follow:followPanel(content);break;
        case Window::Media:mediaPanel(content);break;
        case Window::Zones:zonePanel(content);break;
        case Window::Balance:balancePanel(content);break;
        case Window::Patterns:patternPanel(content);break;
        case Window::Writer:writerPanel(content);break;
        case Window::Surface:deskPanel(content);break;
        case Window::Rider:riderPanel(content);break;
        case Window::Sends:sendsPanel(content);break;
        case Window::Routes:routingPanel(content);break;
        case Window::AutoMix:djPanel(content);break;
        case Window::Album:albumPanel(content);break;
        case Window::Codec:codecPanel(content);break;
        case Window::Versions:mixPanel(content);break;
        case Window::Stems:stemPanel(content);break;
        case Window::Path:pickerPanel(content);break;
        default:messagePanel(content);
    }
    unclip();
    if(modal==kind)nextFocus=false;
    pressed=hold;rightClick=oldRight;
}
void Studio::messagePanel(R b){
    auto footer=b.foot(34);
    bool editText=modal==Window::Entry;
    bool canCancel=modal==Window::Question||editText;
    bool enter=live&&!nextFocus&&ImGui::IsKeyPressed(ImGuiKey_Enter,false);
    if(!dialog.body.empty()){
        R area=b.top(std::max(18.f,b.h-(editText?99:44)));
        int off=int(dialogScroll);
        clip(area);
        auto h=paragraph(area.left(area.w-14).shift(0,5-off),dialog.body,16,pal.text);
        unclip();
        int n=int(std::ceil(h))+9;
        scroll(area,off,n,int(area.h),47);
        scrollbar(area.end(7),off,n,int(area.h));
        dialogScroll=float(off);
    }
    if(editText)enter=entry({b.x,footer.y-56,b.w,37},"##input",dialog.buffer,sizeof dialog.buffer,"",nextFocus)||enter;
    auto yes=!dialog.yes.empty()?dialog.yes:canCancel?tr("Применить","Apply"):tr("Закрыть","Close");
    auto no=dialog.no.empty()?tr("Отмена","Cancel"):dialog.no;
    float w=std::max(126.f,width(yes,14,Strong)+34);
    if(canCancel&&button(footer.end(w+144).left(136),nullptr,no,Fill,{},14)){
        auto action=std::move(dialog.cancel);close();if(action)action();return;
    }
    if(dialog.alternate&&button(footer.left(171),nullptr,dialog.third,Plain,{},14,pal.red)){
        auto action=std::move(dialog.alternate);close();if(action)action();return;
    }
    if(button(footer.end(w),nullptr,yes,Primary,{},14)||enter){
        auto result=std::move(dialog);close();
        if(editText&&result.submit)result.submit(result.buffer);
        else if(result.confirm)result.confirm();
    }
}
void Studio::pickerPanel(R b){
    paragraph(b,tr("Системное окно выбора недоступно. Укажите полный путь или перетащите файл в основное окно.",
        "The system picker is unavailable. Enter a full path or drop a file on the main window."),15,pal.text);
    bool enter=entry(b.sub(0,58,b.w,37),"##path",manualPath,sizeof manualPath,"",nextFocus);
    if(button(b.foot(34).end(152),ic::Check,tr("Выбрать","Choose"),Primary)||enter){
        Path file=path(manualPath);
        if(!file.is_absolute())throw Error(tr("Укажите полный путь","Use an absolute path"));
        if(pickerKind==Pick::Open&&!fs::is_regular_file(file))throw Error(tr("Нет такого файла","File does not exist"));
        if(pickerKind==Pick::Folder&&!fs::is_directory(file))throw Error(tr("Нет такой папки","Folder does not exist"));
        auto cb=std::move(selected);close();
        if(pickerKind==Pick::Save&&fs::exists(file))ask(tr("Заменить файл?","Replace file?"),utf8(file),[cb,file]{cb({file});},tr("Заменить","Replace"));
        else if(cb)cb({file});
    }
}
void Studio::progressPanel(){
    live=true;
    box({0,0,W,H},alpha(pal.shadow,130));
    R p{W*.5f-246,H*.5f-83,492,166};
    lift(p);p=p.pad(22,21);
    float v=clamp(float(progressValue.load()),0.f,1.f);
    text(p.top(29).left(p.w-78),taskTitle,17,pal.ink,Strong);
    text(p.top(29).end(67),percent(v),16,pal.accent,Mono,Right);
    R line=p.sub(0,51,p.w,7);
    box(line,pal.base,4);box(line.left(p.w*v),pal.accent,4);
    if(progressCancellable&&(button(p.foot(32).end(133),nullptr,cancel?tr("Отмена…","Canceling…"):tr("Отменить","Cancel"),cancel?Disabled:Fill)||ImGui::IsKeyPressed(ImGuiKey_Escape,false)))cancel=true;
    live=false;
}
void Studio::helpPanel(R b){
    R nav=b.top(30);
    if(button(nav.left(169),ic::Keyboard,tr("Основные","Essential"),!helpPage?Active:Fill))helpPage=0;
    if(button(nav.sub(176,0,200,30),ic::Layers,tr("Монтаж и инструменты","Editing and devices"),helpPage?Active:Fill))helpPage=1;
    if(button(nav.end(224),ic::Search,tr("Поиск команд · Ctrl + K","Find commands · Ctrl + K"),Fill)){
        close();defer([this]{openCommands();});return;
    }
    b=b.foot(b.h-42);
    struct Key {const char* key;Text label;};
    const Key basic[]={
        {"Space",{"Воспроизведение и пауза","Play or pause"}},{"Enter",{"Стоп, ещё раз — в начало","Stop, twice to go home"}},
        {"Tab",{"Аранжировка и сцены","Arrangement and Session"}},{"Shift Tab",{"Развернуть редактор","Expand editor"}},
        {"F9",{"Запись аудио, MIDI или сцен","Record audio, MIDI or scenes"}},{"Ctrl I",{"Импорт звука, видео и MIDI","Import audio, video and MIDI"}},
        {"Ctrl S",{"Сохранить проект","Save project"}},{"Ctrl E",{"Экспорт аудио","Export audio"}},
        {"Ctrl T",{"Новая дорожка","New audio track"}},{"Ctrl Shift T",{"Новый инструмент","New instrument"}},
        {"Ctrl F",{"Выбрать эффект или VST","Browse devices and VSTs"}},{"F6",{"Анализ мастера","Master analysis"}},
        {"Ctrl ,",{"Настройки","Preferences"}},{"F11",{"Полный экран","Full screen"}},
        {"1  2  3  4",{"Выбор, диапазон, нож, MIDI","Select, range, razor, MIDI"}},
        {"Ctrl B",{"Разделить у курсора","Split at cursor"}},{"Ctrl D",{"Дублировать","Duplicate"}},
        {"Ctrl L",{"Зациклить выделение","Loop selection"}},{"G / Alt",{"Сетка / временно без сетки","Snap / temporarily ignore snap"}},
        {"M",{"Поставить маркер","Insert marker"}},{"A",{"Показать автоматизацию","Show automation"}},{"B",{"Открыть библиотеку","Toggle browser"}},
        {"Ctrl Z / Y",{"Отмена и возврат","Undo and redo"}},{"F / + / −",{"Весь проект и масштаб","Fit and zoom"}},
        {"K",{"Клавиатура MIDI","Computer MIDI keyboard"}},{"Z / X",{"Октава клавиатуры","Keyboard octave"}},
        {"Ctrl U",{"Квантизация MIDI","Quantize MIDI"}},{"Esc",{"Сброс нот и выделения","All notes off, deselect"}},
        {"F4",{"Альбом и выпуск","Album montage"}},{"F7",{"Варианты микса","Mix snapshots"}},
        {"F5",{"Сравнить с референсом","Reference bank"}},{"F12",{"Автомикс и переходы","AutoMix and transitions"}},
        {"F10",{"Очередь экспорта","Background export"}},{"Ctrl M",{"Макросы цепочки","Rack macros"}},
        {"F8",{"Прослушивание кодеков","Codec preview"}},{"Ctrl Shift M",{"Новый MIDI-клип","New MIDI clip"}}
    };
    const Key advanced[]={
        {"Ctrl Shift L",{"Ассистент мастеринга","Mastering assistant"}},{"Ctrl K",{"Поиск команд","Find commands"}},
        {"Ctrl Shift N",{"Шаблоны проектов","Project templates"}},{"Ctrl Shift S",{"Сохранить как…","Save as…"}},
        {"Ctrl Shift P",{"Синтезатор Poly","Poly synth"}},{"Ctrl Shift A",{"Арпеджиатор","Arpeggiator"}},
        {"Ctrl P",{"Преобразования нот и лад","MIDI tools and scale"}},{"Ctrl J",{"Нарезка и сэмплер","Slicing and sampler"}},
        {"Ctrl Alt C",{"Недавнее аудио","Recent audio"}},
        {"Ctrl Shift C",{"Захват сыгранных нот","Capture recent MIDI"}},{"Ctrl Shift O",{"Выходы MIDI и синхронизация","MIDI outputs and sync"}},
        {"Ctrl R",{"Настройки записи","Recording setup"}},{"Ctrl Shift R",{"Монтаж дублей","Comp takes"}},
        {"Ctrl W",{"Метки Warp","Warp markers"}},{"Ctrl H",{"Спектральная чистка","Spectral cleanup"}},
        {"Ctrl G",{"Добавить группу","Add group"}},{"Ctrl Shift G",{"На уровень выше","Remove from group"}},
        {"F3",{"Маршрутизация","Routing"}},{"Ctrl Shift E",{"Фоновый экспорт","Background export"}},
        {"Ctrl A",{"Выделить всё","Select all"}},{"Ctrl X / C / V",{"Вырезать, копировать, вставить","Cut, copy and paste"}},
        {"Ctrl Shift J",{"Объединить клипы","Consolidate"}},{"Ctrl Alt T",{"Карта темпа","Tempo map"}},{"Ctrl Alt E",{"Огибающие клипа","Clip envelopes"}},
        {"Ctrl Alt M",{"Выразительность нот · MPE","Note expression · MPE"}},
        {"Ctrl Alt L",{"Связанный монтаж","Linked editing"}},{"Ctrl Alt F",{"Фейды и переходы","Fades and crossfades"}},{"Ctrl Alt B",{"Разрез по нулю","Split at zero crossing"}},
        {"Ctrl Shift U",{"Модуляция","Modulation"}},{"Ctrl Shift Y",{"ИИ и скрипты","AI & Scripts"}},
        {"Ctrl Shift D",{"Повторить время","Duplicate time"}},{"Ctrl Shift I",{"Вставить тишину","Insert silence"}},
        {"Ctrl Shift V",{"Вставить со сдвигом","Paste time"}},{"Ctrl Shift Del",{"Удалить время","Delete time"}},
        {"Shift Del",{"Удалить со сдвигом","Ripple delete"}},{"F2",{"Переименовать","Rename"}},
        {"0 / R",{"Заглушить / реверс клипа","Mute clip / reverse"}},{"C",{"Метроном","Metronome"}},
        {"Home / End",{"Начало / конец","Start / end"}},
        {"Alt + drag",{"Изгиб кривой автоматизации","Bend automation"}},
        {"Ctrl Shift drag",{"Рисовать ступени","Paint envelope steps"}},
        {"Shift + drag",{"Точная регулировка","Fine adjustment"}},{"Ctrl + click",{"Ввод числа для ручки","Enter knob value"}}
    };
    auto keys=helpPage?advanced:basic;
    int total=helpPage?int(std::size(advanced)):int(std::size(basic));
    int rows=(total+1)/2;
    float h=(b.h-60)/rows,w=(b.w-26)/2;
    for(int i=0;i<total;++i){
        auto& e=keys[i];
        R row{b.x+(i/rows)*(w+26),b.y+(i%rows)*h,w,h};
        box(row.left(124).pad(0,2),pal.control,4);
        text(row.left(124),e.key,12.5f,pal.accent,Mono,Center);
        text(row.sub(137,0,w-137,h),e.label.get(),13.4f,pal.text);
    }
    box(b.foot(55).top(1),pal.line);
    paragraph(b.foot(40),tr("Ручки можно вращать колёсиком. Shift — точная регулировка. Ctrl + щелчок — числовой ввод. Двойной щелчок возвращает исходное значение. В macOS вместо Ctrl используйте Command.",
                           "Use the mouse wheel on knobs. Hold Shift for finer control, Ctrl-click for numeric entry and double-click to reset. Use Command instead of Ctrl on macOS."),14,pal.muted);
}
}
