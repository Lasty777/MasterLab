#include "studio.hpp"

namespace ml::ui {
namespace {
string partName(const PatternRow& r,const Track* t){
    if(!r.name.empty())return r.name;
    if(!t)return tr("Нет дорожки","Unassigned");
    if(t->instrument==Instrument::Pads){
        if(auto it=t->pads.find(r.key);it!=t->pads.end()&&!it->second.name.empty())return it->second.name;
    }else if(t->instrument==Instrument::Drums){
        switch(r.key){
            case 36:return tr("Бочка","Kick");case 38:return tr("Рабочий","Snare");case 39:return tr("Хлопок","Clap");
            case 42:return tr("Хэт","Closed hat");case 46:return tr("Открытый хэт","Open hat");
            case 45:return tr("Том 1","Low tom");case 47:return tr("Том 2","High tom");case 51:return tr("Райд","Ride");
        }
    }
    return t->name;
}
C rowColor(const PatternRow& row,const Track* t,int index){
    if(!t)return rgb(0xff738a);
    constexpr int palette[]={0,4,3,1,7,5,6,2};
    return colors[t->instrument==Instrument::Drums||t->instrument==Instrument::Pads?palette[index%8]:clamp(t->color,0,7)];
}
}
void Studio::patternGrid(R r,Pattern& x){
    auto& d=board;
    int tick=-1;
    if(cuePlay&&transport.playing()){
        tick=clamp(int(std::floor(doc.between(d.at,transport.position())*x.grid)),0,x.steps-1);
        if(d.follow&&!down)d.page=tick/d.columns;
    }
    float label=r.w<1040?254.f:276.f;
    float graphHeight=clamp(r.h*.32f,134.f,168.f);
    auto grid=r.top(r.h-graphHeight-12),graph=r.foot(graphHeight);
    box(grid,pal.graph,7);outline(grid,pal.line,7);
    auto h=grid.top(40);
    auto add=h.sub(7,6,103,28);
    if(button(add,ic::Plus,tr("Ряд","Row"),Fill,tr("Добавить ноту инструмента","Add an instrument row"),12.6f))patternMenu(add,-2);
    if(button(h.sub(116,6,label-124,28),ic::Drum,tr("8 ударных","8 drums"),Fill,
            tr("Новая драм-машина с 8 пустыми рядами","New drum kit with eight blank rows"),12.6f)){
        patternAdd(1);return;
    }
    float gutter=12;
    auto cells=R{grid.x+label,grid.y+39,grid.w-label-gutter,grid.h-45};
    int count=int(x.rows.size()),visible=std::min(count,std::max(8,int(cells.h/33)));
    float dy=std::min(44.f,cells.h/visible),dx=cells.w/d.columns;
    d.scroll=clamp(d.scroll,0,count-visible);
    bool solo=x.solo(),painted=false;
    auto cellAt=[&](int i){return (d.page*d.columns+i);};
    for(int col=0;col<d.columns;++col){
        int i=cellAt(col);if(i>=x.steps)break;
        R area{cells.x+col*dx,h.y+6,dx,27};
        bool bar=(i%x.grid)==0;
        if(bar)line(area.x,grid.y+9,area.x,grid.bottom()-8,alpha(pal.border,115));
        if(tick==i)box(area.pad(2,0),pal.mint,5);
        else if(hot(area))box(area.pad(2,0),pal.hot,5);
        text(area,std::to_string(i+1),d.columns==16?12.3f:11.2f,
             tick==i?pal.base:bar?pal.ink:pal.text,Mono,Center);
        if(hit(area)){
            if(!cuePlay)patternPlay(true);
            if(cuePlay)transport.seek(doc.advance(d.at,double(i)/x.grid));
        }
        hint(area,tr("Слушать с этого шага","Listen from this step"));
    }
    if(tick>=0&&tick/d.columns==d.page){
        float px=cells.x+dx*(tick%d.columns);
        box({px,cells.y,dx,cells.h},alpha(pal.mint,20));
    }
    for(int k=0;k<visible;++k){
        int i=d.scroll+k;
        auto& row=x.rows[i];
        auto* track=doc.track(row.track);
        auto color=rowColor(row,track,i);
        R area{grid.x+6,cells.y+k*dy,label-13,dy};
        auto title=area.pad(0,2);
        bool enabled=!row.mute&&(!solo||row.solo);
        bool selected=d.row==i;
        box(title,selected?blend(pal.graph,color,.13f):hot(area)?pal.control:pal.head,5);
        if(selected)outline(title,alpha(color,110),5);
        box(title.left(3).pad(0,4),color,2);
        auto m=R{area.x+7,area.cy()-11,22,22};
        if(button(m,nullptr,"M",row.mute?Active:Plain,tr("Заглушить ряд","Mute row"),11.5f,row.mute?pal.red:pal.muted)){
            d.row=i;x.rows.edit()[i].mute=!row.mute;patternChange(x);return;
        }
        if(button(m.shift(23),nullptr,"S",row.solo?Active:Plain,tr("Соло","Solo row"),11.5f,row.solo?pal.gold:pal.muted)){
            d.row=i;x.rows.edit()[i].solo=!row.solo;patternChange(x);return;
        }
        auto note=title.end(101).left(72);
        auto name=title.sub(56,0,title.w-159,title.h);
        text(name,partName(row,track),title.h<26?12.2f:13.1f,enabled?selected?color:pal.ink:pal.faint,Strong);
        if(hot(name)){
            pointer();string description=track?track->name+"   ·   "+noteName(row.key):tr("Нужна дорожка","Assign a track");
            hint(name,description+tr("    /    ПКМ — настройки ряда","    /    Right click for row settings"));
            if(hit(name))d.row=i;
        }
        if(context(name)||icon(title.end(26),ic::EllipsisVertical,tr("Настройки ряда и дорожка","Row settings and track"),false,pal.muted,14)){
            d.row=i;patternMenu(title.end(26),i);
        }
        note=note.pad(0,std::max(1.f,(note.h-25)*.5f));
        if(select(note,noteName(row.key),tr("Нота · Колесо меняет высоту","Note · Scroll for pitch"),color)){
            Choices rows;
            for(int key=0;key<128;++key)rows.emplace_back(noteName(key),[this,x,i,key]()mutable{
                x.rows.edit()[i].key=key;board.row=i;patternChange(x);
            },nullptr,std::to_string(key),key==row.key);
            pop(std::move(rows),note,123);
        }
        if(hot(note)&&wheel){
            int pitch=clamp(row.key+(wheel>0?1:-1)*(shift?12:1),0,127);
            wheel=0;d.row=i;x.rows.edit()[i].key=pitch;patternChange(x);return;
        }
        int cycle=row.span(x.steps);
        for(int col=0;col<d.columns;++col){
            int idx=cellAt(col);
            R cell{cells.x+col*dx,area.y,dx,dy};
            auto inner=cell.pad(dx>30?2.45f:1.55f,3.3f);
            if(idx>=x.steps){box(inner,blend(pal.graph,pal.line,.24f),3);continue;}
            if((idx+1)%cycle==0&&cycle<x.steps)box({cell.right()-1,cell.y+4,1,cell.h-8},alpha(color,153));
            int at=idx%cycle;
            auto& step=row.steps[at];
            bool ghost=idx>=cycle;
            bool hover=hot(cell);
            C bg=idx/x.grid%2?pal.head:pal.control;
            float intensity=(.53f+.47f*step.velocity/127.f)*(enabled?1.f:.29f)*(ghost?.5f:1.f);
            if(step.active)bg=blend(pal.graph,color,intensity);
            else if(ghost)bg=blend(pal.graph,bg,.59f);
            if(hover||idx==tick)bg=blend(bg,pal.ink,hover?.19f:.12f);
            box(inner,bg,4);
            if(step.active){
                if(step.chance!=100)box(inner.foot(3).left(inner.w*step.chance*.01f),alpha(pal.base,165),2);
                for(int j=1;j<step.repeat;++j){
                    float px=inner.x+inner.w*j/step.repeat;
                    line(px,inner.y+4,px,inner.bottom()-4,alpha(pal.base,141));
                }
                if(step.pitch&&dx>30&&step.repeat==1)
                    text(inner,fmt("%+d",step.pitch),11.5f,pal.base,Mono,Center);
            }
            if(idx==tick||hover)outline(inner,idx==tick?pal.mint:alpha(color,198),4,1.4f);
            if(!hover)continue;
            pointer();
            hint(cell,fmt(tr("Шаг %d   ·   Сила %d   ·   Шанс %d%%   ·   Повтор ×%d","Step %d   ·   Velocity %d   ·   Chance %d%%   ·   Repeat ×%d"),
               at+1,step.velocity,step.chance,step.repeat));
            if(hit(cell)||context(cell)){
                d.stroke=context(cell)||step.active?2:1;d.strokeRow=i;d.row=i;d.lastCell=-1;d.changed=false;
            }
            if((d.stroke==1||d.stroke==2)&&(i!=d.strokeRow||d.lastCell!=idx)){
                int last=i!=d.strokeRow||d.lastCell<0?idx:d.lastCell;
                d.row=d.strokeRow=i;d.lastCell=idx;
                auto& rowEdit=x.rows.edit()[i];
                for(int j=std::min(last,idx);j<=std::max(last,idx);++j)rowEdit.steps[j%cycle].active=d.stroke==1;
                painted=true;
            }
        }
    }
    if(!d.stroke)scroll(grid,d.scroll,count,visible);
    scrollbar(grid.end(8).sub(0,41,5,grid.h-49),d.scroll,count,visible);
    patternSteps(graph,x,label,tick);
    if(painted)patternChange(x,true);
}

void Studio::patternSteps(R r,Pattern& x,float label,int tick){
    struct Attribute {
        Text name,hint;
        int PatternStep::*member;
        int lo,hi;
        const char* suffix;
    };
    constexpr Attribute params[]={
        {{"Сила","Velocity"},{"Скорость нажатия","Note velocity"},&PatternStep::velocity,1,127,""},
        {{"Шанс","Chance"},{"Вероятность в процентах","Chance in percent"},&PatternStep::chance,0,100,"%"},
        {{"Длина","Gate"},{"Процент длины шага. Колесо для точной настройки","Percentage of step length. Scroll for fine control"},&PatternStep::gate,1,800,"%"},
        {{"Сдвиг","Shift"},{"Сдвиг на долю шага","Offset in percent of the step"},&PatternStep::shift,-49,49,"%"},
        {{"Повтор","Repeat"},{"Удары в пределах одного шага","Hits within this step"},&PatternStep::repeat,1,8,"×"},
        {{"Нота","Pitch"},{"Сдвиг в полутонах","Pitch in semitones"},&PatternStep::pitch,-48,48,""},
        {{"Отпуск.","Release"},{"Скорость отпускания ноты","Note-off velocity"},&PatternStep::release,0,127,""},
        {{"Разброс","Variation"},{"Случайное изменение силы удара","Random velocity variation"},&PatternStep::deviation,-126,126,""}
    };
    auto& d=board;
    auto& row=x.rows[d.row];
    auto* track=doc.track(row.track);
    int n=row.span(x.steps);
    auto color=rowColor(row,track,d.row);
    box(r,pal.graph,7);outline(r,pal.line,7);
    auto side=r.left(label-5).pad(11,8);
    auto head=side.top(23);
    text(head.left(head.w-60),partName(row,track),13.9f,color,Strong);
    text(head.end(58),fmt("%02d / %02d",d.row+1,int(x.rows.size())),11.7f,pal.muted,Mono,Right);
    float h=std::min(30.f,(side.h-35)/3.f);
    auto lineAt=[&](int i){return side.sub(0,side.h-(h+5)*(3-i)+5,side.w,h);};
    auto cycle=lineAt(0);
    text(cycle.left(64),tr("Цикл","Cycle"),12.6f,pal.muted);
    auto choice=cycle.end(cycle.w-66);
    if(select(choice,row.cycle?fmt(tr("%d шагов","%d steps"),n):tr("Весь паттерн","Full pattern"),
       tr("Короткий цикл повторяется до конца паттерна","Shorter rows repeat to the end of the pattern"))){
        Choices options;
        for(int i=0;i<=x.steps;++i)options.emplace_back(i?std::to_string(i):tr("Весь паттерн","Full pattern"),[this,x,i,k=d.row]()mutable{
            x.rows.edit()[k].cycle=i;patternChange(x);
        },nullptr,"",row.cycle==i);
        pop(std::move(options),choice,144);
    }
    auto arrows=lineAt(1);
    auto spin=[&](int by){x.rows.edit()[d.row].rotate(x.steps,by);patternChange(x);};
    if(button(arrows.left(34),ic::ArrowLeft,{},Fill,tr("Сдвинуть влево","Rotate left"),15)){spin(-1);return;}
    if(button(arrows.sub(39,0,34,h),ic::ArrowRight,{},Fill,tr("Сдвинуть вправо","Rotate right"),15)){spin(1);return;}
    if(button(arrows.end(arrows.w-78),ic::Eraser,tr("Очистить","Clear"),Fill,tr("Все шаги ряда · Del","Clear this row · Del"),12.4f)){
        x.rows.edit()[d.row].steps={};patternChange(x);return;
    }
    auto fill=lineAt(2);
    float hits=float(clamp(d.pulses,0,n));
    if(field(fill.left(51),hits,valueParam(tr("Удары","Hits"),0,float(n),float(std::min(n,4)),1),false,{},pal.gold,false))d.pulses=int(hits);
    if(button(fill.end(fill.w-56),ic::ChartNoAxesColumn,tr("Распределить","Distribute"),Active,
              tr("Равномерно разместить заданное число ударов","Distribute this number of hits evenly"),12.4f)){
        x.rows.edit()[d.row].distribute(x.steps,int(hits));patternChange(x);return;
    }
    auto area=R{r.x+label,r.y+8,r.w-label-12,r.h-16};
    auto tabs=area.top(26);
    for(int i=0;i<int(std::size(params));++i){
        auto a=tabs.sub(tabs.w*i/8.f,0,tabs.w/8.f,26).pad(1,0);
        if(button(a,nullptr,params[i].name.get(),d.attribute==i?Active:Plain,params[i].hint.get(),12.3f,
            d.attribute==i?color:pal.muted))d.attribute=i;
    }
    auto& param=params[d.attribute];
    int lo=param.lo,hi=param.hi;
    auto bars=area.foot(area.h-35);
    float dx=bars.w/d.columns;
    auto y=[&](int v){
        float unit=float(v-lo)/(hi-lo);
        if(d.attribute==2)unit=std::sqrt(unit);
        return bars.bottom()-4-(bars.h-20)*unit;
    };
    float baseline=y(std::max(0,lo));
    for(int i=0;i<=4;++i){
        float pos=y(lo+(hi-lo)*i/4);
        line(bars.x,pos,bars.right(),pos,alpha(pal.line,168));
    }
    line(bars.x,baseline,bars.right(),baseline,pal.border);
    bool mutation=false;
    for(int i=0;i<d.columns;++i){
        int step=i+d.page*d.columns;if(step>=x.steps)break;
        int at=step%n;
        R area=bars.sub(i*dx,0,dx,bars.h);
        auto& cell=row.steps[at];
        int value=cell.*(param.member);
        bool active=cell.active;
        bool hover=hot(area);
        if(hover){
            pointer(ImGuiMouseCursor_ResizeNS);
            if(pressed){d.stroke=3;d.strokeRow=d.row;d.lastCell=-1;d.changed=false;}
            float unit=clamp((y(lo)-mouse.y)/(y(lo)-y(hi)),0.f,1.f);
            if(d.attribute==2)unit*=unit;
            int next=int(std::lround(lo+(hi-lo)*unit));
            if(context(area))next=PatternStep{}.*(param.member);
            if(wheel){next=clamp(value+(wheel>0?1:-1)*(shift?5:1),lo,hi);wheel=0;mutation=true;}
            if((d.stroke==3&&down)||context(area)||mutation){
                int first=d.lastCell<0||d.stroke!=3?step:d.lastCell;
                for(int j=std::min(first,step);j<=std::max(first,step);++j){
                    int v=first==step?next:int(std::lround(std::lerp(float(d.lastValue),float(next),float(j-first)/(step-first))));
                    auto& target=x.rows.edit()[d.row].steps[j%n];
                    if(target.*(param.member)!=v||!target.active){
                        target.*(param.member)=v;
                        if(!context(area))target.active=true;
                        mutation=true;
                    }
                }
                d.lastCell=step;d.lastValue=next;value=next;
                active=active||!context(area);
            }
            hint(area,tr("Рисуйте по шагам · ПКМ — сброс · Колесо — точно",
                         "Draw across steps · Right click to reset · Scroll for fine control"));
        }
        C shade=active?(step<n?color:blend(pal.graph,color,.45f)):pal.faint;
        float py=y(value),w=std::min(23.f,dx*.48f);
        if(hover||tick==step)box(area,alpha(color,hover?24:12),3);
        if(active||hover){
            float top=std::min(baseline,py);
            box({area.cx()-w*.5f,top,w,std::max(2.f,std::abs(py-baseline))},alpha(shade,115),2);
            box({area.cx()-w*.5f,py-1,w,3},shade,2);
        }else circ(area.cx(),baseline,1.9f,pal.border);
        if(active||hover)text(area.top(14),std::to_string(value)+(dx>34?param.suffix:""),dx>30?11.9f:10.9f,
            hover?pal.ink:shade,Mono,Center);
    }
    if(mutation)patternChange(x,down);
}
}
