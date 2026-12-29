#include "canvas.hpp"

namespace ml::ui {
bool Canvas::startDrag(Id id,float original,string_view name) {
    if(!live||!pressed)return false;
    drag={id,original,original,mouse,!name.empty()};
    return true;
}
bool Canvas::modify(R r,float& value,const Param& p,bool save,Id id,bool precise){
    if(!id)id=controlId(r);
    const bool hover=hot(r);
    if(hover){
        pointer(ImGuiMouseCursor_ResizeNS);
        if(pressed&&ctrl&&precise&&exact){
            exact(p.title.get(),reading(value),[this,&value,save,p](float v){
                if(save&&touch)touch(tr("Параметр","Parameter"));
                value=p.actual(p.normalized(v));
                if(save&&changed)changed();
            });
            return false;
        }
        if(pressed)startDrag(id,p.normalized(reading(value)),p.title.get());
    }
    const bool held=live&&active(id)&&down;
    if(!held&&(!hover||wheel==0))return false;
    bool reset=hover&&dbl;
    const bool scroll=hover&&!held&&wheel!=0;
    float start=reading(value);
    float t=p.normalized(start);
    if(reset)t=p.normalized(p.initial);
    else if(held){
        if(pressed)return false;
        pointer(ImGuiMouseCursor_ResizeNS);
        auto d=ImGui::GetIO().MouseDelta;
        drag.current=clamp(drag.current+(d.x-d.y)*(shift?.00055f:.0055f),0.f,1.f);
        t=drag.current;
    }else if(p.step>0&&!p.log&&(shift||(p.max-p.min)/p.step<120))
        t=p.normalized(start+p.step*wheel);
    else t+=wheel*(shift?.002f:.015f);
    float v=reset?p.initial:p.actual(t);
    if(v==value)return false;
    if(save&&touch&&((held&&drag.pending)||(scroll&&(id!=wheelId||clock-wheelAt>.45))))touch(p.title.get());
    if(held)drag.pending=false;
    if(scroll){wheelId=id;wheelAt=clock;wheel=0;}
    value=v;
    if(save&&changed)changed();
    return true;
}
bool Canvas::field(R r,float& v,const Param& p,bool save,string_view tip,C tint,bool precise){
    const bool editing=modify(r,v,p,save,0,precise);
    hint(r,tip.empty()?p.title.get():tip);
    box(r,hot(r)?pal.hot:pal.graph,4);
    C color=tint?tint:pal.text;
    auto shown=reading(v);
    text(r.pad(2,0),p.value(shown),13,color,Mono,Center);
    if(liveValues.contains(&v))circ(r.x+4,r.cy(),2,pal.gold);
    if(hot(r)||active(controlId(r)))box(r.foot(2).left(r.w*p.normalized(shown)),tint?tint:pal.accent,2);
    return editing;
}
bool Canvas::knob(R r,float& value,const Param& p,C color,bool save,string_view custom,bool precise){
    if(p.step==1&&p.max==1&&p.min==0){
        text(r.top(18),p.title.get(),12,pal.muted,Strong,Center);
        bool on=reading(value)>=.5f;
        R b{r.cx()-19,r.cy()-10,38,20};
        box(b,on?color:pal.border,10);
        circ(on?b.right()-10:b.x+10,b.cy(),7,on?pal.graph:pal.text);
        text(r.foot(18),on?tr("Вкл","On"):tr("Выкл","Off"),13,on?color:pal.text,Strong,Center);
        if(hot(r))pointer();
        if(hit(r)){
            if(save&&touch)touch(p.title.get());
            value=on?0:1;
            if(save&&changed)changed();
            return true;
        }
        return false;
    }
    bool edited=modify(r,value,p,save,0,precise);
    bool focus=hot(r)||active(controlId(r));
    hint(r,precise?tr("Вверх или вниз · Shift — точнее · Ctrl + щелчок — ввести число · Двойной щелчок — сброс","Drag up or down · Shift for fine adjustment · Ctrl-click to type · Double-click to reset"):tr("Потяните вверх или вниз · Shift — точнее · Двойной щелчок — сброс","Drag up or down · Shift for fine adjustment · Double-click to reset"));
    float t=p.normalized(reading(value)),rad=clamp(std::min(r.h*.5f-21,r.w*.5f-6),7.f,28.f);
    float x=std::round(r.cx()),y=std::round(r.cy()+1);
    const float a=pi*.75f,b=pi*2.25f,v=std::lerp(a,b,t),z=p.min<0&&p.max>0?std::lerp(a,b,p.normalized(0)):a;
    auto arc=[&](float lo,float hi,C c,float w){
        if(hi-lo<.001)return;
        dl->PathArcTo({x,y},rad,lo,hi,32);dl->PathStroke(c,0,w);
    };
    text(r.top(18),p.title.get(),12.5f,focus?pal.ink:pal.muted,Strong,Center);
    circ(x,y+1,rad-2,pal.base);
    circ(x,y,rad-3,focus?pal.hot:pal.control);
    arc(a,b,pal.border,2.4f);
    arc(std::min(v,z),std::max(v,z),color,2.6f);
    float dx=std::cos(v),dy=std::sin(v);
    line(x+dx*rad*.28f,y+dy*rad*.28f,x+dx*(rad-4),y+dy*(rad-4),pal.ink,1.8f);
    text(r.foot(19),custom.empty()?p.value(reading(value)):custom,13,focus?color:pal.ink,Mono,Center);
    return edited;
}
bool Canvas::fader(R r,float& value,const Param& p,C tint,bool vertical,bool save,bool precise){
    auto id=controlId(r);
    bool change=false;
    if(hot(r))pointer(vertical?ImGuiMouseCursor_ResizeNS:ImGuiMouseCursor_ResizeEW);
    if(hit(r)&&!ctrl&&!dbl)startDrag(id,p.normalized(reading(value)),p.title.get());
    if(hot(r)&&(wheel||ctrl||dbl)&&(!active(id)||dbl))change=modify(r,value,p,save,id,precise);
    else if(active(id)&&live&&down){
        float v=p.actual(vertical?1-r.ny(mouse.y):r.nx(mouse.x));
        if(v!=value){
            if(drag.pending&&save&&touch)touch(p.title.get());
            drag.pending=false;value=v;change=true;
            if(save&&changed)changed();
        }
    }
    float t=p.normalized(reading(value)),z=p.min<0&&p.max>0?p.normalized(0.f):0.f;
    float a=std::min(t,z),b=std::max(t,z);
    if(vertical){
        float x=std::round(r.cx()),y=std::round(r.bottom()-r.h*t);
        box({x-2,r.y,4,r.h},pal.base,2);
        box({x-2,r.bottom()-r.h*b,4,r.h*(b-a)},tint,2);
        box({x-10,y-5,20,10},pal.base,3);
        box({x-9,y-4,18,8},hot(r)||active(id)?tint:pal.text,2);
        line(x-7,y,x+7,y,pal.graph);
    }else{
        float x=r.x+r.w*t,y=std::round(r.cy());
        box({r.x,y-2,r.w,4},pal.border,2);
        box({r.x+r.w*a,y-2,r.w*(b-a),4},tint,2);
        circ(x,y,5,pal.base);circ(x,y,4,hot(r)||active(id)?pal.ink:tint);
    }
    return change;
}
bool Canvas::scroll(R r,int& offset,int total,int visible,int speed){
    int prev=offset;
    if(hot(r)&&wheel&&!drag.key){
        int n=int(std::round(wheel*speed));if(!n)n=wheel>0?1:-1;
        offset-=n;wheel=0;
    }
    offset=clamp(offset,0,std::max(0,total-visible));return prev!=offset;
}
void Canvas::scrollbar(R r,int& offset,int total,int visible,bool horizontal){
    if(total<=visible||visible<=0)return;
    Id id=controlId(r);
    float l=horizontal?r.w:r.h,w=std::max(l*visible/total,14.f),p=(l-w)*offset/(total-visible);
    R b=horizontal?r.left(w).shift(p):r.top(w).shift(0,p);
    if(hit(r)){
        if(!b.has(mouse))offset=int((horizontal?r.nx(mouse.x):r.ny(mouse.y))*(total-visible));
        startDrag(id,float(offset));
    }
    if(active(id)&&down){
        float d=horizontal?mouse.x-drag.from.x:mouse.y-drag.from.y;
        offset=clamp(int(std::round(drag.value+d*(total-visible)/std::max(1.f,l-w))),0,total-visible);
    }
    box(b,hot(r)||active(id)?pal.muted:pal.border,3);
}
}
