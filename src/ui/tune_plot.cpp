#include "studio.hpp"

namespace ml::ui {
void Studio::tuneGraph(R area){
    auto& s=tune;
    auto& analysis=*s.study;
    auto& m=analysis.map;
    auto& o=m.opt;
    const auto offset=o.offset();
    auto& notes=m.notes;
    box(area,pal.graph,6);
    auto grid=area.sub(57,7,area.w-67,area.h-56);
    auto envelope=area.sub(57,grid.h+10,grid.w,23);
    auto band=grid.top(grid.h+26);
    auto keys=area.sub(4,7,51,grid.h);
    auto X=[&](double t){return grid.x+float((t-s.left)/s.length)*grid.w;};
    auto time=[&](float x){return s.left+double(grid.nx(x))*s.length;};
    constexpr Id pan=115005,move=115006,head=115007,pitch=115008;
    if(hot(band)&&wheel){
        if(ctrl)s.bars=clamp(s.bars-int(std::copysign(std::ceil(std::abs(wheel)),wheel)),9,60);
        else if(shift)s.left=clamp(s.left-.1*wheel*s.length,0.,m.duration-s.length);
        else{
            double t=time(mouse.x);
            s.length=clamp(s.length*std::exp(-.2*wheel),std::min(m.duration,.36),m.duration);
            s.left=clamp(t-s.length*grid.nx(mouse.x),0.,m.duration-s.length);
        }
        wheel=0;
    }
    const float h=grid.h/s.bars;
    auto Y=[&](float key){return grid.cy()+(s.center-key)*h;};
    if(hot(keys)){
        pointer(ImGuiMouseCursor_ResizeNS);
        if(wheel){s.center=clamp(s.center+wheel,0.f,127.f);wheel=0;}
        if(hit(keys))startDrag(pitch,s.center);
        hint(keys,tr("Потяните клавиши для сдвига диапазона · Ctrl + колесо меняет высоту строк","Drag to pan pitch · Ctrl + wheel changes row height"));
    }
    if(active(pitch)&&down)s.center=clamp(drag.value+(mouse.y-drag.from.y)/h,0.f,127.f);
    if(active(pan)&&down){
        s.left=clamp(drag.value-(mouse.x-drag.from.x)*s.length/grid.w,0.,m.duration-s.length);
        s.center=clamp(s.dragPitch+(mouse.y-drag.from.y)/h,0.f,127.f);
    }
    clip({keys.x,keys.y,grid.right()-keys.x,grid.h});
    for(int key=std::max(0,int(s.center-s.bars/2-2));key<=std::min(127,int(s.center+s.bars/2+2));++key){
        auto y=Y(key);
        bool in=o.key.contains(key),root=(key%12)==o.key.root;
        bool sharp=string_view("010100101010")[key%12]=='1';
        box({keys.x,y-h*.5f,keys.w,h-.6f},root?alpha(pal.accent,54):sharp?pal.base:pal.head,1.3f);
        bool label=h>=12||(h>=9&&!sharp)||(h>=6&&key%3==0)||(h<6&&key%4==0);
        if(label)text({keys.x+4,y-8,keys.w-9,16},noteName(key),h<12?10.3f:11.2f,root?pal.accent:in?pal.text:pal.muted,Mono,Right);
        if(in&&o.key.scale>0)box({grid.x,y-h*.5f,grid.w,h},alpha(pal.mint,root?12:5));
        line(grid.x,y+h*.5f,grid.right(),y+h*.5f,alpha(root?pal.accent:pal.line,root?72:120));
    }
    unclip();
    double step=std::max(.01,step125(s.length*94/grid.w));
    for(auto time=std::ceil(s.left/step)*step;time<=s.left+s.length+1.e-7;time+=step){
        auto x=X(time);
        line(x,grid.y,x,envelope.bottom(),alpha(pal.border,145));
        text({clamp(x-41,grid.x-31,area.right()-86),area.bottom()-19,82,17},timecode(time,step<1.),11.3f,pal.muted,Mono,Center);
    }
    box(envelope,pal.head,2);
    int hover=-1;
    auto first=std::lower_bound(notes.begin(),notes.end(),s.left,[](const TuneNote& n,double t){return n.end()<=t;});
    clip(grid);
    for(auto it=first;it!=notes.end()&&it->start()<=s.left+s.length;++it){
        auto& n=*it;
        int idx=int(it-notes.begin());
        bool on=s.selected==idx;
        auto y=Y((n.bypass?n.center:n.target+o.transpose)-offset);
        R b{X(n.start())+.5f,y-h*.48f,std::max(1.5f,X(n.end())-X(n.start())-1.5f),std::max(4.f,h*.96f)};
        if(b.bottom()<grid.y||b.y>grid.bottom())continue;
        bool over=hot(grid)&&b.has(mouse);
        if(over)hover=idx;
        C c=n.bypass?pal.faint:on?pal.accent:n.manual?pal.gold:pal.blue;
        box(b,alpha(c,on?110:over?91:48),3.3f);
        outline(b,alpha(c,on?234:140),3.3f,on?1.6f:1.f);
        if(n.bypass)line(b.x,b.cy(),b.right(),b.cy(),pal.faint);
        if(on&&b.w>=18){
            box({b.x,b.y,3,b.h},c,2);
            box({b.right()-3,b.y,3,b.h},c,2);
        }
    }
    const int begin=std::max(0,int(s.left*pitchRate)-1);
    const int end=std::min(int(analysis.dots.size()),int((s.left+s.length)*pitchRate)+2);
    const int skip=std::max(1,(end-begin)/int(grid.w*2));
    V prev{},post{};
    bool had=false,used=false;
    for(int i=begin;i<end;i+=skip){
        auto& d=analysis.dots[i];
        if(d.pitch<=0||d.level<o.gate-5){had=used=false;continue;}
        float x=X((i+.5)/pitchRate);
        auto& point=analysis.curve[i];
        V a{x,Y(d.pitch-offset)},b{x,Y(d.pitch+point.shift-offset)};
        if(had&&std::abs(a.y-prev.y)<5*h)line(prev.x,prev.y,x,a.y,alpha(pal.gold,d.confidence*100>=o.certainty?215:90),1.2f);
        if(used&&point.mix>0&&std::abs(b.y-post.y)<8*h)line(post.x,post.y,x,b.y,pal.mint,1.65f);
        prev=a;post=b;had=true;used=point.mix>0;
    }
    unclip();
    clip(envelope);
    for(int i=begin;i<end;i+=skip){
        const auto& d=analysis.dots[i];
        float x=X((i+.5)/pitchRate);
        float level=clamp((d.level+64)/56,0.f,1.f)*10;
        if(level>0)line(x,envelope.cy()-level,x,envelope.cy()+level,alpha(analysis.curve[i].mix?pal.mint:pal.muted,153),clamp(float(grid.w*skip/(pitchRate*s.length)),1.f,12.f));
    }
    unclip();
    if(hot(band)){
        if(shift)pointer(ImGuiMouseCursor_ResizeAll);
        else pointer(hover>=0?ImGuiMouseCursor_ResizeNS:ImGuiMouseCursor_ResizeEW);
        if(hit(band)){
            if(shift){
                startDrag(pan,float(s.left));s.dragPitch=s.center;
            }else if(hover>=0){
                tuneSelect(hover,false);auto& n=notes[hover];
                s.head=clamp(time(mouse.x),n.start(),std::min(m.duration,n.end()));
                if(dbl){tuneRemember();n.manual=n.bypass=false;tuneUpdate();}
                else startDrag(move,n.target,"Pitch");
            }else if(dbl)tuneFit(true);
            else startDrag(head,0);
        }
        if(context(band)&&hover>=0){
            tuneSelect(hover,false);tuneRemember();notes[hover].bypass=!notes[hover].bypass;tuneUpdate();
        }
        if(hover>=0)hint(band,tr("Вверх и вниз · Alt для центов · ПКМ оставляет исходную ноту · двойной щелчок сбрасывает","Drag up or down · Alt for cents · Right-click to bypass · Double-click to reset"));
        else hint(band,tr("Колесо меняет масштаб · Shift с перетаскиванием сдвигает · щелчок ставит курсор","Wheel to zoom · Shift-drag to pan · Click to locate"));
    }
    if(active(move)&&down&&s.selected>=0){
        auto& n=notes[s.selected];
        float amount=(drag.from.y-mouse.y)/h;
        float dest=alt?drag.value+std::round(amount*12)*.01f:offset+std::round(drag.value+amount-offset);
        if(std::abs(drag.from.y-mouse.y)>1.5f&&std::abs(dest-n.target)>.0005f){
            if(drag.pending){tuneRemember();drag.pending=false;}
            n.target=clamp(dest,std::max(0.f,n.center-24),std::min(127.f,n.center+24));
            n.manual=true;n.bypass=false;tuneUpdate();
        }
    }
    if(active(head)&&(down||released)){
        s.head=clamp(time(mouse.x),0.,std::max(0.,m.duration-.001));
        if(released&&cuePlay){
            if(s.head>=s.preview.start&&s.head<s.preview.end-.001)transport.seek(s.head-s.preview.start);
            else stopCue();
        }
    }
    if(hot(band))line(mouse.x,grid.y,mouse.x,envelope.bottom(),alpha(pal.ink,90));
    auto pos=cuePlay?s.preview.start+transport.position():s.head;
    float cur=X(pos);
    if(cur>=grid.x&&cur<=grid.right()){
        line(cur,grid.y,cur,envelope.bottom(),pal.ink,1.5f);
        box({cur-3,grid.y,6,6},pal.ink,2);
    }
    if(icon({keys.x+6,envelope.y,37,22},ic::Expand,tr("Показать весь клип","Fit clip")))tuneFit(true);
    if(notes.empty()){
        R msg=grid.pad(98,0).top(49);
        msg.y=grid.cy()-24;
        box(msg,pal.head,5);
        text(msg,tr("Нет устойчивых нот. Измените порог и диапазон или выберите сольную партию.","No stable notes. Adjust threshold and range or choose a solo source."),14,pal.text,Strong,Center);
    }
}
}
