#include "studio.hpp"
namespace ml::ui {
void Studio::setOutput(Id source,Id destination){
    auto* b=doc.bus(source);
    if(!b||b->output==destination)return;
    if(!doc.canRoute(source,destination)){message(tr("Невозможно соединить эти каналы","Invalid connection"),true);return;}
    rememberChange(tr("Выход канала","Channel routing"));
    b->output=destination;
}
void Studio::openRoutes(Id group){
    if(!group){
        if(doc.group(rackId))group=rackId;
        else if(auto* t=track())group=t->output;
    }
    if(!doc.group(group))group=doc.groups.empty()?0:doc.groups.front().id;
    routeGroup=group;routeScroll=0;
    show(Window::Routes);
}
void Studio::createGroup(Id id){
    if(doc.groups.size()>=maxGroups){message(tr("Достигнут предел групп","Group limit reached"),true);return;}
    if(!doc.track(id)&&!doc.group(id))id=0;
    Id parent=id?doc.bus(id)->output:0;
    rememberChange(tr("Создать группу","Create group"));
    const Id newGroup=doc.addGroup({},parent).id;
    if(id)doc.bus(id)->output=newGroup;
    focusBus(newGroup);
    openRoutes(newGroup);
}
void Studio::renameGroup(Id id){
    if(auto* g=doc.group(id)){
        if(modal==Window::Routes)returnTo=Window::Routes;
        prompt(tr("Название группы","Group name"),g->name,[this,id](string v){
            if(auto* group=doc.group(id);group&&!v.empty()){
                rememberChange(tr("Название группы","Group name"));
                group->name=std::move(v);
            }
        });
    }
}
void Studio::ungroup(Id id){
    auto* g=doc.group(id);
    if(!g)return;
    bool fromPanel=modal==Window::Routes;
    ask(tr("Разгруппировать?","Ungroup channels?"),g->name+string("\n")+
        tr("Дорожки останутся в проекте и пойдут в обход эффектов этой группы.",
           "Tracks stay in the project and will bypass this group's devices."),
        [this,id,fromPanel]{
            if(auto* group=doc.group(id)){
                auto parent=group->output;
                rememberChange(tr("Разгруппировать","Ungroup"));
                doc.ungroup(id);envelopes.erase(id);lastSelected.erase(id);
                if(rackId==id)focusBus(parent);
                if(fromPanel)openRoutes(parent);
            }
        },tr("Разгруппировать","Ungroup"),[this,fromPanel,id]{if(fromPanel)openRoutes(id);});
}
void Studio::groupMenu(Id id,V where){
    auto* group=doc.group(id);if(!group)return;
    Choices list;
    list.emplace_back(tr("Переименовать","Rename"),[this,id]{renameGroup(id);},ic::Pencil);
    list.emplace_back(tr("Выравнивание громкости","Gain riding"),[this,id]{openRider(id);},ic::ChartSpline,"Ctrl Alt R");
    list.emplace_back(tr("Маршрутизация","Routing"),[this,id]{openRoutes(id);},ic::Network,"F3");
    list.emplace_back(tr("Выход","Output"),[this,id,where]{outputMenu(id,{where.x,where.y,170,0});},ic::Route,"›");
    list.emplace_back(tr("Эффекты группы","Group devices"),[this,id]{focusBus(id,true);},ic::Blocks);
    list.emplace_back(tr("Автоматизация","Automation"),[this,id,where]{if(auto* b=doc.group(id))chooseAutomation({where.x,where.y,170,0},*b);},ic::Spline);
    list.emplace_back();
    list.emplace_back(tr("Разгруппировать","Ungroup"),[this,id]{ungroup(id);},ic::Ungroup,"",false,false,pal.red);
    popup(std::move(list),where);
}
void Studio::outputMenu(Id id,R b){
    auto* bus=doc.bus(id);if(!bus)return;
    Choices list;
    list.emplace_back(doc.master.name,[this,id]{setOutput(id,0);},ic::AudioWaveform,"",!bus->output);
    for(auto& g:doc.groups)if(doc.canRoute(id,g.id))
        list.emplace_back(g.name,[this,id,i=g.id]{setOutput(id,i);},ic::FolderTree,"",bus->output==g.id);
    list.emplace_back();
    list.emplace_back(tr("Новая группа","New group"),[this,id]{createGroup(id);},ic::FolderPlus,"",false,doc.groups.size()>=maxGroups);
    pop(std::move(list),b,232);
}
void Studio::routingPanel(R b){
    R top=b.top(34),foot=b.foot(34);
    auto* selected=doc.group(routeGroup);
    if(!selected&&!doc.groups.empty()){selected=&doc.groups.front();routeGroup=selected->id;}
    auto add=top.end(170);
    if(button(add,ic::FolderPlus,tr("Новая группа","New group"),doc.groups.size()<maxGroups?Primary:Disabled,{},14)){
        createGroup(0);return;
    }
    R choice=top.left(252);
    if(selected){
        if(select(choice,selected->name,tr("Выберите группу для быстрого назначения","Choose a group for the quick assignments"),pal.accent)){
            Choices rows;
            for(auto& g:doc.groups)rows.emplace_back(g.name,[this,id=g.id]{routeGroup=id;},ic::FolderTree,"",routeGroup==g.id);
            pop(std::move(rows),choice,253);
        }
        if(icon(top.sub(261,0,35,34),ic::Pencil,tr("Переименовать группу","Rename group"),false,pal.text,16)){renameGroup(routeGroup);return;}
        if(icon(top.sub(298,0,35,34),ic::Ungroup,tr("Разгруппировать","Ungroup"),false,pal.muted,17)){ungroup(routeGroup);return;}
        if(button(top.sub(348,0,193,34),ic::SlidersHorizontal,tr("Эффекты группы","Group devices"),Fill,{},14)){
            close();focusBus(routeGroup,true);return;
        }
    }else{
        text(top.left(top.w-181),tr("Создайте группу, чтобы обработать несколько дорожек вместе.","Create a group to process several tracks together."),14,pal.text);
    }
    const float outX=b.w-234;
    R header=b.sub(0,42,b.w,36);
    glyph(header.sub(16,0,25,35),ic::FolderInput,pal.muted,14);
    text(header.sub(81,0,198,35),tr("Источник","Source"),12.5f,pal.muted,Strong);
    text(header.sub(333,0,114,35),tr("Уровень","Level"),12.5f,pal.muted,Strong);
    text(header.sub(459,0,100,35),tr("Канал","Channel"),12.5f,pal.muted,Strong);
    text(header.sub(outX,0,185,35),tr("Выход","Output"),12.5f,pal.muted,Strong);
    R list=b.sub(0,77,b.w,b.h-128);
    box(list,pal.graph,6);
    int tracks=int(doc.tracks.size()),n=tracks+int(doc.groups.size());
    const int visible=std::max(1,int(list.h/41));
    float h=list.h/visible;
    routeScroll=clamp(routeScroll,0,std::max(0,n-visible));
    for(int i=routeScroll;i<std::min(n,routeScroll+visible);++i){
        bool isGroup=i>=tracks;
        Bus& bus=isGroup?doc.groups[i-tracks]:static_cast<Bus&>(doc.tracks[i]);
        C color=isGroup?colors[(i-tracks+3)%8]:colors[doc.tracks[i].color%8];
        R row=list.sub(1,(i-routeScroll)*h,b.w-14,h).pad(5,2);
        bool assigned=selected&&bus.output==routeGroup;
        if(bus.id==routeGroup)box(row,alpha(pal.accent,35),4);
        else if(assigned||hot(row))box(row,alpha(assigned?pal.mint:pal.text,17),4);
        R mark=row.sub(11,(row.h-24)*.5f,24,24);
        if(selected&&doc.canRoute(bus.id,routeGroup)){
            if(button(mark,assigned?ic::Check:ic::Plus,{},assigned?Active:Fill,
                      assigned?tr("Вернуть на мастер","Return to master"):tr("Направить в выбранную группу","Route to the selected group"),14))
                setOutput(bus.id,assigned?0:routeGroup);
        }else glyph(mark,ic::Minus,pal.faint,13);
        glyph(row.sub(44,0,25,row.h),isGroup?ic::FolderTree:ic::AudioLines,color,15);
        R name=row.sub(75,0,234,row.h);
        text(name,bus.name,14,color,Strong);
        if(hot(name))pointer();
        hint(name,bus.name+tr(" · Открыть эффекты"," · Open devices"));
        if(hit(name)){close();focusBus(bus.id,true);return;}
        R gain=row.sub(327,(row.h-27)*.5f,92,27);
        field(gain,bus.volume,volumeParam(),true,{},pal.text);
        R m=row.sub(449,gain.y-row.y,29,27),s=m.shift(32);
        if(button(m,nullptr,"M",bus.mute?Active:Fill,tr("Заглушить","Mute"),12,bus.mute?pal.red:pal.muted)){
            rememberChange(tr("Заглушить","Mute"));bus.mute=!bus.mute;
        }
        if(button(s,nullptr,"S",bus.solo?Active:Fill,tr("Соло","Solo"),12,bus.solo?pal.gold:pal.muted)){
            rememberChange(tr("Соло","Solo"));bus.solo=!bus.solo;
        }
        glyph(row.sub(outX-45,0,33,row.h),ic::ArrowRight,pal.faint,16);
        R output=row.sub(outX-6,gain.y-row.y,208,27);
        if(select(output,doc.bus(bus.output)->name,tr("Направить сигнал","Route signal"),bus.output?pal.accent:pal.text))outputMenu(bus.id,output);
    }
    if(n==0)text(list,tr("Добавьте аудио или инструмент в меню «Дорожки»","Add an audio track or instrument from Tracks"),16,pal.muted,Regular,Center);
    scrollbar(list.end(8).pad(1,3),routeScroll,n,visible);
    scroll(list,routeScroll,n,visible);
    text(foot.left(foot.w-160),tr("Кнопка «+» направляет канал в выбранную группу. Порядок групп может быть любым.",
                                  "Use + to route a channel to the selected group. Groups can be nested."),13,pal.muted);
    if(button(foot.end(144),ic::Check,tr("Готово","Done"),Primary,{},14))close();
}
}
