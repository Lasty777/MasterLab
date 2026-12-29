#include "studio.hpp"

namespace ml::ui {
namespace {
struct Pattern {
    Text title,summary;
    ModWave wave;
    int target;
};
constexpr Pattern patterns[]={
    {{"Автопанорама","Auto pan"},{"Мягкое движение в стерео","A smooth stereo sweep"},ModWave::Sine,1},
    {{"Пульсация","Pump"},{"Прорисовать ритм громкости","Draw a rhythmic volume dip"},ModWave::Shape,0},
    {{"Под голос","Voice ducking"},{"Приглушать по другой дорожке","Duck from a second track"},ModWave::Follower,0},
    {{"Живая ширина","Width drift"},{"Медленное движение ширины","Slowly evolving stereo width"},ModWave::Drift,2},
    {{"Ритмический гейт","Beat gate"},{"Укоротить звук по сетке","Chop the signal on the grid"},ModWave::Pulse,0},
    {{"Случайные шаги","Random steps"},{"Новая позиция на каждой доле","A new position on every beat"},ModWave::Hold,1}
};
Modulator factory(int i){
    auto& p=patterns[i];Modulator d;
    d.wave=p.wave;
    d.connect(p.target);
    auto& dest=d.links.front();
    switch(i){
    case 0:d.beats=4;d.phase=90;break;
    case 1:
        d.beats=1;d.smooth=6;
        d.curve.points={{0,1},{.055,0,-.55f},{.16,.07f,-.5f},{.48,.78f,-.5f},{.86,1},{1,1}};
        dest.low=-9;dest.high=0;
        break;
    case 2:d.highpass=95;d.lowpass=9000;d.floor=-47;d.ceiling=-15;d.attack=5;d.release=275;break;
    case 3:d.beats=2;d.restart=16;dest.low=-.18f;dest.high=.18f;break;
    case 4:d.beats=.5f;d.skew=32;d.smooth=8;dest.low=-32;dest.high=0;break;
    case 5:d.beats=1;d.smooth=15;d.restart=8;break;
    }
    return d;
}
string nameFor(const Bus& b,int t){
    return t>=firstMacroTarget?b.macros.name(t-firstMacroTarget):string(modRange(t).title.get());
}
}
Modulator* Studio::motionSource(){
    for(auto& d:bus().macros.modulators)if(d.id==modEdit.selected)return &d;
    return nullptr;
}
void Studio::openMotion(int target){
    auto& b=bus();
    if(modEdit.channel!=b.id){modEdit={};modEdit.channel=b.id;}
    auto& mods=b.macros.modulators;
    if(!motionSource()&&!mods.empty())modEdit.selected=mods.front().id;
    modEdit.connect=target;modEdit.offset=0;
    for(auto& d:mods)if(d.link(target)){
        modEdit.selected=d.id;modEdit.connect=-1;
        break;
    }
    meters.motion.clear();graphDirty=true;
    show(Window::Motion);
}
void Studio::motionPreset(int index){
    auto& b=bus();auto& mods=b.macros.modulators;
    if(int(mods.size())>=maxModulators){message(tr("На канале уже 8 модуляторов","This bus already has 8 modulators"));return;}
    auto d=index<0?Modulator{}:factory(index);
    if(modEdit.connect>=0){
        d.links.clear();d.connect(modEdit.connect);modEdit.connect=-1;
    }
    if(d.wave==ModWave::Follower){
        for(auto& track:doc.tracks)if(track.id!=b.id){d.source=track.id;break;}
        if(!d.source)message(tr("Управление от входа канала. Выберите другую дорожку в списке источников.",
                               "Following the channel input. Choose another track in the source list."));
    }
    d.seed=uint32_t(newId());d.constrain();
    rememberChange(tr("Добавление модулятора","Add modulator"));
    modEdit.selected=d.id;modEdit.offset=0;
    mods.emplace_back(std::move(d));
}
void Studio::motionChoices(R r){
    Choices list;
    list.emplace_back(tr("Новый LFO без назначений","New unmapped LFO"),[this]{motionPreset(-1);},ic::Plus);
    list.emplace_back();
    for(int i=0;i<int(std::size(patterns));++i)
        list.emplace_back(patterns[i].title,[this,i]{motionPreset(i);},i==2?ic::AudioLines:ic::Waves,"",false,false,colors[i]);
    pop(std::move(list),r,243);
}
void Studio::motionAssign(Id id,int target,int from){
    auto* d=motionSource();if(!d||d->id!=id)return;
    if(target==from)return;
    if(auto* existing=d->link(target)){
        modEdit.offset=std::max(0,int(existing-d->links.data())-2);
        message(tr("Связь уже существует","Destination already assigned"));return;
    }
    rememberChange(tr("Назначение модуляции","Assign modulation"));
    if(from>=0){
        auto old=std::find_if(d->links.begin(),d->links.end(),[from](auto& l){return l.target==from;});
        if(old!=d->links.end())d->links.erase(old);
    }
    d->connect(target);modEdit.connect=-1;modEdit.offset=std::max(0,int(d->links.size())-3);
}
void Studio::motionDestination(R pos,Id id,int from){
    auto* d=motionSource();if(!d||d->id!=id)return;
    auto& b=bus();
    Choices list;
    bool sends=doc.track(b.id)||doc.group(b.id);
    for(int i=0;i<motionTargets;++i){
        if(isSend(Target(i))&&(!sends||sendIndex(Target(i))>=int(doc.returns.size())))continue;
        if(i==firstMacroTarget)list.emplace_back();
        string note=i>=firstMacroTarget?fmt("%d",b.macros.count(i-firstMacroTarget)):"";
        list.emplace_back(nameFor(b,i),[this,id,i,from]{motionAssign(id,i,from);},
            i>=firstMacroTarget?ic::CircleGauge:ic::SlidersHorizontal,note,bool(d->link(i)),false,
            i>=firstMacroTarget?colors[(i-firstMacroTarget)%8]:0);
    }
    pop(std::move(list),pos,222);
}
void Studio::motionDevice(Id slot,int arg,const plug::Parameter* plugin){
    auto* d=motionSource();if(!d)return;
    auto& b=bus();
    if(auto* map=b.macros.find(slot,arg)){
        motionAssign(d->id,firstMacroTarget+map->macro);
        message(b.macros.name(map->macro)+tr(" · используется существующая связь"," · using existing assignment"));
        return;
    }
    int k=0;
    for(;k<macroCount;++k)
        if(!b.macros.count(k)&&!b.lane(Target::Macro,0,k)&&!b.macros.drives(firstMacroTarget+k)&&
           b.macros.dials[k].name.empty()&&!b.macros.dials[k].protect)break;
    if(k==macroCount){message(tr("Выберите или освободите макрос в Ctrl + M","Select or free a dial in Ctrl + M"));return;}
    auto* m=findSlot(b.fx,slot);if(!m)return;
    rememberChange(tr("Модуляция параметра","Modulate a parameter"));
    auto& map=b.mapMacro(k,slot,arg,plugin);
    b.macros.dials[k].name=map.name(*m);
    auto& dest=d->connect(firstMacroTarget+k);
    // Keep an unfamiliar device close to its current setting until the user
    // explicitly widens the range in the destination or macro panel.
    dest.relative=true;dest.low=-8;dest.high=8;
    b.applyMacros();modEdit.offset=std::max(0,int(d->links.size())-3);
    if(b.directLane(slot,arg))message(tr("У параметра есть своя автоматизация. Она приоритетнее макроса.",
                                        "This parameter's own automation takes priority over its macro."));
}
void Studio::motionToLane(int target){
    if(recording()){message(tr("Сначала завершите запись","End recording first"));return;}
    if(doc.duration()<=0){message(tr("Пустая аранжировка","Empty arrangement"));return;}
    if(transport.playing())pause();
    job(tr("Записываю модуляцию в автоматизацию","Printing modulation to automation"),
        [this,id=bus().id,target,version=revision,p=doc](const Progress& cb)mutable{
            auto lane=printModulation(std::move(p),id,target,paths,cb);
            return [this,id,version,lane=std::move(lane)]()mutable{
                auto* b=doc.bus(id);
                if(!b||revision!=version){message(tr("Проект изменился. Повторите запись.","Project changed. Print again."),true);return;}
                auto count=lane.points.size();
                Automation view{lane.target,0,lane.param};
                rememberChange(tr("Запись модуляции","Print modulation"));
                applyModulation(*b,std::move(lane));
                setAutomation(id,view);
                message(fmt(tr("Точек · %d. Записанные связи отключены. Ctrl + Z для отмены.",
                               "%d points. Printed links are bypassed. Ctrl + Z to undo."),int(count)));
            };
        });
}
void Studio::motionRoutes(R r,Modulator& d,C tint){
    auto& b=bus();
    auto header=r.top(31);
    text(header.left(163),fmt(tr("Назначения  ·  %d","Destinations  ·  %d"),int(d.links.size())),15,pal.ink,Strong);
    auto add=header.end(138);
    auto deviceAdd=header.end(292).left(147);
    if(button(add,ic::Plus,tr("Назначить","Map"),Active))motionDestination(add,d.id);
    if(button(deviceAdd,ic::Plug,tr("Параметр FX","Device control"),b.fx.empty()?Disabled:Fill,
              tr("Связать эффект или VST через свободный макрос","Link an effect or VST parameter using a free macro"))){
        Choices list;int i=0;
        for(auto& m:b.fx)list.emplace_back(fmt("%02d   ",++i)+m.name(),[this,id=m.id,pos=deviceAdd]{
            macroParameters(id,pos);
        },m.type==Fx::Plugin?ic::Plug:ic::SlidersHorizontal,"›");
        pop(std::move(list),deviceAdd,240);
    }
    if(modEdit.connect>=0){
        auto a=header.sub(168,0,292,31);
        if(button(a,ic::Link2,nameFor(b,modEdit.connect),Active,tr("Связать выбранный макрос","Connect selected macro"))){
            motionAssign(d.id,modEdit.connect);return;
        }
    }
    auto list=r.foot(r.h-39);box(list,pal.graph,7);
    if(d.links.empty()){
        glyph(list.sub(0,17,list.w,31),ic::Cable,tint,23);
        text(list.sub(0,54,list.w,23),tr("Выберите параметр, которым будет управлять сигнал","Choose a destination for the signal"),15,pal.text,Strong,Center);
        text(list.sub(0,80,list.w,25),tr("Уровень, панорама, ширина, посылы, макросы и параметры эффектов","Volume, pan, width, sends, macros and device parameters"),13,pal.muted,Regular,Center);
        return;
    }
    auto title=[&](int x,int w,const char* s){text(list.sub(x,1,w,24),s,12,pal.muted,Strong,Center);};
    text(list.sub(44,1,160,24),tr("Назначение","Destination"),12,pal.muted,Strong);
    title(233,105,tr("Режим","Mode"));title(350,98,tr("От","From"));title(489,98,tr("До","To"));title(599,86,tr("Сигнал","Signal"));
    int count=int(d.links.size());scroll(list,modEdit.offset,count,3);modEdit.offset=clamp(modEdit.offset,0,std::max(0,count-3));
    float h=(list.h-29)/3;
    auto iter=meters.motion.find(d.id);
    float v=iter!=meters.motion.end()&&d.enabled?iter->second.value:d.wave==ModWave::Follower?0:d.sample(d.clock(edit.cursor,doc));
    for(int row=0;row<3&&row+modEdit.offset<count;++row){
        auto& link=d.links[modEdit.offset+row];
        int t=link.target;
        auto area=list.sub(6,25+row*h,list.w-12,h);
        auto cell=[&](float x,float w){return area.sub(x-6,round((h-27)/2),w,27);};
        if(row)box(area.top(1),pal.line);
        if(icon(cell(6,31),ic::Power,tr("Включить связь","Enable link"),false,link.enabled?tint:pal.faint,15)){
            rememberChange(tr("Связь модуляции","Modulation link"));link.enabled=!link.enabled;
        }
        auto dest=cell(42,t<5?179:146);
        if(select(dest,nameFor(b,t),{},link.enabled?pal.text:pal.muted))motionDestination(dest,d.id,t);
        if(t>=5&&icon(cell(190,29),ic::CircleGauge,tr("Открыть макрос","Open macro"),false,colors[(t-5)%8],15)){
            close();openMacros(t-5);return;
        }
        if(button(cell(233,105),nullptr,link.relative?tr("Смещение","Relative"):tr("Значение","Absolute"),Fill,
            tr("Смещение прибавляется к автоматизации. Значение заменяет её.","Relative adds to automation. Absolute replaces it."),12)){
            rememberChange(tr("Режим модуляции","Modulation mode"));link.relative=!link.relative;link.constrain();
        }
        auto def=modRange(t,link.relative);
        for(int j=0;j<2;++j){
            R rr=cell(j?489:350,98);
            box(rr,pal.control,4);
            field(rr.inset(1),j?link.high:link.low,def,true,{},link.enabled?tint:pal.muted);
        }
        if(icon(cell(454,29),ic::ArrowLeftRight,tr("Поменять границы","Swap endpoints"),false,pal.muted,14)){
            rememberChange(tr("Развернуть границы","Swap endpoints"));std::swap(link.low,link.high);
        }
        auto meter=cell(603,80);
        box(meter.foot(3),pal.line,1);
        auto value=link.apply(0,v);
        text(meter.top(20),def.value(value),12,link.enabled?pal.text:pal.faint,Mono,Center);
        float lo=def.normalized(link.low),hi=def.normalized(link.high);
        float left=std::min(lo,hi),right=std::max(lo,hi);
        box(meter.sub(meter.w*left,meter.h-3,meter.w*(right-left),3),alpha(tint,100),2);
        if(link.enabled&&d.enabled)circ(meter.x+meter.w*def.normalized(value),meter.bottom()-1.5f,3.3f,tint);
        if(icon(cell(list.w-74,29),ic::Spline,
                tr("Записать все активные связи параметра в линию на всю аранжировку и отключить эти связи.",
                   "Print the destination and all active links to one arrangement automation lane, then bypass the printed links."),
                false,b.macros.drives(t)?pal.text:pal.faint,16)){
            if(b.macros.drives(t))motionToLane(t);
            else message(tr("Сначала включите связь","Enable the link first"));
            return;
        }
        if(icon(cell(list.w-40,29),ic::X,tr("Удалить назначение","Remove link"),false,pal.faint,14)){
            rememberChange(tr("Удаление связи","Remove destination"));d.links.erase(d.links.begin()+row+modEdit.offset);return;
        }
    }
    scrollbar(list.end(4).pad(0,3),modEdit.offset,count,3);
}
void Studio::motionPanel(R r){
    auto& b=bus();
    auto& mods=b.macros.modulators;
    if(modEdit.channel!=b.id){
        modEdit={};modEdit.channel=b.id;
        meters.motion.clear();graphDirty=true;
    }
    if(live&&!nextFocus&&ctrl&&(ImGui::IsKeyPressed(ImGuiKey_Z,false)||ImGui::IsKeyPressed(ImGuiKey_Y,false))){
        drag={};undo(shift||ImGui::IsKeyPressed(ImGuiKey_Y,false));return;
    }
    auto top=r.top(33);auto channel=top.left(195);
    if(select(channel,b.name,tr("Канал","Channel"),pal.mint))rackMenu(channel);
    auto foot=r.foot(34);
    box(foot.shift(0,-12).top(1),pal.line);
    bool playing=transport.playing();
    if(button(foot.left(127),playing?ic::Pause:ic::Play,playing?tr("Пауза","Pause"):tr("Старт","Play"),playing?Active:Fill,tr("Пробел","Space"))||
       (live&&!nextFocus&&ImGui::IsKeyPressed(ImGuiKey_Space,false))){
        if(playing)pause();else play();
    }
    text(foot.sub(141,0,95,34),fmt("%.2f BPM",doc.tempoAt(playing?transport.position():edit.cursor)),13,pal.muted,Mono);
    if(button(foot.end(139),ic::CircleGauge,tr("Макросы","Macros"),Fill,"Ctrl + M")){close();openMacros();return;}
    if(icon(foot.end(219).left(32),ic::Undo2,tr("Отменить · Ctrl + Z","Undo · Ctrl + Z"),false,pal.muted)){undo();return;}
    if(icon(foot.end(181).left(32),ic::Redo2,tr("Повторить · Ctrl + Y","Redo · Ctrl + Y"),false,pal.muted)){undo(true);return;}
    if(mods.empty()){
        text(top.sub(213,0,543,33),modEdit.connect>=0?tr("Выберите сигнал для макроса","Choose a signal for the macro"):
            tr("Выберите источник движения","Choose a modulation source"),17,pal.ink,Strong);
        if(button(top.end(182),ic::Plus,tr("Без назначений","Unmapped LFO"),Fill))motionPreset(-1);
        auto grid=r.sub(0,53,r.w,r.h-113);
        float w=(grid.w-28)/3,h=(grid.h-13)/2;
        for(int i=0;i<6;++i){
            auto& p=patterns[i];auto tint=colors[i];
            auto card=grid.sub((i%3)*(w+14),(i/3)*(h+13),w,h);
            box(card,hot(card)?blend(pal.graph,tint,.08f):pal.graph,8);
            outline(card,hot(card)?tint:pal.line,8);
            auto inner=card.pad(17,14);
            text(inner.top(23),p.title.get(),16,tint,Strong);
            glyph(inner.top(23).end(24),ic::Plus,hot(card)?tint:pal.muted,18);
            auto graph=inner.sub(1,43,inner.w-2,inner.h-81);
            auto source=factory(i);
            float prev=0;
            for(int j=0;j<=int(graph.w);++j){
                float t=j/graph.w;
                float v=source.wave==ModWave::Follower?clamp(.05f+.79f*std::exp(-std::fmod(t+.3f,.33f)*8.5f)*(.85f+.15f*std::sin(t*19)),0.f,1.f)
                    :source.sample(double(t)*(i==1?2.:i==3||i==5?8.:i==4?4.:1.8));
                float y=graph.bottom()-v*graph.h;
                line(graph.x+j,y,graph.x+j,graph.bottom(),alpha(tint,25));
                if(j)line(graph.x+j-1,prev,graph.x+j,y,tint,1.9f);
                prev=y;
            }
            text(inner.foot(22),p.summary.get(),13,pal.text);
            if(hot(card))pointer();
            if(hit(card)){motionPreset(i);return;}
        }
        text(foot.sub(253,0,477,34),modEdit.connect>=0?nameFor(b,modEdit.connect):
            tr("До 8 источников и 21 назначения у каждого","Up to 8 sources with 21 destinations each"),13,pal.muted,Regular,Center);
        return;
    }
    if(!motionSource()){modEdit.selected=mods.front().id;modEdit.offset=0;}
    auto add=r.sub(0,46,195,32);
    if(button(add,ic::Plus,fmt(tr("Источник   %d / 8","Source   %d / 8"),int(mods.size())),
              int(mods.size())>=maxModulators?Disabled:Active))motionChoices(add);
    for(int i=0;i<int(mods.size());++i){
        auto& m=mods[i];bool on=modEdit.selected==m.id;auto tint=colors[i%8];
        auto row=r.sub(0,86+i*48,195,43);
        box(row,on?blend(pal.graph,tint,.115f):hot(row)?pal.head:pal.graph,6);
        if(on)outline(row,alpha(tint,124),6);
        if(icon(row.left(34),ic::Power,tr("Включить источник","Enable source"),false,m.enabled?tint:pal.faint,16)){
            rememberChange(tr("Состояние модулятора","Toggle modulator"));m.enabled=!m.enabled;
        }
        text(row.sub(37,3,121,22),m.title(),13.5f,m.enabled?pal.ink:pal.muted,Strong);
        string sub=m.wave==ModWave::Follower?(m.source?tr("Внешний вход","Side input"):tr("Свой вход","Own input")):
            m.sync?fmt(tr("%.3g четв.","%.3g beats"),m.beats):fmt("%.2f Hz",m.frequency);
        text(row.sub(37,23,123,16),sub,11.5f,pal.muted,Mono);
        text(row.end(34),std::to_string(m.links.size()),13,on?tint:pal.muted,Mono,Center);
        auto it=meters.motion.find(m.id);
        if(it!=meters.motion.end()&&m.enabled)box(row.foot(2).pad(6,0).left((row.w-12)*it->second.value),tint,1);
        if(hot(row))pointer();
        if(hit(row.end(row.w-34))){modEdit.selected=m.id;modEdit.offset=0;drag={};}
    }
    auto& d=*motionSource();
    int idx=int(&d-mods.data());C tint=colors[idx%8];
    auto right=r.end(r.w-210);auto head=right.top(33);
    if(mods.size()<6){
        auto info=r.sub(0,86+48*mods.size()+13,195,83);
        text(info.top(19),tr("Цепочка","Signal order"),12.5f,pal.text,Strong);
        paragraph(info.foot(58),tr("Источники действуют сверху вниз. Автоматизация параметра имеет приоритет над макросом.",
                  "Sources act from top to bottom. Direct parameter automation takes precedence over macros."),12.5f,pal.muted);
    }
    auto wave=head.left(215);
    if(select(wave,modName(d.wave),tr("Форма движения","Modulation shape"),tint)){
        vector<string> names;
        for(int i=0;i<int(ModWave::Count);++i)names.emplace_back(modName(ModWave(i)));
        options(wave,names,int(d.wave),[this](int i){
            if(auto* d=motionSource()){
                rememberChange(tr("Форма модуляции","Modulation waveform"));
                d->wave=ModWave(i);d->constrain();meters.motion.erase(d->id);
            }
        });
    }
    text(head.sub(233,0,230,33),d.title(),16,pal.ink,Strong);
    if(icon(head.sub(466,0,33,33),ic::Pencil,tr("Переименовать источник","Rename source"),false,pal.muted,15)){
        returnTo=Window::Motion;
        prompt(tr("Название модулятора","Modulator name"),d.title(),[this](string value){
            if(auto s=motionSource()){rememberChange(tr("Название","Name"));s->name=std::move(value);}
        });
        return;
    }
    for(int j=0;j<2;++j){
        int next=idx+(j?1:-1);
        bool can=next>=0&&next<int(mods.size());
        if(button(head.end(j?116:155).left(33),j?ic::ChevronDown:ic::ChevronUp,{},can?Fill:Disabled,
                  j?tr("Опустить","Move down"):tr("Поднять","Move up"),16)){
            rememberChange(tr("Порядок модуляции","Modulation order"));std::swap(mods[next],mods[idx]);return;
        }
    }
    if(button(head.end(77).left(33),ic::CopyPlus,{},int(mods.size())<maxModulators?Fill:Disabled,tr("Дублировать","Duplicate"),16)){
        auto copy=d;copy.id=newId();copy.name=d.title()+tr(" · копия"," · copy");
        rememberChange(tr("Копия модулятора","Duplicate modulator"));modEdit.selected=copy.id;mods.push_back(std::move(copy));return;
    }
    if(button(head.end(33),ic::Trash2,{},Fill,tr("Удалить источник","Remove source"),15,pal.red)){
        rememberChange(tr("Удаление модулятора","Remove modulator"));mods.erase(mods.begin()+idx);
        if(!mods.empty())modEdit.selected=mods[std::min(idx,int(mods.size())-1)].id;
        return;
    }
    auto upper=right.sub(0,46,right.w,208);
    motionGraph(upper.left(upper.w-262),d,tint);
    motionSettings(upper.end(251),d,tint);
    motionRoutes(right.sub(0,268,right.w,right.h-325),d,tint);
    if(modal!=Window::Motion)return;
    const char* help=d.wave==ModWave::Shape?tr("Щелчок — точка · Alt — изгиб · ПКМ — меню","Click to add · Alt to bend · Right-click for options"):
        d.wave==ModWave::Follower?tr("Анализ входа до эффектов и фейдера","Detector reads the input before effects and fader"):
        tr("Перетащите линию по горизонтали для сдвига фазы","Drag the waveform horizontally to shift its phase");
    text(foot.sub(249,0,483,34),d.enabled?help:tr("Источник выключен","Source bypassed"),13,d.enabled?pal.muted:pal.gold,Regular,Center);
}
}

namespace ml::ui {
void Studio::motionDemo(int page){
    focusBus(doc.tracks[1].id);
    auto& b=bus();
    openMotion();
    if(page>=185)return;
    motionPreset(1);motionPreset(2);motionPreset(0);
    auto& mods=b.macros.modulators;
    mods[0].name=tr("Пульс","Pulse");
    mods[0].beats=2;
    mods[0].curve.points={{0,1},{.055,.03f,-.5f},{.16,.11f,-.5f},{.37,.89f,-.5f},{.48,1},{.51,.5f,-.48f},{.68,.7f,-.3f},{.87,1},{1,1}};
    mods[0].connect(2);mods[0].links[1].low=-.25f;mods[0].links[1].high=.18f;
    mods[0].connect(3);mods[0].links[2].low=.17f;mods[0].links[2].high=0;
    mods[1].name=tr("Детектор","Detector");
    mods[2].name=tr("Панорама","Pan");mods[2].links[0].low=-.19f;mods[2].links[0].high=.19f;
    modEdit.selected=mods[(page-179)/2].id;
    auto mon=monitor;mon.motionBus=b.id;
    MixGraph graph(doc,mon,false);AudioBlock out;VisualBlock z;z.count=1024;
    for(int i=0;i<165;++i){
        graph.render(i*1024,z.count,out);z.master=out.master;z.levels=out.levels;
        meters.add(z,clock+(i-165)*1024./doc.rate);
    }
    edit.cursor=165*1024./doc.rate;
}
}
