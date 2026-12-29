#include "studio.hpp"
namespace ml::ui {
void Studio::expressionList(R r){
    auto& d=fingersEdit;auto& c=*current();
    auto count=int(d.order.size());
    box(r,pal.graph,7);outline(r,pal.line,7);
    auto top=r.top(41).pad(12,5);
    text(top.left(136),fmt(tr("Ноты   %d / %d","Notes   %d / %d"),d.row+1,count),13.3f,pal.ink,Strong);
    const auto key=[&](ImGuiKey code){return live&&!nextFocus&&ImGui::IsKeyPressed(code);};
    if((icon(top.end(60).left(29),ic::ChevronUp,tr("Предыдущая нота","Previous note"))||key(ImGuiKey_UpArrow))&&d.row>0)
        expressionSelect(d.order[d.row-1]);
    if((icon(top.end(29),ic::ChevronDown,tr("Следующая нота","Next note"))||key(ImGuiKey_DownArrow))&&d.row<count-1)
        expressionSelect(d.order[d.row+1]);
    auto list=r.sub(7,42,r.w-15,r.h-156);
    int visible=7;float row=list.h/visible;
    d.list=clamp(d.list,0,std::max(0,count-visible));
    scroll(list,d.list,count,visible);
    for(int i=d.list;i<std::min(count,d.list+visible);++i){
        int index=d.order[i];auto& n=c.notes[index];
        auto cell=list.sub(0,(i-d.list)*row,list.w-10,row-3);
        bool marked=selectedNotes.contains(n.id),chosen=d.focus==index;
        const auto* gesture=n.gesture.get();
        if(auto it=d.edits.find(index);it!=d.edits.end())gesture=&it->second.motion;
        if(chosen)gesture=&d.item.motion;
        box(cell,chosen?blend(pal.control,pal.accent,.21f):hot(cell)?pal.hot:pal.panel,5);
        if(chosen)outline(cell,alpha(pal.accent,180),5);
        if(marked)box(cell.left(3).pad(0,6),pal.mint,1.5f);
        text(cell.sub(11,0,44,cell.h),noteName(n.key),13.5f,chosen?pal.ink:pal.text,Strong);
        text(cell.sub(57,0,59,cell.h),fmt("%.2f",n.beat+1),12.4f,pal.muted,Mono);
        if(gesture&&!gesture->empty()){
            auto mini=cell.end(70).pad(9,8);
            for(int k=0;k<mpe::Count;++k)if(!gesture->lines[k].empty()){
                auto hue=k==0?pal.accent:k==1?pal.mint:pal.gold;
                auto y=[&](double phase){
                    float amount=gesture->at(k,phase);
                    return mini.bottom()-mini.h*(k==0?clamp(.5f+amount*.14f,0.f,1.f):amount/127.f);
                };
                for(int l=1;l<=22;++l)line(mini.x+(l-1)*mini.w/22,y((l-1)/22.),mini.x+l*mini.w/22,y(l/22.),alpha(hue,chosen?222:144),1.25f);
            }
        }else line(cell.right()-55,cell.cy(),cell.right()-22,cell.cy(),pal.faint);
        if(hot(cell))pointer();
        if(hit(cell))expressionSelect(index);
        hint(cell,fmt(tr("%s · четверть %.3f · длина %.3f","%s · quarter %.3f · length %.3f"),noteName(n.key).c_str(),n.beat+1,n.length));
    }
    scrollbar(list.end(6),d.list,count,visible);
    auto detail=r.foot(109).pad(12,8);
    auto& selected=c.notes[d.focus];
    text(detail.top(26),fmt(tr("%s    ·    %.3f четв.","%s    ·    %.3f beats"),noteName(selected.key).c_str(),selected.length),13,pal.text,Strong);
    for(int k=0;k<2;++k){
        auto area=detail.sub(0,29+k*34,detail.w,30);
        auto label=k?tr("Отпускание","Release"):tr("Сила удара","Velocity");
        text(area.left(106),label,13,pal.muted);
        float val=k?d.item.release:d.item.velocity;
        if(field(area.end(80),val,valueParam(label,k?0:1,127,k?0:100,1),false,{},k?pal.gold:pal.mint,false)){
            expressionTouch(down);
            (k?d.item.release:d.item.velocity)=val;
        }
    }
}
void Studio::expressionPanel(R r){
    auto& d=fingersEdit;auto* c=current();
    if(!c||d.focus<0||c->id!=d.clip||d.focus>=int(c->notes.size())){close();return;}
    if(!down)d.tracking=false;
    const auto key=[&](ImGuiKey k){return live&&!nextFocus&&ImGui::IsKeyPressed(k,false);};
    if(ctrl&&key(ImGuiKey_Enter)){expressionCommit();return;}
    auto top=r.top(32);
    if(button(top.left(41),cuePlay?ic::Square:ic::Play,{},cuePlay?Active:Bright,tr("Прослушать · Пробел","Preview · Space"),16)||key(ImGuiKey_Space))
        expressionPlay(true);
    for(int i=0;i<2;++i){
        auto b=top.sub(50+i*74,0,70,32);
        if(button(b,nullptr,i?tr("После","After"):tr("До","Before"),d.before==!i?Active:Subtle,
            i?tr("Правка · B","Edit · B"):tr("Исходник · A","Original · A"))||(!ctrl&&key(i?ImGuiKey_B:ImGuiKey_A))){
            d.before=!i;expressionPlay(!cuePlay);
        }
    }
    if(button(top.sub(207,0,120,32),ic::Headphones,d.solo?tr("Одна нота","One note"):tr("Весь клип","Whole clip"),d.solo?Active:Fill,
              tr("Слушать ноту отдельно или со всей партией","Listen alone or with all notes in this clip"),13,pal.mint)){
        d.solo=!d.solo;expressionPlay(false);
    }
    auto copy=top.sub(343,0,34,32),paste=copy.shift(39),undo=copy.shift(87),redo=undo.shift(39);
    if(button(undo,ic::Undo2,{},d.past.empty()?Disabled:Subtle,tr("Отменить · Ctrl + Z","Undo · Ctrl + Z"))||(ctrl&&!shift&&key(ImGuiKey_Z)))expressionUndo(false);
    if(button(redo,ic::Redo2,{},d.future.empty()?Disabled:Subtle,tr("Повторить · Ctrl + Y","Redo · Ctrl + Y"))||
        (ctrl&&(key(ImGuiKey_Y)||(shift&&key(ImGuiKey_Z)))))expressionUndo(true);
    if(button(copy,ic::Copy,{},Subtle,tr("Копировать кривую · Ctrl + C","Copy curve · Ctrl + C"))||(ctrl&&key(ImGuiKey_C))){
        d.lineCopy=d.axis;d.copied=d.item.motion.lines[d.axis];d.comment=tr("Кривая скопирована","Curve copied");
    }
    if((button(paste,ic::ClipboardPaste,{},d.lineCopy<0?Disabled:Subtle,tr("Вставить с пересчётом диапазона · Ctrl + V","Paste and map range · Ctrl + V"))||
       (ctrl&&key(ImGuiKey_V)))&&d.lineCopy>=0){
        expressionTouch();
        auto& dst=d.item.motion.lines[d.axis];dst=d.copied;
        if(d.axis!=d.lineCopy)for(auto& pt:dst){
            auto fraction=(pt.value-mpe::low(d.lineCopy))/(mpe::high(d.lineCopy)-mpe::low(d.lineCopy));
            pt.value=std::lerp(mpe::low(d.axis),mpe::high(d.axis),fraction);
        }
        expressionPoint(d.axis,0);
    }
    auto right=top.end(409);
    if(button(right.left(104),ic::Spline,tr("Точки","Nodes"),!d.pencil?Active:Fill,tr("Перемещать точки","Move points")))d.pencil=false;
    if(button(right.sub(111,0,99,32),ic::PencilLine,tr("Кисть","Draw"),d.pencil?Active:Fill,tr("Рисовать от руки · D","Draw freehand · D")))d.pencil=true;
    if(!ctrl&&key(ImGuiKey_D))d.pencil=!d.pencil;
    text(right.sub(218,0,71,32),tr("Сетка","Grid"),13,pal.muted,Regular,Right);
    R snap=right.end(109);
    auto free=tr("Свободно","Free");
    if(select(snap,d.grid?fmt("1/%d",d.grid):string(free),tr("Доли длины ноты. Alt отключает сетку.","Fractions of note length. Alt bypasses snap."))){
        Choices items;
        for(int n:{0,4,8,12,16,24,32,64})items.emplace_back(n?fmt("1/%d",n):string(free),[this,n]{fingersEdit.grid=n;},nullptr,"",d.grid==n);
        pop(std::move(items),snap,125);
    }
    auto body=r.sub(0,46,r.w,r.h-101);
    expressionList(body.left(224));
    auto curves=body.end(body.w-238);
    float h=(curves.h-57)/3;
    for(int k=0;k<mpe::Count;++k){
        if(!ctrl&&key(ImGuiKey(int(ImGuiKey_1)+k)))expressionPoint(k,0);
        expressionLane(curves.sub(0,k*(h+7),curves.w,h),k);
    }
    auto edit=curves.foot(36);
    auto& line=d.item.motion.lines[d.axis];
    bool has=d.point>=0&&d.point<int(line.size());
    C tint=d.axis==0?pal.accent:d.axis==1?pal.mint:pal.gold;
    glyph(edit.left(21),ic::ChartSpline,tint,16);
    text(edit.sub(28,0,95,36),mpe::title(d.axis),13,tint,Strong);
    if(has){
        auto update=[&](R b,const char* label,float& v,const Param& p){
            text(b.left(b.w-90),label,13,pal.muted);
            auto copy=v;
            if(field(b.end(84).pad(0,2),copy,p,false,{},tint,false)){
                expressionTouch(down);v=copy;return true;
            }
            return false;
        };
        bool change=update(edit.sub(124,0,166,36),tr("Время, %","Time, %"),d.phase,valueParam(tr("Позиция","Position"),0,100,0,.01f));
        change|=update(edit.sub(309,0,186,36),d.axis==0?tr("Полутоны","Semitones"):tr("Значение","Value"),d.value,
            valueParam(mpe::title(d.axis),mpe::low(d.axis),mpe::high(d.axis),mpe::centre(d.axis),d.axis==0?.01f:1.f));
        change|=update(edit.sub(516,0,175,36),tr("Изгиб, %","Bend, %"),d.bend,valueParam(tr("Изгиб","Bend"),-98,98,0,1));
        if(change){
            auto& p=line[d.point];
            double a=d.point?line[d.point-1].phase+1.e-8:0.,b=d.point+1<int(line.size())?line[d.point+1].phase-1.e-8:1.;
            if(a<=b&&std::abs(p.phase*100-d.phase)>1.e-5)p.phase=clamp(d.phase*.01,a,b);
            p.bend=d.bend*.01f;p.value=d.value;
            expressionPoint(d.axis,d.point);
        }
        if(icon(edit.end(31),ic::Trash2,tr("Удалить точку · Del","Remove point · Del"),false,pal.muted,15)||key(ImGuiKey_Delete)){
            expressionTouch();line.erase(line.begin()+d.point);expressionPoint(d.axis,std::min(d.point,int(line.size())-1));
        }
    }else text(edit.end(edit.w-125),tr("Добавьте точку или выберите готовую форму","Click to add a point or choose a shape"),13,pal.muted);
    auto foot=r.foot(36);
    if(d.linked>1)toggle(foot.left(203),fmt(tr("К выбранным · %d","To selection · %d"),d.linked),d.all,
        tr("Применить все три кривые к выделенным нотам","Apply all three curves to selected notes"));
    else text(foot.left(207),c->name,13.3f,pal.text,Strong);
    auto help=foot.sub(215,0,foot.w-485,36);
    auto tip=tr("Shift и движение вверх или вниз меняют изгиб. ПКМ удаляет точку.","Shift-drag vertically to bend. Right-click removes a point.");
    if(d.arp)tip=tr("Для передачи MPE выключите арпеджиатор на дорожке.","Disable the arpeggiator to pass note expression through.");
    else if(d.overflow)tip=tr("Свыше 15 одновременных нот. Лишние звучат без MPE.","More than 15 simultaneous notes. Extra notes play without MPE.");
    text(help,d.comment.empty()?string(tip):d.comment,12.1f,d.arp||d.overflow?pal.gold:pal.muted);
    if(button(foot.end(247).left(100),nullptr,tr("Отмена","Cancel"),Fill)){close();return;}
    if(button(foot.end(137),ic::Check,tr("Применить","Apply"),Bright,tr("Применить · Ctrl + Enter","Apply · Ctrl + Enter")))expressionCommit();
}
}
