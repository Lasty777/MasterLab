#include "studio.hpp"

namespace ml::ui {
void Studio::macroIndex(int index){
    macro.bus=bus().id;macro.offset=0;macro.index=clamp(index,0,macroCount-1);
}
void Studio::openMacros(int index){
    if(bus().id!=macro.bus){macro={};macro.bus=bus().id;}
    if(index>=0)macroIndex(index);
    show(Window::Macros);
}
void Studio::driveMacros(int index){
    auto& b=bus();
    for(int i=0;i<macroCount;++i)if(index==i||(index<0&&!b.macros.dials[i].protect&&b.macros.count(i))){
        if((writer.checking&&writer.settings.devices)||(writer.settings.mode!=WriteMode::Read&&transport.playing()))continue;
        auto* lane=b.lane(Target::Macro,0,i);
        if(recording()&&prefs.midiWrite&&(recordingSession||transport.timeline()>=recordStart)){
            if(!lane)lane=b.lane(Target::Macro,0,i,true);
            lane->enabled=true;lane->set(transport.position(),b.macros.dials[i].value,.012);
        }else if(lane&&!lane->points.empty())lane->enabled=false;
    }
    b.applyMacros();
    updateProject();
}
void Studio::reflectMappedEdits(Id id,const std::array<float,maxParams>& before,float wet){
    auto* slot=effect();
    if(!slot||slot->id!=id||(slot->p==before&&wet==slot->mix))return;
    slot->assisted=false;
    auto& b=bus();
    std::array<bool,macroCount> moved{};
    for(auto& link:b.macros.mappings){
        if(!link.on||link.slot!=id||!link.valid(*slot)||moved[link.macro])continue;
        int i=link.arg;
        if(i>=0&&slot->type==Fx::Plugin)continue;
        if(i<0?slot->mix==wet:slot->p[i]==before[i])continue;
        if(b.directLane(id,i)){
            message(tr("Параметр управляется автоматизацией","This parameter has its own automation lane"));
            continue;
        }
        moved[link.macro]=true;
        float value=i<0?slot->mix*100:slot->p[i];
        if(auto pos=link.position(*slot,value)){
            b.macros.dials[link.macro].value=*pos;
            if(value<std::min(link.low,link.high)||value>std::max(link.low,link.high))
                message(tr("Предел макроса · Ctrl + M для изменения диапазона","Macro limit · Ctrl + M to edit the range"));
        }else message(tr("Границы макроса совпадают · Ctrl + M","Macro endpoints match · Ctrl + M"));
    }
    for(int k=0;k<macroCount;++k)if(moved[k]){driveMacros(k);macro.current=-1;}
}
void Studio::mappedIndicator(R r,Slot& m,int i){
    auto* map=bus().macros.find(m.id,i);
    if(!map||!map->on)return;
    auto& b=bus();
    bool direct=b.directLane(m.id,i);
    circ(r.x+5,r.cy(),3.f,direct?pal.gold:colors[map->macro%8]);
    hint(r,direct?tr("Параметр управляется автоматизацией","Direct automation is active"):
        tr("Двигает макрос · ","Controls macro · ")+b.macros.name(map->macro)+"   ·   Ctrl + M");
}
void Studio::macroDomain(Id slot,int arg,R r){
    auto* link=bus().macros.find(slot,arg);if(!link)return;
    Choices choices;
    auto apply=[this,slot,arg](float start,float end){
        auto* m=bus().macros.find(slot,arg);if(!m)return;
        rememberChange(tr("Интервал макроса","Macro range"));
        m->start=start;m->end=end;bus().applyMacros();
    };
    for(int step=0;step<2;++step){
        auto label=step?tr("Конец","End"):tr("Начало","Start");
        float a=link->start,z=link->end;
        choices.emplace_back(label,[this,apply,label,a,z,step]{
            returnTo=Window::Macros;
            prompt(label,fmt("%.2f",step?z:a),[apply,a,z,step](string value){
                std::replace(value.begin(),value.end(),',','.');
                float v=std::stof(value);
                if(!std::isfinite(v))return;
                if(step)apply(a,clamp(v,a+1.f,100.f));
                else apply(clamp(v,0.f,z-1.f),z);
            },tr("Положение ручки макроса в процентах. За пределами интервала значение остаётся постоянным.",
                 "Macro position in percent. The parameter stays at its endpoint outside the interval."));
        },ic::CircleGauge,fmt("%.1f%%",step?z:a));
    }
    choices.emplace_back();
    auto add=[&](float a,float z){
        choices.emplace_back(fmt("%.0f – %.0f%%",a,z),[apply,a,z]{apply(a,z);},ic::MoveHorizontal,"",a==link->start&&z==link->end);
    };
    add(0,100);add(0,50);add(50,100);add(25,75);
    pop(std::move(choices),r,222);
}
void Studio::linkMacro(int index,Id slot,int arg,const plug::Parameter* p){
    auto& b=bus();
    if(!findSlot(b.fx,slot))return;
    rememberChange(tr("Назначение макроса","Map a macro"));
    b.mapMacro(index,slot,arg,p);
    openMacros(index);b.applyMacros();
    macro.offset=std::max(0,b.macros.count(index)-4);
}
void Studio::quickMacro(Id slot,int arg,const plug::Parameter* plugin){
    auto& b=bus();
    auto* mapped=b.macros.find(slot,arg);
    auto info=plugin?std::optional<plug::Parameter>(*plugin):std::nullopt;
    Choices list;
    for(int i=0;i<macroCount;++i){
        auto name=b.macros.name(i);
        list.emplace_back(name,[this,i,slot,arg,info]{linkMacro(i,slot,arg,info?&*info:nullptr);},ic::CircleGauge,
            std::to_string(b.macros.count(i)),mapped&&mapped->macro==i);
    }
    popup(std::move(list),mouse,230);
}
void Studio::macroParameters(Id id,R pos,int first){
    auto* m=findSlot(bus().fx,id);if(!m)return;
    Choices list;
    auto option=[&](int arg,string name,const plug::Parameter* plugin=nullptr){
        auto* match=bus().macros.find(id,arg);
        auto info=plugin?std::optional<plug::Parameter>(*plugin):std::nullopt;
        list.emplace_back(std::move(name),[this,arg,id,info]{
            if(modal==Window::Motion)motionDevice(id,arg,info?&*info:nullptr);
            else linkMacro(macro.index,id,arg,info?&*info:nullptr);
        },
                          nullptr,match?fmt("M%d",match->macro+1):"",match&&match->macro==macro.index);
    };
    if(m->type!=Fx::Limiter&&m->type!=Fx::Arp){
        option(-1,tr("Баланс эффекта","Dry / wet"));
        list.emplace_back();
    }
    if(m->type==Fx::Plugin){
        if(!m->missing()){
            if(first>0)list.emplace_back(tr("Предыдущие параметры","Previous parameters"),[this,id,pos,first]{macroParameters(id,pos,std::max(0,first-64));},ic::ChevronLeft);
            auto params=m->plugin->parameters(first);
            for(auto& p:params)if(!(p.flags&1)){
                auto name=plug::str(p.name);
                option(p.index,name.empty()?"VST "+std::to_string(p.index+1):name,&p);
            }
            if(first+int(params.size())<m->plugin->parameterCount()&&!params.empty())
                list.emplace_back(tr("Следующие параметры","More parameters"),[this,id,pos,first]{macroParameters(id,pos,first+64);},ic::ChevronRight);
        }
    }else{
        auto& def=device(m->type);
        for(int i=0;i<int(def.args.size());++i){
            MacroMap map{id,macro.index,i};
            if(map.valid(*m))option(i,map.name(*m));
        }
    }
    pop(std::move(list),pos,260);
}
void Studio::macroMappings(R r){
    auto& b=bus();auto& data=b.macros;
    int index=macro.index;
    auto tag=colors[index%8];
    auto header=r.top(32);
    text(header.left(142),data.name(index),15,tag,Strong);
    if(icon(header.sub(145,0,32,32),ic::Pencil,tr("Переименовать","Rename"),false,pal.muted,15)){
        returnTo=Window::Macros;
        prompt(tr("Название макроса","Macro name"),data.name(index),[this,index](string name){
            rememberChange(tr("Название макроса","Macro name"));bus().macros.dials[index].name=std::move(name);
        });
        return;
    }
    auto& dial=data.dials[index];
    if(icon(header.sub(180,0,32,32),dial.protect?ic::Lock:ic::LockOpen,
        tr("Защита от случайных изменений и смены варианта","Protect from randomization and variation changes"),false,dial.protect?pal.gold:pal.muted,16)){
        rememberChange(tr("Защита макроса","Protect macro"));dial.protect=!dial.protect;
    }
    auto* lane=b.lane(Target::Macro,0,index);
    auto learnButton=header.sub(224,0,148,32);
    bool listen=learnBus==b.id&&learn.target==Target::Macro&&learn.arg==index;
    auto cc=listen?string(tr("Жду CC…","Waiting for CC…")):lane&&lane->midiCC>=0?fmt("CC %d · CH %d",lane->midiCC,lane->midiChannel):"MIDI Learn";
    if(button(learnButton,ic::Cable,cc,listen||(lane&&lane->midiCC>=0)?Active:Fill,
        tr("Назначить контроллер. Правая кнопка — снять привязку.","Learn a MIDI control. Right-click to unlink."),13)||context(learnButton))
        learnCC(b,{Target::Macro,0,index},rightClick);
    auto envelope=header.sub(380,0,149,32);
    if(button(envelope,ic::Spline,tr("Автоматизация","Automation"),lane&&lane->enabled&&!lane->points.empty()?Active:Fill,
        tr("Открыть огибающую. Правая кнопка включает и выключает её.","Open envelope. Right-click to enable or disable it."),13)){
        close();setAutomation(b.id,{Target::Macro,0,index});return;
    }
    if(context(envelope)&&lane){rememberChange(tr("Огибающая","Envelope"));lane->enabled=!lane->enabled;}
    int n=data.count(index);
    auto modButton=header.sub(538,0,145,32);
    if(button(modButton,ic::Waves,tr("Модуляция","Modulation"),data.drives(firstMacroTarget+index)?Active:Fill,
              tr("Связать макрос с модулятором","Connect this macro to a modulator"))){
        close();openMotion(firstMacroTarget+index);return;
    }
    text(header.end(251).left(54),std::to_string(n),13,pal.muted,Mono,Right);
    auto add=header.end(181);
    if(button(add,ic::Plus,tr("Назначить","Map parameter"),b.fx.empty()?Disabled:Active,{},13)){
        Choices rows;
        for(int i=0;i<int(b.fx.size());++i){
            auto& m=b.fx[i];
            rows.emplace_back(fmt("%02d   ",i+1)+m.name(),[this,id=m.id,add]{macroParameters(id,add);},ic::SlidersHorizontal,
                m.enabled?"›":tr("Выкл","Off"),m.id==selectedSlot);
        }
        pop(std::move(rows),add,240);
    }
    auto list=r.sub(0,43,r.w,r.h-43);
    box(list,pal.graph,7);
    if(!n){
        text(list.sub(0,33,list.w,31),b.fx.empty()?tr("В цепочке пока нет устройств","This rack has no devices yet"):
            tr("Выберите устройство и параметр","Choose a device and parameter"),16,pal.ink,Strong,Center);
        text(list.sub(0,72,list.w,24),tr("Можно привязать несколько параметров на разных устройствах к одной ручке.",
            "One dial can control multiple parameters across devices."),14,pal.text,Regular,Center);
        text(list.sub(0,101,list.w,24),tr("Быстрое назначение в устройстве — Shift + правая кнопка.","In a device, Shift + right-click a control to map it."),13,pal.muted,Regular,Center);
        return;
    }
    auto head=list.sub(0,3,list.w,23);
    auto title=[&](int x,int w,const char* label){text(head.sub(x,0,w,23),label,12,pal.muted,Strong,Center);};
    text(head.sub(47,0,289,23),tr("Устройство и параметр","Device and parameter"),12,pal.muted,Strong);
    title(345,117,tr("Нач. значение","Start value"));
    title(505,117,tr("Кон. значение","End value"));
    title(644,96,tr("Кривая","Curve"));
    title(760,116,tr("Значение","Value"));
    scroll(list,macro.offset,n,4);
    int line=-macro.offset;
    for(int k=0;k<int(data.mappings.size());++k){
        auto& link=data.mappings[k];
        if(link.macro!=index)continue;
        int j=line++;
        if(j<0||j>=4)continue;
        auto* m=findSlot(b.fx,link.slot);if(!m)continue;
        auto area=list.sub(0,29+j*36,list.w-8,31);
        auto def=link.range(*m);
        bool autoOn=b.directLane(link.slot,link.arg);
        auto label=m->name()+" · "+link.name(*m);
        if(icon(area.sub(7,0,33,31),ic::Power,tr("Включить связь","Enable mapping"),false,link.on?pal.mint:pal.faint,14)){
            rememberChange(tr("Связь макроса","Macro mapping"));link.on=!link.on;
        }
        text(area.sub(47,0,196,31),label,13,link.on&&m->enabled?pal.text:pal.faint,Strong);
        hint(area.sub(47,0,196,31),label);
        auto domain=area.sub(246,1,93,29);
        if(button(domain,nullptr,fmt("%.0f–%.0f%%",link.start,link.end),link.start>0||link.end<100?Active:Fill,
                  tr("Активная часть хода ручки","Active macro travel"),12))macroDomain(link.slot,link.arg,domain);
        auto fieldAt=[&](int x,int w,float& v,const Param& p,C color){
            auto r=area.sub(x,0,w,31);
            bool edited=field(r,v,p,true,{},color);
            outline(r,pal.line,4);
            return edited;
        };
        bool change=fieldAt(345,117,link.low,def,pal.text);
        if(icon(area.sub(466,0,34,31),ic::ArrowRightLeft,tr("Поменять направление","Reverse mapping"),false,pal.muted,15)){
            rememberChange(label);std::swap(link.low,link.high);change=true;
        }
        change|=fieldAt(505,117,link.high,def,pal.text);
        change|=fieldAt(644,96,link.curve,valueParam(tr("Кривая","Curve"),-100,100,0,1,Unit::Percent),pal.muted);
        if(change)b.applyMacros();
        auto value=area.sub(760,0,116,31);
        float mapped=link.at(*m,b.macroAt(index,cursor));
        text(value,autoOn?tr("Огибающая","Envelope"):link.on?def.value(mapped):"—",13,autoOn?pal.gold:tag,Mono,Center);
        if(autoOn){
            hint(value,tr("Прямая автоматизация главнее. Нажмите для отключения.","Direct automation takes priority. Click to disable it."));
            if(hit(value)){rememberChange(label);b.lane(Target::Parameter,link.slot,link.arg)->enabled=false;}
        }
        if(icon(area.end(41),ic::X,tr("Удалить связь","Remove mapping"),false,pal.faint,15)){
            rememberChange(label);data.mappings.erase(data.mappings.begin()+k);return;
        }
    }
    scrollbar(list.end(5),macro.offset,n,4);
}
void Studio::macroStates(R r){
    auto& data=bus().macros;
    auto header=r.top(29);
    text(header.left(198),tr("Варианты","Variations"),15,pal.ink,Strong);
    auto pick=[&](R b,int& i,const char* label){
        text(b.left(19),label,13,pal.muted,Mono,Center);
        auto& current=data.states[i];
        if(select(b.end(b.w-23),current.name.empty()?"—":current.name)){
            Choices rows;
            for(int j=0;j<macroVariants;++j){
                auto& slot=data.states[j];
                if(!slot.name.empty())rows.emplace_back(slot.name,[&i,j]{i=j;},nullptr,"",i==j);
            }
            if(!rows.empty())pop(std::move(rows),b);
        }
    };
    pick(header.sub(212,0,165,29),macro.a,"A");
    pick(header.sub(614,0,165,29),macro.b,"B");
    auto blend=header.sub(394,0,197,29);
    if(data.states[macro.a].name.empty()||data.states[macro.b].name.empty()){
        text(blend,tr("Сохраните A и B","Store A and B"),13,pal.faint,Regular,Center);
    }else{
        if(fader(blend,macro.morph,valueParam(tr("Переход","Morph"),0,100,0,.1f,Unit::Percent),pal.accent,false,true,false)){
            data.morph(macro.a,macro.b,macro.morph*.01f);driveMacros();macro.current=-1;
        }
        hint(blend,fmt("%.1f%%",macro.morph));
    }
    text(header.end(144),tr("Shift · записать","Shift · store"),13,pal.muted,Regular,Right);
    float w=(r.w+6)/macroVariants;
    for(int k=0;k<macroVariants;++k){
        auto& slot=data.states[k];
        bool empty=slot.name.empty();
        auto store=[this,k]{
            auto& data=bus().macros;
            rememberChange(tr("Запись варианта","Store variation"));
            bool empty=data.states[k].name.empty();
            data.store(k);macro.current=k;
            if(empty){
                if(data.states[macro.a].name.empty())macro.a=k;
                else if(k!=macro.a&&(data.states[macro.b].name.empty()||macro.a==macro.b))macro.b=k;
            }
        };
        auto area=r.foot(34).sub(k*w,0,w-6,34);
        if(button(area,empty?ic::Plus:nullptr,empty?std::to_string(k+1):slot.name,empty?Subtle:macro.current==k?Active:Fill,
            tr("Щелчок — вызвать или сохранить. Shift — заменить. Правая кнопка — меню.","Click to recall or store. Shift to update. Right-click for options."),13)){
            if(empty||shift)store();
            else{
                rememberChange(slot.name);data.recall(k);macro.current=k;
                if(k==macro.a)macro.morph=0;
                if(k==macro.b)macro.morph=100;
                driveMacros();
            }
        }
        if(context(area)){
            Choices rows;
            rows.emplace_back(tr("Сохранить текущие значения","Store current values"),store,ic::Save);
            if(!empty){
                rows.emplace_back(tr("Переименовать","Rename"),[this,k]{
                    returnTo=Window::Macros;
                    prompt(tr("Название варианта","Variation name"),bus().macros.states[k].name,[this,k](string label){
                        if(label.empty())return;
                        rememberChange(label);bus().macros.states[k].name=std::move(label);
                    });
                },ic::Pencil);
                rows.emplace_back(tr("Выбрать для A","Use as A"),[this,k]{macro.a=k;},nullptr,"A",macro.a==k);
                rows.emplace_back(tr("Выбрать для B","Use as B"),[this,k]{macro.b=k;},nullptr,"B",macro.b==k);
                rows.emplace_back(tr("Удалить","Remove"),[this,k]{
                    rememberChange(tr("Удаление варианта","Remove variation"));bus().macros.states[k]={};
                    if(macro.current==k)macro.current=-1;
                },ic::Trash2);
            }
            popup(std::move(rows),mouse);
        }
    }
}
void Studio::macroPanel(R b){
    auto& chan=bus();
    auto& data=chan.macros;
    if(macro.bus!=chan.id){macro={};macro.bus=chan.id;}
    auto header=b.top(32);
    if(select(header.left(210),chan.name,tr("Цепочка канала","Channel rack"),isMaster()?pal.mint:pal.text))rackMenu(header.left(210));
    for(int j=0;j<2;++j)if(button(header.sub(226+78*j,0,73,32),nullptr,j?"9 — 16":"1 — 8",macro.index/8==j?Active:Fill,{},13))macroIndex(j*8);
    auto random=header.sub(481,0,127,32);
    field(random,macro.random,valueParam(tr("Разброс","Random range"),1,100,12,1,Unit::Percent),false,
        tr("Диапазон случайных изменений в обе стороны","Maximum random change up or down"),pal.gold,false);
    if(button(header.sub(616,0,174,32),ic::Dices,tr("Разброс","Randomize"),Fill,tr("Изменить назначенные ручки в пределах заданного диапазона",
                "Randomize mapped dials within the selected range"),13)){
        rememberChange(tr("Разброс макросов","Randomize macros"));
        data.randomize(uint32_t(newId()),macro.random);driveMacros();macro.current=-1;
    }
    if(button(header.end(139),transport.playing()?ic::Pause:ic::Play,transport.playing()?tr("Пауза","Pause"):tr("Старт","Play"),
              transport.playing()?Active:Fill,{},13)||
       (live&&!nextFocus&&ImGui::IsKeyPressed(ImGuiKey_Space,false))){
        if(transport.playing())pause();else play();
    }
    float step=(b.w+6)/8;
    int page=(macro.index/8)*8;
    for(int i=0;i<8;++i){
        int k=page+i;
        auto& dial=data.dials[k];
        auto tint=colors[i];
        auto card=b.sub(step*i,44,step-6,128);
        int n=data.count(k);
        bool selected=k==macro.index;
        box(card,selected?blend(pal.graph,tint,.1f):pal.graph,7);
        if(selected)outline(card,alpha(tint,196),7);
        if(hit(card))macroIndex(k);
        auto name=data.name(k);
        auto label=card.top(25).pad(5,0);
        text(label,name,13,n?tint:selected?pal.ink:pal.muted,Strong,Center);
        hint(card,name+fmt(tr(" · связей %d"," · %d mappings"),n));
        auto* lane=chan.lane(Target::Macro,0,k);
        bool autoOn=lane&&lane->enabled&&!lane->points.empty();
        if(autoOn)circ(card.x+10,card.y+34,3,pal.gold);
        if(dial.protect)glyph(card.sub(card.w-26,26,22,18),ic::Lock,pal.gold,12);
        auto control=card.sub(3,10,card.w-6,102);
        if(ctrl&&hit(control)){
            returnTo=Window::Macros;
            prompt(name,fmt("%.2f",dial.value),[this,k](string value){
                std::replace(value.begin(),value.end(),',','.');
                float v=std::stof(value);if(!std::isfinite(v))return;
                rememberChange(bus().macros.name(k));
                bus().macros.dials[k].value=clamp(v,0.f,100.f);driveMacros(k);macro.current=-1;
            });
            return;
        }
        clip(control.sub(0,18,control.w,control.h-18));
        if(knob(control,dial.value,valueParam(tr("Макрос","Macro"),0,100,50,.1f,Unit::Percent),
                n?tint:pal.muted,true,fmt("%.1f%%",chan.macroAt(k,cursor)),false)){
            macroIndex(k);macro.current=-1;driveMacros(k);
        }
        unclip();
        auto info=lane&&lane->midiCC>=0?fmt("CC %d",lane->midiCC):n?fmt(tr("связей · %d","mapped · %d"),n):"—";
        text(card.foot(18),info,11.5f,pal.muted,Mono,Center);
        if(context(card)){
            macroIndex(k);
            Choices commands;
            commands.emplace_back(tr("Переименовать","Rename"),[this,k]{
                returnTo=Window::Macros;
                prompt(tr("Название макроса","Macro name"),bus().macros.name(k),[this,k](string value){
                    rememberChange(tr("Название макроса","Macro name"));bus().macros.dials[k].name=std::move(value);
                });
            },ic::Pencil);
            commands.emplace_back(tr("Защитить","Protect"),[this,k]{
                auto& d=bus().macros.dials[k];rememberChange(tr("Защита макроса","Protect macro"));d.protect=!d.protect;
            },ic::Lock,"",dial.protect);
            commands.emplace_back(tr("Автоматизация","Automation"),[this,k]{close();setAutomation(bus().id,{Target::Macro,0,k});},ic::Spline);
            commands.emplace_back(tr("Модуляция","Modulation"),[this,k]{close();openMotion(firstMacroTarget+k);},ic::Waves);
            commands.emplace_back("MIDI Learn",[this,k]{learnCC(bus(),{Target::Macro,0,k},false);},ic::Cable);
            commands.emplace_back(tr("Очистить назначения","Clear mappings"),[this,k]{
                rememberChange(tr("Удаление связей","Remove mappings"));
                std::erase_if(bus().macros.mappings,[k](auto& map){return map.macro==k;});
            },ic::Trash2);
            popup(std::move(commands),mouse);
        }
    }
    macroMappings(b.sub(0,187,b.w,221));
    box(b.sub(0,425,b.w,1),pal.line);
    macroStates(b.foot(80));
    if(modal==Window::Macros)chan.applyMacros();
}
}