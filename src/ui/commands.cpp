#include "studio.hpp"
#include <sstream>

namespace ml::ui {
namespace {
constexpr Text helpGroup{"Справка","Help"},deviceGroup{"Устройства","Devices"},setup{"Настройки","Preferences"};
int matchCost(const Choice& item,const string& full,const string& term){
    auto token=term.c_str();
    if(!SDL_strcasecmp(item.key.c_str(),token)||!SDL_strcasecmp(item.title.c_str(),token))return 0;
    for(auto* s:{item.title.c_str(),item.alternative})
        if(s)if(auto p=SDL_strcasestr(s,token))return p==s?1:2;
    if(SDL_strcasestr(item.key.c_str(),token))return 3;
    return SDL_strcasestr(full.c_str(),token)?5:-1;
}
}
void Studio::openCommands(){
    if(recording()){message(tr("Сначала завершите запись","End recording first"));return;}
    commands={};
    auto append=[&](Text group,Choice action,string notes={}){
        if(!action.trigger||action.key=="Ctrl K")return;
        auto& key=action.key;
        if(key=="Ctrl Shift L")notes+=" мастеринг авто автобаланс помощник auto master LUFS EQ dBTP";
        if(key=="F12")notes+=" DJ bpm beats микс переходы бит";
        if(key=="Ctrl Shift E")notes+=" F10 очередь queue рендер render";
        if(key=="Ctrl Shift Z")notes+=" Ctrl Y";
        if(key=="Ctrl Alt E")notes+=" clip envelopes automatic automation volume gain velocity pan balance width gate release transpose огибающие клипа велосити уровень громкость панорама кривые";
        if(key=="Ctrl Alt I")notes+=" stereo oscilloscope phase polar scope side mono осциллограф гониометр баланс ширина фаза";
        if(key=="Ctrl Alt O")notes+=" missing file collect offline relink audio нет звука пропавшие восстановление подмена перенос";
        if(key=="Ctrl Alt P")notes+=" pattern drum machine channel rack ритм драм машина шаги";
        if(key=="Ctrl Alt J")notes+=" sampler SFZ instruments velocity ranges zones сэмплы семплы зоны слои";
        if(key=="Ctrl Alt G")notes+=" положение баланс микшер каналы громкость конфликт относительный трим relative balance levels LUFS";
        if(key=="Ctrl Alt M")notes+=" midi note expression pitch velocity slide pressure полифония миди высота тембр нажим кривые нот";
        if(key=="Ctrl Alt L")notes+=" linked tracks phase locked editing multiple comping связать монтаж синхронно дорожки общие дубли микрофоны";
        if(key=="Ctrl Alt F")notes+=" переход стык фейд кроссфейд затухание склейка fades crossfade transition clip edges";
        if(key=="Ctrl Alt B")notes+=" монтаж граница стык ноль разрез через ноль split zero crossing";
        if(key=="Ctrl Alt T")notes+=" BPM размер такта скорость ускорение замедление ритм tempo signature change ramp warp meter conductor";
        if(key=="Ctrl Shift U")notes+=" LFO Envelope follower Shaper сайдчейн ducking пульсация модулятор огибающая ЛФО";
        if(key=="Ctrl Shift Y")notes+=" MCP AI ИИ JSON агенты помощник управление control terminal cli script агент codex";
        if(key=="Ctrl H")notes+=" реставрация шум шумоподавление denoise noise repair declick";
        if(key=="Ctrl P")notes+=" лад ноты pitch piano groove scale грув";
        if(key=="Ctrl J")notes+=" sampler семплер сэмплер slice slicing";
        if(key=="Ctrl W")notes+=" варп растяжение stretch";
        if(key=="Ctrl Shift B")notes+=" CPU DSP buffer delay xrun задержка нагрузка пропуски буфер";
        if(key=="Ctrl Shift F")notes+=" фаза фазировка задержка полярность phase correlation polarity track delay";
        if(key=="Ctrl Shift W")notes+=" мелодия вокал интонация ноты автотюн melody pitch correction auto tune tuning MIDI";
        if(action.symbol==ic::Split&&key.empty())notes+=" stems demucs вокал разделение vocal";
        if(action.symbol==ic::Settings2)notes+=" options параметры";
        string full=string(group.ru)+" "+group.en+" "+notes;
        commands.items.push_back({std::move(action),group,std::move(full),0});
    };
    auto addMenu=[&](Text group,Choices list){
        for(auto& action:list)append(group,std::move(action));
    };
    addMenu({"Файл","File"},menuFile());addMenu({"Правка","Edit"},menuEdit());
    addMenu({"Дорожки","Tracks"},menuTrack());addMenu({"Звук","Audio"},menuAudio());
    addMenu({"Вид","View"},menuView());addMenu(helpGroup,menuHelp());
    constexpr Text titles[]={{"Тема, язык и масштаб","Theme, language and scale"},{"Аудиовыход, буфер и частота","Audio output, buffer and rate"},
        {"Папки и поиск VST","VST folders and scan"},{"Форматы и файлы","Formats and files"},{"Настройки экспорта","Export preferences"},{"Вход MIDI","MIDI input"},{"Мониторинг и каналы Cue","Monitor and Cue routing"}};
    const char* tags[]={"сменить русский английский интерфейс Russian English appearance GUI FPS","динамики задержка speakers latency sample rate",
        "плагин поиск VST2 VST3 plugins plug-ins","папки импорт видео video import folders","dither дизеринг WAV MP3 FLAC","клавиатура keyboard контроллер controller","стереопары наушники колонки мониторы метроном headphones crossfeed speaker PFL"};
    for(int i=0;i<int(std::size(titles));++i)append(setup,Choice(titles[i],[this,i]{settingsPage=i;show(Window::Settings);},ic::Settings2),tags[i]);
    for(int i=0;i<int(Workspace::Count);++i){
        auto& info=starterInfo(Workspace(i));
        append({"Шаблоны","Templates"},Choice(info.title,[this,i]{starter.page=0;startFromTemplate(i);},ic::LayoutTemplate),
               string(info.summary.ru)+" "+info.summary.en);
    }
    for(int i=0;i<int(Fx::Plugin);++i){
        auto& info=device(Fx(i));
        if(Fx(i)==Fx::Poly||Fx(i)==Fx::Arp)continue;
        append(deviceGroup,Choice(info.name,[this,i]{insertFx(Slot(Fx(i)));},ic::Blocks,"",false,bus().fx.size()>=maxSlots),
            string(info.summary.ru)+" "+info.summary.en+" добавить add FX");
    }
    for(int i=0;i<int(prefs.plugins.size());++i){
        auto& p=prefs.plugins[i];
        append({"Плагины","Plug-ins"},Choice(p.name,[this,i]{addPlugin(prefs.plugins.at(i));},ic::Plug),
               p.vendor+" "+p.label()+" vst");
    }
    show(Window::Commands);
}
void Studio::commandPanel(R b){
    auto& q=commands;
    auto input=b.top(40);
    bool enter=entry(input,"##command",q.input,sizeof q.input,tr("Введите название или сочетание клавиш…","Type a name or shortcut…"),nextFocus);
    if(!q.filtered||q.previous!=q.input){
        q.filtered=true;q.row=q.offset=0;q.previous=q.input;q.matches.clear();
        string query=q.input;
        for(auto& c:query)if(c=='+'||c=='\t')c=' ';
        std::istringstream parser(query);
        vector<string> terms;
        for(string token;parser>>token;)terms.push_back(token);
        auto rank=[](const Choice& c){
            const char* first[]={"Ctrl Shift N","Ctrl I","F12","Ctrl Shift P","Ctrl F","Ctrl Shift L","F6","Ctrl ,","Ctrl E","F1"};
            for(int i=0;i<int(std::size(first));++i)if(c.key==first[i])return i;
            return 50;
        };
        for(int i=0;i<int(q.items.size());++i){
            auto& e=q.items[i];
            e.rank=terms.empty()?rank(e.action):0;
            for(auto& word:terms){
                int value=matchCost(e.action,e.keywords,word);
                if(value<0){e.rank=-1;break;}
                e.rank+=value;
            }
            if(e.rank<0)continue;
            if(e.action.disabled)e.rank+=400;
            q.matches.push_back(i);
        }
        std::stable_sort(q.matches.begin(),q.matches.end(),[&](int a,int b){return q.items[a].rank<q.items[b].rank;});
    }
    auto list=b.sub(0,55,b.w,b.h-96);
    int total=int(q.matches.size()),rows=std::max(1,int(list.h/38));
    if(!total){
        glyph(list.top(list.h*.80f),ic::Search,pal.faint,30);
        text(list,tr("Нет подходящих команд","No matching commands"),15,pal.text,Strong,Center);
    }else{
        bool prev=ImGui::IsKeyPressed(ImGuiKey_UpArrow),next=ImGui::IsKeyPressed(ImGuiKey_DownArrow);
        if(live&&(prev||next)){
            q.row=(q.row+(prev?total-1:1))%total;
            q.offset=clamp(q.offset,q.row-rows+1,q.row);
        }
        scroll(list,q.offset,total,rows,2);
        q.row=clamp(q.row,q.offset,std::min(total-1,q.offset+rows-1));
        float h=list.h/rows;
        for(int i=q.offset;i<std::min(total,q.offset+rows);++i){
            auto& result=q.items[q.matches[i]];
            auto& a=result.action;
            auto row=list.sub(0,(i-q.offset)*h,list.w-10,h-3);
            bool on=i==q.row;
            if(on||hot(row))box(row,on?blend(pal.panel,pal.accent,.18f):pal.hot,5);
            C tone=a.disabled?pal.faint:on?pal.accent:a.on?pal.mint:pal.muted;
            glyph(row.left(42),a.symbol?a.symbol:ic::ChevronRight,tone,16);
            text(row.sub(45,0,row.w-292,row.h),a.title,14,a.disabled?pal.faint:pal.ink,Strong);
            text(row.sub(row.w-233,0,96,row.h),result.group.get(),12,a.disabled?pal.faint:pal.muted);
            if(!a.key.empty()){
                auto badge=row.end(128).pad(5,6);
                box(badge,pal.graph,4);
                text(badge,a.key,12.5f,tone,Mono,Center);
            }
            if(hot(row)&&!a.disabled)pointer();
            if(a.disabled)hint(row,tr("Недоступно для текущего выделения","Unavailable for this selection"));
            if((hit(row)||(live&&enter&&on&&!nextFocus))&&!a.disabled){
                auto run=std::move(a.trigger);
                close();defer(std::move(run));return;
            }
        }
        scrollbar(list.end(4),q.offset,total,rows);
    }
    box(b.foot(34).top(1),pal.line);
    text(b.foot(23).left(160),fmt(tr("Команд · %d","Commands · %d"),total),13,pal.muted);
    text(b.foot(23).end(b.w-166),tr("↑  ↓   Выбор       Enter   Выполнить       Esc   Закрыть","↑  ↓   Select       Enter   Run       Esc   Close"),12.6f,pal.muted,Regular,Right);
}
}
