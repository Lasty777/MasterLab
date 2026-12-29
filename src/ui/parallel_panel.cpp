#include "studio.hpp"
#include "audio/parallel.hpp"
namespace ml::ui {
void Studio::parallelPreview(R r,Slot& m){
    if(!m.split)return;
    auto& p=m.p;
    auto& args=device(m.type).args;
    auto layout=*m.split;
    auto count=layout.size();parallel.lane=clamp(parallel.lane,0,count-1);
    auto top=r.top(27);
    parallelModes(top.left(156),m);
    auto title=top.sub(165,0,top.w-340,27);
    if(layout.mode==SplitMode::Zones){
        text(title.left(72),tr("Выбор","Select"),13,pal.muted);
        auto slider=title.sub(73,0,title.w-75,27);
        fader(slider,p[0],args[0],pal.accent,false);parallelControl(slider,m,0);
    }else{
        text(title,layout.bands()?fmt(tr("FIR   ·   %d отсч.","FIR   ·   %d taps"),crossoverSize(doc.rate)):
            fmt(tr("Цепей · %d","%d chains"),count),13,pal.muted,Strong);
    }
    text(top.end(169).left(62),tr("Выход","Output"),13,pal.muted,Strong,Right);
    field(top.end(99),p[split::output],args[1],true,{},pal.gold);parallelControl(top.end(99),m,1);
    if(r.h<72)return;
    auto body=r.foot(r.h-35);
    float left=std::min(body.w*.55f,386.f);
    parallelPlot(body.end(body.w-left-9),m,false);
    float h=std::min(69.f,body.h/count);
    for(int i=0;i<count;++i){
        auto row=body.sub(0,h*i,left,h-3);
        auto a=split::part(i);
        auto col=colors[i];
        bool active=p[a+split::Active]>.5f,solo=p[a+split::Solo]>.5f;
        box(row,parallel.lane==i?blend(pal.graph,col,.085f):pal.graph,5);
        box(row.left(3),col,2);
        auto center=row.cy();
        auto f=[&](float x,float w){return R{row.x+x,center-std::min(13.f,row.h/2),w,std::min(row.h,26.f)};};
        if(icon(f(6,23),ic::Power,tr("Включить цепь","Enable chain"),false,active?col:pal.faint,14)){
            rememberChange(m.name());p[a+split::Active]=active?0:1;
        }
        if(button(f(31,24),nullptr,"S",solo?Active:Subtle,tr("Соло цепи","Solo chain"),12)){
            rememberChange(m.name());p[a+split::Solo]=solo?0:1;
        }
        auto label=f(63,row.w-159);
        text(label,layout.name(i),13,active?pal.text:pal.muted,Strong);
        if(hot(label)){pointer();hint(label,tr("Изменить состав цепи","Edit this chain"));}
        if(hit(label)){openParallel(m.id);parallel.lane=i;}
        auto gain=f(row.w-93,88);
        field(gain,p[a],args[a],true,{},col);parallelControl(gain,m,a);
        if(h>30)parallelMeter(row.foot(3).pad(8,0),m,i);
    }
}
void Studio::parallelPanel(R r){
    auto* effectSlot=effect();
    if(!effectSlot||!effectSlot->split){close();return;}
    auto& m=*effectSlot;auto& p=m.p;
    auto layout=*m.split;layout.constrain(doc.rate);
    auto& chain=bus().fx;
    const auto& args=device(m.type).args;
    int count=layout.size();
    parallel.lane=clamp(parallel.lane,0,count-1);
    const auto top=r.top(33);
    parallelModes(top.left(190),m);
    if(layout.mode<SplitMode::MidSide){
        for(int i=2;i<=4;++i){
            if(button(top.sub(199+(i-2)*38,0,34,32),nullptr,std::to_string(i),i==count?Active:Fill,tr("Число цепей","Chain count"))){
                auto next=layout;next.count=i;parallelLayout(m.id,next,layout.mode==SplitMode::Zones&&i!=count);
                return;
            }
        }
        auto middle=top.sub(330,0,281,33);
        if(layout.mode==SplitMode::Zones){
            auto slider=middle.left(182);
            fader(slider,p[0],args[0],pal.accent,false);parallelControl(slider,m,0);
            auto value=middle.end(87);
            field(value,p[0],args[0],true,{},pal.accent);parallelControl(value,m,0);
        }else text(middle,layout.mode==SplitMode::Sum?tr("Уровни складываются","Levels add together"):tr("Среднее активных цепей","Average of active chains"),13,pal.muted);
    }else if(layout.bands()){
        for(int i=0;i<count-1;++i){
            auto cut=top.sub(199+i*104,0,98,33);
            float hz=layout.cuts[i],lo=i?layout.cuts[i-1]*1.05f:35;
            float hi=i==count-2?std::min(21500.f,.46f*doc.rate):layout.cuts[i+1]/1.05f;
            if(field(cut,hz,valueParam(tr("Раздел","Crossover"),lo,std::max(lo+1,hi),layout.cuts[i],1,Unit::Hz,true),false,
                     tr("Потяните или дважды щёлкните для точного ввода","Drag or double-click to type"),colors[i],false)){
                if(!active(controlId(cut))||drag.pending){rememberChange(m.name());drag.pending=false;}
                else updateProject();
                layout.cuts[i]=hz;layout.constrain(doc.rate);m.split=make_shared<Branches>(layout);
            }
            if(hot(cut)&&pressed&&(ctrl||dbl)){
                returnTo=Window::Parallel;
                prompt(tr("Частота раздела, Гц","Crossover in Hz"),fmt("%.1f",hz),[this,id=m.id,i,layout,lo,hi](string s)mutable{
                    std::replace(s.begin(),s.end(),',','.');
                    layout.cuts[i]=clamp(std::stof(s),lo,std::max(lo,hi));parallelLayout(id,layout);
                });
                return;
            }
        }
        text(top.sub(521,0,116,33),fmt("FIR %d",crossoverSize(doc.rate)),12.5f,pal.muted,Mono);
    }else text(top.sub(207,0,403,33),layout.mode==SplitMode::MidSide?
        tr("A · центр   /   B · боковая составляющая","A · mid signal   /   B · side signal"):
        tr("A · левый канал   /   B · правый канал","A · left channel   /   B · right channel"),13,pal.muted);
    text(top.sub(640,0,67,33),tr("Выход","Output"),13,pal.muted,Strong,Right);
    auto output=top.sub(715,0,94,33);
    field(output,p[1],args[1],true,{},pal.gold);parallelControl(output,m,1);
    text(top.sub(814,0,42,33),"Mix",13,pal.muted,Strong,Center);
    float mix=m.mix*100;auto wet=top.end(87);
    if(field(wet,mix,valueParam("Mix",0,100,100,1,Unit::Percent),true,{},pal.accent,false))m.mix=mix*.01f;
    parallelControl(wet,m,-1);
    R strips=r.sub(0,48,464,232);
    auto label=[&](float x,float w,const char* s){text(strips.sub(x,0,w,24),s,12.5f,pal.muted,Strong,Center);};
    label(0,148,tr("Цепь","Chain"));label(224,79,tr("Уровень","Gain"));label(308,69,tr("Баланс","Pan"));label(386,70,tr("Ширина","Width"));
    const float h=207.f/count;
    for(int i=0;i<count;++i){
        R row=strips.sub(0,26+h*i,strips.w,h-5);
        bool edit=parallel.lane==i;
        int a=split::part(i);
        C tint=colors[i];
        box(row,edit?blend(pal.graph,tint,.085f):pal.graph,6);
        if(edit)outline(row,alpha(tint,122),6);
        auto center=row.cy()-(count==2?7.f:2.f);
        auto part=[&](float x,float w){return R{row.x+x,center-14,w,28};};
        text(part(3,28),fmt("%c",'A'+i),14,tint,Mono,Center);
        auto name=part(32,112);
        text(name,layout.name(i),13.5f,pal.ink,Strong);
        if(hot(name)){pointer();hint(name,tr("Дважды щёлкните, чтобы переименовать цепь","Double-click to rename this chain"));}
        if(hit(row))parallel.lane=i;
        if(hit(name)&&dbl){
            returnTo=Window::Parallel;
            prompt(tr("Название цепи","Chain name"),layout.name(i),[this,id=m.id,i,layout](string s)mutable{
                if(s.size()>256)throw Error(tr("Слишком длинное название","Name is too long"));
                layout.names[i]=s;parallelLayout(id,layout);
            });return;
        }
        auto switcher=[&](int arg,float x,const char* sym,const char* title,const char* tip){
            int index=a+arg;
            bool on=p[index]>.5f;
            R target=part(x,24);
            if(button(target,sym,title,on?Active:Subtle,tip,13,on?tint:pal.muted)){
                rememberChange(args[index].title.get());p[index]=on?0.f:1.f;
            }
            parallelControl(target,m,index);
        };
        switcher(split::Active,145,ic::Power,"",tr("Включить цепь","Enable chain"));
        switcher(split::Solo,171,nullptr,"S",tr("Соло цепи","Solo chain"));
        switcher(split::Flip,197,nullptr,"Ø",tr("Инверсия полярности","Invert polarity"));
        for(int j=0;j<3;++j){
            R control=j==0?part(225,79):j==1?part(308,70):part(382,75);
            field(control,p[a+j],args[a+j],true,{},j==0?tint:pal.text);parallelControl(control,m,a+j);
        }
        if(count==2){
            auto hint=row.sub(15,row.h-31,row.w-30,18);
            string names;
            for(auto& d:chain)if(d.parent==m.id&&d.branch==i){if(!names.empty())names+="   ·   ";names+=d.name();}
            text(hint,names.empty()?tr("Сквозной сигнал","Dry signal"):names,12.5f,pal.muted);
        }
        parallelMeter(row.foot(10).top(4).pad(12,0),m,i);
    }
    auto graph=r.sub(478,50,r.w-478,224);
    if(layout.mode==SplitMode::Zones){
        parallelPlot(graph.top(183),m,true);
        auto control=graph.foot(34);
        int a=split::part(parallel.lane);
        for(int k=0;k<4;++k){
            int index=a+split::First+k;
            const char* names[]={tr("От","From"),tr("До","To"),"In","Out"};
            text(control.sub(k*81,0,33,34),names[k],12.5f,pal.muted,Strong,Center);
            auto f=control.sub(k*81+33,2,46,30);
            field(f,p[index],args[index],true,{},colors[parallel.lane]);parallelControl(f,m,index);
        }
        if(button(control.end(135),nullptr,layout.power?tr("Равная мощность","Equal power"):tr("Линейно","Linear"),Fill)){
            layout.power=!layout.power;parallelLayout(m.id,layout);
        }
    }else parallelPlot(graph,m,true);

    auto bar=r.sub(0,285,r.w,30);
    text(bar.left(279),bus().name+tr("    /    Эффекты","    /    Effects"),15,pal.text,Strong);
    text(bar.sub(281,0,221,30),tr("Маршрут сигнала","Signal path"),13,pal.muted,Strong);
    if(button(bar.end(405).left(172),ic::Layers,tr("Новый набор","New preset"),Fill,
        tr("Добавить новый набор, сохранив текущий","Insert a new rack and keep the current one"))){
        Choices list;
        const Text styles[]={{"Параллельная компрессия","Parallel compression"},{"Широкий верх · M/S","Airy sides · M/S"},
            {"Три диапазона · FIR","Three bands · FIR"},{"Переходы по зонам","Morph between chains"}};
        for(int i=0;i<4;++i)list.emplace_back(styles[i],[this,i]{parallelPreset(i);},ic::Plus);
        pop(std::move(list),bar.end(405).left(172),263);
    }
    auto add=bar.end(224);
    if(button(add,ic::Plus,fmt(tr("Эффект в цепь %c","Add effect to chain %c"),'A'+parallel.lane),Active,{},13,colors[parallel.lane]))
        parallelAdd(add,m.id,parallel.lane);
    vector<int> available;
    for(int i=0;i<int(chain.size());++i)if(chain[i].branchable()&&(!chain[i].parent||chain[i].parent==m.id))
        available.push_back(i);
    R list=r.sub(0,321,r.w,151);
    scroll(list,parallel.offset,int(available.size()),4);
    if(available.empty()){
        box(list,pal.graph,6);
        glyph(list.top(87).foot(42),ic::GitFork,pal.accent,24);
        text(list.foot(61).top(28),tr("Добавьте эффект в выбранную цепь","Add a device to the selected chain"),14,pal.text,Strong,Center);
    }
    int root=int(&m-chain.data());
    for(int j=parallel.offset;j<std::min(int(available.size()),parallel.offset+4);++j){
        auto i=available[j];auto& fx=chain[i];
        auto row=list.sub(0,(j-parallel.offset)*38,r.w-13,35);
        bool linked=fx.parent==m.id;
        box(row,linked?blend(pal.graph,colors[fx.branch],.055f):pal.graph,4);
        if(icon(row.left(32),ic::Power,tr("Обход эффекта","Bypass device"),false,fx.enabled?pal.mint:pal.faint,14))toggleDevice(fx);
        auto title=row.sub(34,0,225,35);
        text(title,fx.name(),13.5f,fx.enabled?pal.text:pal.muted,Strong);
        auto open=[&]{
            auto id=fx.id;close();focusFx(id);tabId=Tab::Devices;rackScroll=std::max(0,i-2);
        };
        if(hot(title)){pointer();hint(title,tr("Открыть параметры","Edit device"));}
        if(hit(title)){open();return;}
        float w=404.f/(count+2);
        for(int k=0;k<count+2;++k){
            int lane=k-1;bool branch=lane>=0&&lane<count;
            bool selected=branch?linked&&lane==fx.branch:!linked&&(k?i>root:i<root);
            auto label=branch?fmt("%c",'A'+lane):k?tr("После","After"):tr("До","Before");
            R dest=row.sub(271+w*k,4,w-4,27);
            C col=branch?colors[lane]:pal.text;
            if(button(dest,nullptr,label,selected?Active:Subtle,branch?layout.name(lane):label,13,selected?col:pal.muted)&&!selected){
                rememberChange(tr("Назначение цепи","Chain routing"));
                auto id=fx.id;
                split::assign(chain,id,m.id,branch?lane:-1,k==0);
                if(branch)parallel.lane=lane;
                parallel.selected=id;return;
            }
        }
        auto move=[&](int step){
            int k=i+step;
            if(k<0||k>=int(chain.size())||!chain[k].branchable()||chain[k].parent!=fx.parent||(linked&&chain[k].branch!=fx.branch))return false;
            auto place=row.sub(step<0?685:718,3,29,29);
            if(icon(place,step<0?ic::ArrowUp:ic::ArrowDown,step<0?tr("Выше","Up"):tr("Ниже","Down"),false,pal.muted,15)){
                moveFx(fx.id,step);return true;
            }
            return false;
        };
        if(move(-1)||move(1))return;
        if(button(row.end(170).pad(4,4),ic::SlidersHorizontal,tr("Параметры","Edit device"),Fill)){open();return;}
    }
    scrollbar(list.end(8),parallel.offset,int(available.size()),4);
    auto foot=r.foot(35);
    if(button(foot.left(116),ic::Power,m.enabled?tr("Вкл.","On"):tr("Обход","Bypass"),m.enabled?Active:Fill))toggleDevice(m);
    if(button(foot.sub(125,0,132,35),ic::CircleGauge,tr("Макросы","Macros"),Fill)){close();openMacros();return;}
    bool playing=transport.playing();
    if(button(foot.sub(266,0,118,35),playing?ic::Pause:ic::Play,playing?tr("Пауза","Pause"):tr("Старт","Play"),Fill)||
        (live&&!nextFocus&&ImGui::IsKeyPressed(ImGuiKey_Space,false))){
        if(playing)pause();else play();
    }
    text(foot.sub(400,0,389,35),tr("Правая кнопка · автоматизация    Shift · макрос","Right-click · automate     Shift + right-click · macro"),12.5f,pal.muted);
    if(button(foot.end(144),ic::Check,tr("Готово","Done"),Primary)||(live&&!nextFocus&&ImGui::IsKeyPressed(ImGuiKey_Enter,false)))close();
}
}
