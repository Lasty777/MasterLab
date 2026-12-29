#include "studio.hpp"
namespace ml::ui {
void Studio::dynamicsBands(R r,Slot& m){
    const auto& d=device(m.type);
    auto& p=m.p;
    const auto& display=meters.bandsByDevice[m.id];
    const C tint[4]={dots[1],dots[4],dots[5],dots[6]};
    R top=r.top(26);
    C accent=tint[dynamicsBand];
    float left=r.w>765?90.f:42.f;
    float w=clamp((r.w-left-265)/3,64.f,108.f);
    text(top.left(left),left>48?tr("Раздел LR4","LR4 splits"):"LR4",13,pal.muted,Strong);
    auto bind=[&](R b,int index){if(context(b)){if(shift)quickMacro(m.id,index);else setAutomation(bus().id,{Target::Parameter,m.id,index});}};
    for(int i=0;i<3;++i){
        R part=top.sub(left+w*i,0,w-6,26);
        field(part,p[i],d.args[i],true,tr("Частота раздела · 24 дБ/окт","Crossover · 24 dB/oct"),tint[i]);
        bind(part,i);
    }
    auto delta=top.end(78);
    if(button(delta,nullptr,"Δ  Delta",p[3]>.5f?Active:Fill,tr("Слушать только изменения выбранных полос","Hear only the difference in the active bands"))){
        rememberChange("Delta");p[3]=p[3]>.5f?0:1;
    }
    bind(delta,3);
    auto mode=delta.shift(-173).left(166);
    auto index=bandOffset(dynamicsBand)+8;
    const vector<string> names={tr("Компрессия · пик","Peak compressor"),tr("Компрессия · RMS","RMS compressor"),
        tr("Экспандер","Expander"),tr("Снизу вверх","Upward compressor")};
    if(select(mode,names[clamp(int(p[index]),0,3)],tr("Обработка выбранной полосы","Selected band mode"),accent))
        options(mode,names,int(p[index]),[this,index](int k){
            if(auto* e=effect();e&&e->type==Fx::FourBand){rememberChange(e->name());e->p[index]=float(k);}
        },198);
    bind(mode,index);
    auto h=clamp(r.h*.32f,59.f,100.f);
    R chart=r.sub(0,32,r.w,std::max(32.f,r.h-39-h));
    const auto namesRu=std::array<const char*,4>{tr("Низ","Low"),tr("Низ-сер.","Low mids"),tr("Верх-сер.","High mids"),tr("Верх","High")};
    for(int i=0;i<4;++i){
        int offset=bandOffset(i);
        bool selected=i==dynamicsBand;
        bool bypass=p[offset+9]==1,muted=p[offset+9]==2,solo=p[offset+10]>.5f;
        C col=muted?pal.muted:tint[i];
        R card=chart.sub(chart.w*i/4,0,chart.w/4-3,chart.h);
        box(card,selected?blend(pal.graph,col,.07f):pal.graph,5);
        outline(card,selected?alpha(col,175):pal.line,5,selected?1.4f:1.f);
        R header=card.top(29).pad(4,3);
        if(icon(header.left(23),ic::Power,tr("Обход полосы","Bypass band"),false,bypass?pal.faint:col,14)){
            rememberChange(m.name());p[offset+9]=bypass?0:1;dynamicsBand=i;
        }
        R label=header.sub(24,0,header.w-76,23);
        text(label,namesRu[i],12.5f,col,Strong);
        if(hot(label))pointer();
        if(hit(label))dynamicsBand=i;
        if(button(header.end(47).left(22),nullptr,"S",solo?Active:Plain,tr("Соло","Solo"),12)){
            rememberChange(m.name());p[offset+10]=solo?0:1;dynamicsBand=i;
        }
        if(button(header.end(22),nullptr,"M",muted?Active:Plain,tr("Выключить полосу","Mute band"),12)){
            rememberChange(m.name());p[offset+9]=muted?0:2;dynamicsBand=i;
        }
        if(card.h<42)continue;
        R area=card.sub(9,31,card.w-18,card.h-36);
        if(area.h>=34){
            float bottom=area.h>=51?20.f:0.f;
            R grid=area.top(area.h-bottom);
            auto freq=[&](int k){return k<0?20.f:k>2?20000.f:p[k];};
            float a=HistoryMeter::x(freq(i-1)),b=HistoryMeter::x(freq(i));
            for(int j=0;j<39;++j){
                int bin=clamp(int((a+(b-a)*j/38)*(HistoryMeter::bins-1)),0,HistoryMeter::bins-1);
                float y=clamp((meters.b[bin]+90.f)/78,0.f,1.f);
                box(grid.sub(grid.w*j/39,grid.h*(1-y),std::max(1.f,grid.w/39-1),y*grid.h),alpha(col,selected?85:55),1);
            }
            float y=grid.y-grid.h*p[offset]/72.f;
            line(grid.x,y,grid.right(),y,col,1.35f);
            circ(grid.cx(),y,3.8f,col);
            if(bottom>0){
                text(area.foot(19).left(area.w*.53f),fmt("%.1f dB",p[offset]),11.5f,col,Mono);
                text(area.foot(19).end(area.w*.47f),fmt("%+.1f dB",display.changes[i]),11.5f,pal.text,Mono,Right);
            }
            if(hot(grid)){pointer(ImGuiMouseCursor_ResizeNS);hint(grid,tr("Потяните, чтобы изменить порог","Drag to adjust the threshold"));}
            if(hit(grid)){dynamicsBand=i;rememberChange(m.name());startDrag(2830+i,p[offset]);}
            if(active(2830+i)&&down){p[offset]=-std::round(720*grid.ny(mouse.y))*.1f;updateProject();}
            bind(grid,offset);
        }else{
            if(hit(area))dynamicsBand=i;
            text(area,fmt("%+.1f dB",display.changes[i]),12,pal.text,Mono,Center);
        }
        float length=clamp(1+toDb(display.levels[i])/72,0.f,1.f);
        box(area.foot(2).left(area.w*length),col,1);
    }
    R knobs=r.foot(h);
    float span=std::min(knobs.w/8,150.f);
    for(int i=0;i<8;++i){
        int j=bandOffset(dynamicsBand)+i;
        R part{knobs.cx()+(i-4)*span,knobs.y,span-2,h};
        knob(part,p[j],d.args[j],tint[dynamicsBand]);
        bind(part,j);
    }
}
}
