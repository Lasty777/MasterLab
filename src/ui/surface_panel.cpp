#include "studio.hpp"

namespace ml::ui {
using surface::Command;
using surface::Kind;
using surface::Place;
using DeskMode=surface::Mode;
using surface::Mapping;
using surface::Input;
static string keyText(int n){
    if(n<10)return std::to_string(n);
    if(n<36)return string(1,char('A'+n-10));
    if(n<46)return "Num "+std::to_string(n-36);
    return "F"+std::to_string(n-46+13);
}
static string deskLabel(Input input,bool channel=true){
    if(input.kind==Kind::Key)return (input.channel?"Shift + ":"")+keyText(input.number);
    string label=input.kind==Kind::Note?noteName(input.number):"CC "+std::to_string(input.number);
    if(channel)label+=fmt("  ·  CH %d",input.channel);
    return label;
}
static const char* placeText(Place place){
    switch(place){
        case Place::Track:return tr("Дорожка","Track");
        case Place::Bank:return tr("В банке","In bank");
        case Place::Selected:return tr("Выбранная","Selected");
        case Place::Master:return tr("Мастер","Master");
        case Place::Group:return tr("Группа","Group");
        default:return tr("Возврат","Return");
    }
}
static string placeLabel(const Mapping& m,int page,bool detail=false){
    string what;
    if(m.strip()){
        what=placeText(m.place);
        if(m.place==Place::Bank)what=fmt(tr("Банк %d  ·  тр. %d","Bank %d  ·  tr. %d"),m.index+1,page*surface::bankSize+m.index+1);
        else if(m.place==Place::Return)what+=fmt(" %c",'A'+m.index);
        else if(m.positions()>1)what+=" "+std::to_string(m.index+1);
    }
    if(m.arguments()>1){
        if(!what.empty())what+="   /   ";
        if(m.command==Command::Send)what+=char('A'+m.argument);
        else{
            if(m.command==Command::Slot||m.command==Command::Scene)what+=tr("Сцена ","Scene ");
            if(m.command==Command::Marker)what+=tr("Маркер ","Marker ");
            if(m.command==Command::Macro)what+=tr("Макро ","Macro ");
            what+=std::to_string(m.argument+1);
        }
    }
    if(what.empty()&&detail)what=m.command==Command::Cross?tr("Мастер","Master"):tr("Общее","Global");
    return what;
}
void Studio::deskEdit(int index,bool learn){
    auto& p=prefs.controls;
    desk.hint.clear();desk.received=false;desk.learn=learn;desk.editing=index;desk.count=1;
    auto& m=desk.draft;
    if(index>=0&&index<int(p.items.size())){m=p.items[index];return;}
    desk.editing=-1;
    m={};m.source.number=1;
    for(int i=1;i<120;++i){
        m.source.number=i;
        if(i!=64&&p.find(m.source)<0)break;
    }
}
void Studio::openDesk(){
    if(recording()){message(tr("Сначала завершите запись","Finish recording first"),true);return;}
    panic();desk.scroll=0;
    deskEdit(prefs.controls.items.empty()?-1:0);
    show(Window::Surface);
}
void Studio::deskPanel(R r){
    auto& p=prefs.controls;
    auto& d=desk;
    auto& draft=d.draft;
    deskKeys(true);
    int total=int(p.items.size());
    auto top=r.top(34);
    if(toggle(top.left(145),p.enabled?tr("Включено","Enabled"):tr("Выключено","Disabled"),p.enabled)){
        desk.trackers={};panic();
    }
    auto device=top.sub(163,0,r.w-419,34);
    string port=midi.active()?prefs.midiInput:string(tr("Выбрать MIDI-вход","Choose a MIDI input"));
    if(button(device,ic::Cable,port,Fill,tr("Настройки MIDI","MIDI settings"),13,midi.active()?pal.mint:pal.text)){
        close();settingsPage=5;show(Window::Settings);return;
    }
    auto bank=top.end(240);
    auto step=surface::bankSize;
    if(icon(bank.left(33),ic::ChevronLeft,tr("Предыдущий банк","Previous bank")))deskPage(d.page-1);
    if(icon(bank.end(33),ic::ChevronRight,tr("Следующий банк","Next bank")))deskPage(d.page+1);
    auto chooseBank=bank.pad(38,0);
    auto bankName=[=](int n){return fmt(tr("Дорожки %d–%d","Tracks %d–%d"),n*step+1,(n+1)*step);};
    if(select(chooseBank,bankName(d.page),tr("Диапазон для назначений «В банке»","Tracks addressed by In bank mappings"),pal.mint)){
        vector<string> names;
        for(int i=0;i<surface::pages;++i)names.push_back(bankName(i));
        options(chooseBank,names,d.page,[this](int i){deskPage(i);});
    }
    auto foot=r.foot(34);
    float right=clamp(r.w*.427f,405.f,455.f);
    auto middle=r.sub(0,49,r.w,r.h-96);
    auto list=middle.left(r.w-right-13);
    auto editor=middle.end(right);
    box(list,pal.graph,7);outline(list,pal.line,7);
    box(editor,pal.head,7);outline(editor,pal.line,7);
    auto heading=list.pad(11,7).top(30);
    text(heading.left(heading.w-147),fmt(tr("Назначения    %d / %d","Mappings    %d / %d"),total,surface::capacity),14,pal.ink,Strong);
    if(button(heading.end(140),ic::Plus,tr("Добавить","Add mapping"),Fill,tr("Затем нажмите клавишу или поверните ручку","Then press a key or move a control"),12.6f)){
        deskEdit(-1,true);
    }
    auto names=list.sub(1,44,list.w-2,26);
    box(names,pal.panel);
    float src=clamp(list.w*.28f,129.f,160.f),cmd=clamp(list.w*.33f,143.f,201.f);
    auto col=[=](R row,int i){
        return i==0?row.sub(9,0,src-14,row.h):i==1?row.sub(src,0,cmd-7,row.h):
                row.sub(src+cmd,0,row.w-src-cmd-43,row.h);
    };
    text(col(names,0),tr("Источник","Source"),12,pal.muted,Strong);
    text(col(names,1),tr("Действие","Action"),12,pal.muted,Strong);
    text(col(names,2),tr("Назначение","Destination"),12,pal.muted,Strong);
    auto rows=list.sub(2,71,list.w-4,list.h-78);
    int visible=std::max(1,int(rows.h/35));
    float size=std::min(40.f,rows.h/visible);
    scroll(rows,d.scroll,total,visible);
    scrollbar(rows.end(5),d.scroll,total,visible);
    if(!total){
        auto y=rows.cy();
        auto sample=R{rows.cx()-78,y-92,156,62};
        for(int i=0;i<8;++i){
            auto f=sample.sub(i*20,0,16,62);
            float pos=.18f+.3f*(1+std::sin((i+1)*1.72f));
            auto color=i%3==0?pal.accent:pal.mint;
            box(f.pad(6,0),pal.control,2);
            box(f.pad(6,0).foot(62*pos),alpha(color,120),2);
            box(f.sub(1,62*(1-pos)-3,14,7),color,2);
        }
        text(R{rows.x,y-19,rows.w,32},tr("Управляйте без мыши","Control the studio without a mouse"),16,pal.ink,Strong,Center);
        text(R{rows.x,y+13,rows.w,26},tr("Начните с кнопки, фейдера или клавиши","Start with a button, fader or keyboard key"),13,pal.muted,Regular,Center);
        if(button({rows.cx()-98,y+54,196,33},d.learn?ic::Radio:ic::Plus,
            d.learn?tr("Ожидаю сигнал…","Listening…"):tr("Первое назначение","First mapping"),Active)){
            d.learn=!d.learn;d.hint.clear();
        }
    }
    for(int i=0;i<visible&&i+d.scroll<total;++i){
        int n=i+d.scroll;
        auto& m=p.items[n];
        auto row=rows.sub(0,i*size,rows.w-5,size-1);
        auto hitArea=row.left(row.w-42);
        bool selected=n==d.editing;
        bool flashing=d.event==m.source&&clock-d.signal<.28;
        C c=m.source.kind==Kind::CC?pal.mint:m.source.kind==Kind::Note?pal.accent:pal.gold;
        bool busySource=deskConflict(m.source);
        auto color=busySource?pal.gold:c;
        if(selected||hot(hitArea)||flashing||i%2)box(row,selected?alpha(pal.accent,36):flashing?alpha(c,39):hot(hitArea)?pal.hot:pal.panel,4);
        if(selected)box(row.left(3).pad(0,4),pal.accent,2);
        auto s=col(row,0);
        glyph(s.left(18),busySource?ic::Info:m.source.kind==Kind::CC?ic::SlidersVertical:m.source.kind==Kind::Note?ic::Piano:ic::Keyboard,color,14);
        text(s.end(s.w-23),deskLabel(m.source),12.2f,color,Strong);
        text(col(row,1),surface::title(m.command),12.8f,pal.ink,Strong);
        text(col(row,2),placeLabel(m,d.page,true),12.2f,pal.text);
        if(hot(hitArea)){
            pointer();
            auto* channel=doc.bus(m.resolve(doc,edit.track,d.page));
            string full=placeLabel(m,d.page,true);
            if(channel&&m.strip())full+="    ·    "+channel->name;
            if(m.continuous())full+="    ·    "+string(surface::modeName(m.mode));
            hint(hitArea,busySource?string(tr("Этот вход занят в проекте или настройках MIDI","This input is assigned by the project or MIDI settings")):full);
        }
        if(hit(hitArea))deskEdit(n);
        if(icon(row.end(34).pad(1,2),ic::Trash2,tr("Удалить назначение","Delete mapping"),false,pal.muted,14)){
            p.items.erase(p.items.begin()+n);
            if(p.items.empty())p.enabled=false;
            d.trackers={};
            deskEdit(std::min(n,int(p.items.size())-1));return;
        }
    }
    auto card=editor.pad(14,12);
    float h=clamp((card.h-64)/8.f,29.f,40.f);
    auto row=[&](int i){return card.sub(0,i*h,card.w,h-5);};
    auto title=row(0);
    text(title.left(title.w-155),d.editing>=0?tr("Правка назначения","Edit mapping"):tr("Новое назначение","New mapping"),15,pal.ink,Strong);
    if(button(title.end(151),d.learn?ic::Radio:ic::AudioLines,d.learn?tr("Жду сигнал…","Listening…"):tr("Распознать","Learn"),d.learn?Active:Fill,
            tr("Нажмите клавишу компьютера, пэд или поверните ручку MIDI","Press a keyboard key, tap a MIDI pad or turn a knob"),12.8f)){
        d.learn=!d.learn;d.hint.clear();
    }
    auto inputs=row(1);
    auto type=inputs.left(120),note=inputs.sub(128,0,inputs.w-242,inputs.h),channel=inputs.end(106);
    auto& srcInput=draft.source;
    vector<string> types={"MIDI CC",tr("Нота MIDI","MIDI note"),tr("Клавиша","Key")};
    if(select(type,types[int(srcInput.kind)],{},pal.mint))options(type,types,int(srcInput.kind),[this](int i){
        desk.draft.source=Input{Kind(i),i==0?1:i==1?36:1,i==2?0:1};
        if(i&&desk.draft.continuous()){desk.draft.command=Command::PlayPause;desk.draft.index=desk.draft.argument=0;}
        desk.learn=false;desk.hint.clear();
    });
    if(select(note,deskLabel(srcInput,false))){
        Choices choices;
        int n=srcInput.kind==Kind::Note?128:srcInput.kind==Kind::CC?120:surface::keyCount;
        for(int i=0;i<n;++i){
            auto source=srcInput;source.number=i;
            auto label=srcInput.kind==Kind::Key?keyText(i):deskLabel(source,false);
            if(source.kind==Kind::Note)label+=fmt("   ·   %d",i);
            choices.emplace_back(label,[this,i]{desk.draft.source.number=i;desk.learn=false;desk.hint.clear();},nullptr,
                p.find(source)>=0?"•":"",srcInput.number==i,!source.valid());
        }
        pop(std::move(choices),note,164);
    }
    bool keyboardInput=srcInput.kind==Kind::Key;
    if(select(channel,keyboardInput?(srcInput.channel?"Shift":tr("Без Shift","No Shift")):fmt("CH %d",srcInput.channel))){
        vector<string> labels;
        if(keyboardInput)labels={tr("Без Shift","No Shift"),"Shift"};
        else for(int i=1;i<=16;++i)labels.push_back("CH "+std::to_string(i));
        options(channel,labels,srcInput.channel-(keyboardInput?0:1),[this,keyboardInput](int i){
            desk.draft.source.channel=i+(keyboardInput?0:1);desk.learn=false;desk.hint.clear();
        });
    }
    auto pulse=row(2);
    bool active=clock-d.signal<1.6;
    auto meter=pulse.end(135).pad(0,clamp((pulse.h-8)*.5f,0.f,20.f));
    for(int i=0;i<22;++i){
        float w=meter.w/22;
        bool lit=active&&i<d.value*22.f/127;
        box(meter.sub(w*i,0,w-2,meter.h),lit?(i<17?pal.mint:pal.accent):pal.graph,1.3f);
    }
    string state=active?deskLabel(d.event)+"   ·   "+std::to_string(d.value):
        d.learn?tr("Нажмите клавишу или пэд","Press a key or pad"):tr("Сигнал контроллера","Controller input");
    text(pulse.left(pulse.w-142),state,12.4f,active?pal.mint:pal.muted,Mono);
    auto target=row(3);
    text(target.left(105),tr("Действие","Action"),13,pal.text);
    R cmdPick=target.end(target.w-109);
    if(select(cmdPick,surface::title(draft.command),{},pal.accent)){
        Choices rows;
        for(int i=0;i<int(Command::Count);++i){
            auto c=Command(i);
            if(c==Command::Volume&&srcInput.kind!=Kind::CC)break;
            if(c==Command::Scene||c==Command::Select||c==Command::Volume)rows.emplace_back();
            rows.emplace_back(surface::title(c),[this,c]{
                auto& m=desk.draft;m.command=c;
                if(m.positions()==0)m.place=Place::Bank;
                if(m.index>=m.positions())m.index=0;
                if(m.argument>=m.arguments())m.argument=0;
                desk.hint.clear();
            },c<Command::Scene?ic::Play:c<Command::Select?ic::Grid2x2:c<Command::Volume?ic::ToggleRight:ic::SlidersVertical,"",draft.command==c);
        }
        pop(std::move(rows),cmdPick,265);
    }
    auto pos=row(4);
    if(draft.strip()){
        auto pick=pos.left(draft.arguments()>1?148:174);
        if(select(pick,placeText(draft.place))){
            Choices list;
            for(int i=0;i<=surface::lastPlace;++i){
                auto probe=draft;probe.place=Place(i);
                if(!probe.positions())continue;
                list.emplace_back(placeText(Place(i)),[this,i]{
                    desk.draft.place=Place(i);desk.draft.index=0;desk.hint.clear();
                },nullptr,"",draft.place==Place(i));
            }
            pop(std::move(list),pick,187);
        }
        auto number=pos.sub(pick.w+7,0,pos.w-pick.w-7-(draft.arguments()>1?127:0),pos.h);
        auto count=draft.positions();
        if(count>1){
            auto label=[&](int k){
                string s=draft.place==Place::Return?string(1,char('A'+k)):std::to_string(k+1);
                auto probe=draft;probe.index=k;
                if(auto* b=doc.bus(probe.resolve(doc,edit.track,d.page)))s+="   ·   "+b->name;
                return s;
            };
            if(select(number,label(draft.index),label(draft.index))){
                vector<string> names;
                for(int k=0;k<count;++k)names.push_back(label(k));
                options(number,names,draft.index,[this](int i){desk.draft.index=i;desk.hint.clear();},214);
            }
        }else if(auto* b=doc.bus(draft.resolve(doc,edit.track,d.page)))text(number,b->name,13,pal.muted);
    }
    if(draft.arguments()>1){
        if(!draft.strip())text(pos.left(109),tr("Назначение","Destination"),13,pal.text);
        R arg=pos.end(draft.strip()?120:pos.w-109);
        auto name=[&](int i){
            switch(draft.command){
                case Command::Macro:return fmt(tr("Макро %d","Macro %d"),i+1);
                case Command::Send:return fmt(tr("Посыл %c","Send %c"),'A'+i);
                case Command::Marker:{
                    string text=fmt(tr("Маркер %d","Marker %d"),i+1);
                    if(i<int(doc.markers.size()))text+="   ·   "+doc.markers[i].title;
                    return text;
                }
                default:return fmt(tr("Сцена %d","Scene %d"),i+1);
            }
        };
        if(select(arg,name(draft.argument))){
            vector<string> labels;
            for(int i=0;i<draft.arguments();++i)labels.push_back(name(i));
            options(arg,labels,draft.argument,[this](int i){desk.draft.argument=i;desk.hint.clear();},167);
        }
    }
    if(draft.continuous()){
        auto response=row(5);
        text(response.left(106),tr("Режим","Response"),13,pal.text);
        auto pick=response.end(response.w-109-(draft.mode>=DeskMode::Twos?92:0));
        auto description=tr("При подхвате уровень меняется только после пересечения текущего значения.",
                             "With Pickup the physical control must reach the current value before it takes over.");
        if(select(pick,surface::modeName(draft.mode),description)){
            vector<string> labels;
            for(int i=0;i<=int(DeskMode::Sign);++i)labels.push_back(surface::modeName(DeskMode(i)));
            options(pick,labels,int(draft.mode),[this](int i){desk.draft.mode=DeskMode(i);},223);
        }
        if(draft.mode>=DeskMode::Twos){
            const int steps[]={16,32,64,100,127,256,512,1024,2048,4096};
            auto option=response.end(86);
            if(select(option,std::to_string(draft.steps),tr("Шагов от начала до конца","Steps across the entire range"))){
                Choices list;
                for(int n:steps)list.emplace_back(std::to_string(n),[this,n]{desk.draft.steps=n;},nullptr,"",draft.steps==n);
                pop(std::move(list),option,104);
            }
        }
        auto bounds=row(6);
        text(bounds.left(106),tr("Диапазон, %","Range, %"),13,pal.text);
        float side=(bounds.w-155)/2;
        auto percent=valueParam("",0,100,50,.1f);
        auto control=[&](R b,float& a){
            float percentValue=a*100;
            if(field(b,percentValue,percent,false,tr("Потяните вверх или вниз","Drag up or down"),pal.mint,false))a=percentValue*.01f;
        };
        control(bounds.sub(109,0,side,bounds.h),draft.low);
        control(bounds.end(side),draft.high);
        if(icon(bounds.sub(115+side,0,34,bounds.h),ic::ArrowLeftRight,tr("Поменять местами","Reverse range")))std::swap(draft.high,draft.low);
        auto scale=row(7).pad(2,0);
        auto lo=scale.x+scale.w*std::min(draft.low,draft.high),hi=scale.x+scale.w*std::max(draft.low,draft.high);
        box({scale.x,scale.cy()-2,scale.w,4},pal.graph,2);
        if(hi>lo)box({lo,scale.cy()-2,hi-lo,4},pal.mint,2);
        circ(scale.x+draft.low*scale.w,scale.cy(),4,pal.mint);
        circ(scale.x+draft.high*scale.w,scale.cy(),4,pal.accent);
        if(h>=35){
            Automation a;
            switch(draft.command){
                case Command::Pan:a.target=Target::Pan;break;
                case Command::Width:a.target=Target::Width;break;
                case Command::Trim:a.target=Target::Trim;break;
                case Command::Send:a.target=sendTarget(draft.argument);break;
                case Command::Macro:a.target=Target::Macro;break;
                case Command::Cross:a.target=Target::Crossfade;break;
                default:break;
            }
            auto range=a.param();
            auto actual=scale.shift(0,24);
            text(actual.left(actual.w*.46f),range.value(range.actual(draft.low)),12.5f,pal.mint,Mono);
            text(actual.end(actual.w*.46f),range.value(range.actual(draft.high)),12.5f,pal.accent,Mono,Right);
        }
    }else{
        auto info=card.sub(0,h*5+3,card.w,h*3-13);
        box(info,pal.graph,5);
        glyph(info.sub(11,10,23,21),ic::Info,pal.muted);
        paragraph(info.sub(42,9,info.w-53,info.h-10),srcInput.kind==Kind::CC?
                tr("Кнопка срабатывает на значении от 64 до 127. Для повторного запуска опустите значение ниже 64.",
                   "A value of 64 or more activates the button. Return below 64 before pressing again."):
                srcInput.kind==Kind::Note?tr("Назначенная нота управляет командой. Инструмент её не получает.",
                   "This note controls the action and is consumed before instrument playback."):
                tr("В режиме игры на клавиатуре (K) назначения клавиш приостанавливаются.",
                   "Key mappings pause while the computer piano (K) is active."),13.3f,pal.muted);
    }
    int duplicate=p.find(srcInput);
    bool taken=duplicate>=0&&duplicate!=d.editing;
    bool valid=draft.valid()&&!taken&&(total<surface::capacity||d.editing>=0);
    auto bottom=card.foot(34);
    bool multiple=d.editing<0&&(draft.positions()>1?draft.positions()-draft.index>=8:draft.arguments()-draft.argument>=8);
    auto warning=d.hint;
    if(warning.empty()){
        if(taken)warning=tr("Источник уже назначен. Выберите его в списке.","Input in use. Select it in the mapping list.");
        else if(deskConflict(srcInput))warning=tr("Приоритет у MIDI Learn, MPE или педали.","MIDI Learn, MPE or sustain takes priority.");
        else if(!draft.valid())warning=tr("Проверьте диапазон и источник.","Check range and input.");
    }
    auto warn=card.foot(61).top(23);
    text(warn,warning,11.9f,pal.gold,Strong);
    if(multiple){
        if(button(bottom.left(115),ic::Columns4,tr("Сразу 8","Map 8"),valid?Fill:Disabled,
            tr("Восемь соседних входов и дорожек или сцен","Eight consecutive inputs and tracks or scenes"),12.6f)){
            if(!p.fill(draft,8))d.hint=tr("Нужны восемь свободных входов и позиций.","Eight free inputs and positions required.");
            else{p.enabled=true;d.trackers={};deskEdit(total);d.scroll=total;}
            return;
        }
    }else if(button(bottom.left(115),ic::RotateCcw,tr("Сброс","Reset"),Fill)){
        deskEdit(d.editing);return;
    }
    if(button(bottom.end(bottom.w-124),ic::Check,d.editing<0?tr("Назначить","Assign"):tr("Сохранить","Save"),valid?Primary:Disabled)){
        if(p.set(draft,d.editing)){
            if(total==0)p.enabled=true;
            d.trackers={};d.editing=p.find(srcInput);
            d.scroll=clamp(d.scroll,std::max(0,d.editing-visible+1),d.editing);
            d.learn=false;d.hint.clear();
        }
    }
    text(foot.left(foot.w-143),p.enabled?
        tr("Настройки действуют на этом компьютере. Закройте окно, чтобы играть.",
           "Mappings apply on this computer. Close the window to perform."):
        tr("Управление выключено. Привязки хранятся на этом компьютере.",
           "Control is off. Saved mappings stay on this computer."),12.8f,pal.muted);
    if(button(foot.end(124),ic::Check,tr("Готово","Done"),Fill))close();
}
}
