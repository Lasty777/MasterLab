#include "studio.hpp"
namespace ml::ui {
void Studio::replayGraph(R r){
    auto& d=recall;
    auto& src=*d.clip.src;
    auto& parts=d.index->parts;
    double length=d.clip.duration;
    box(r,pal.graph,7);
    auto b=r.pad(12,0).sub(0,39,r.w-24,r.h-76);
    constexpr Id sel=99281,pan=99282;
    auto screen=[&](double t){return b.x+b.w*float((t-d.left)/d.span);};
    auto value=[&](float x){
        double t=clamp(d.left+(x-b.x)/b.w*d.span,0.,length);
        if(!d.snap||alt)return t;
        // Prefer a nearby sign change in the louder channel. Use the other
        // channel's amplitude to break ties on stereo material.
        auto target=frames(t,src.rate);
        if(target<=0||target>=src.count)return t;
        auto at=src[target];
        bool left=std::abs(at.l)>=std::abs(at.r);
        auto ch=[&](int64_t n){auto v=src[n];return left?v.l:v.r;};
        int span=clamp(int(7*d.span*src.rate/b.w),2,src.rate/100);
        int64_t best=target;
        float score=1.e10f;
        for(auto n=std::max<int64_t>(1,target-span);n<=std::min<int64_t>(src.count-1,target+span);++n){
            if(ch(n-1)*ch(n)>0)continue;
            float cost=std::abs(n-target)/float(span)+src[n].peak()*.6f;
            if(cost<score){score=cost;best=n;}
        }
        return double(best)/src.rate;
    };
    float a=screen(d.a),z=screen(d.b);
    if(hot(b)){
        if(wheel){
            if(shift)d.left=clamp(d.left-wheel*d.span*.15,0.,length-d.span);
            else{
                auto next=clamp(d.span*std::exp(-.235*wheel),std::min(length,.007),length);
                d.left=clamp(d.left+(d.span-next)*b.nx(mouse.x),0.,length-next);d.span=next;
            }
            wheel=0;
        }
        float distA=std::abs(a-mouse.x),distB=std::abs(z-mouse.x);
        int edge=std::min(distA,distB)<9?(distA<distB?1:2):0;
        pointer(edge?ImGuiMouseCursor_ResizeEW:ImGuiMouseCursor_TextInput);
        if(dbl){
            auto i=d.index->locate(frames(value(mouse.x),src.rate));
            if(i>=0)replayRange(double(parts[i].first)/src.rate,i+1<int(parts.size())?double(parts[i+1].first)/src.rate:length);
        }else if(pressed&&!drag.key){
            stopCue();
            d.edge=edge;
            d.anchor=edge==1?d.b:edge==2?d.a:value(mouse.x);
            startDrag(sel,0);
        }
        if(context(b))replayRange(0,length,true);
    }
    if(active(sel)&&down){
        if(mouse.x<b.x||mouse.x>b.right())
            d.left=clamp(d.left+(mouse.x<b.x?-1.:1.)*dt*d.span*.68,0.,length-d.span);
        if(d.edge||std::abs(mouse.x-drag.from.x)>=2){
            auto t=value(mouse.x);
            double minimum=std::min(.001,length);
            if(std::abs(t-d.anchor)<minimum)t=d.anchor+((d.anchor+minimum<=length)?minimum:-minimum);
            d.a=clamp(std::min(d.anchor,t),0.,length-minimum);
            d.b=clamp(std::max(d.anchor,t),d.a+minimum,length);
            pointer(ImGuiMouseCursor_ResizeEW);
        }
    }
    auto rail=r.pad(12,0).foot(15).shift(0,-6);
    if(hot(rail)){
        pointer(ImGuiMouseCursor_Hand);
        if(pressed&&!drag.key){
            d.left=clamp(double(rail.nx(mouse.x))*length-d.span*.5,0.,length-d.span);
            startDrag(pan,float(d.left));
        }
    }
    if(active(pan)&&down){
        d.left=clamp(drag.value+double(mouse.x-drag.from.x)*length/rail.w,0.,length-d.span);
        pointer(ImGuiMouseCursor_ResizeEW);
    }
    auto trough=rail.top(5).shift(0,5);
    box(trough,pal.control,3);
    box({trough.x+float(d.left/length)*trough.w,trough.y,std::max(3.f,float(d.span/length)*trough.w),5},hot(rail)?pal.ink:pal.muted,3);
    double step=.0005;
    for(double interval:{.0005,.001,.002,.005,.01,.02,.05,.1,.2,.5,1.,2.,5.,10.,15.,20.,30.}){
        step=interval;if(d.span/step<b.w/96)break;
    }
    clip(r.pad(2,0));
    for(double t=std::ceil(d.left/step)*step;t<d.left+d.span+step*.0002;t+=step){
        float x=screen(t);
        line(x,b.y-7,x,b.bottom(),alpha(pal.ink,31));
        if(x<b.right()-59)text({x,r.y+4,85,23},step<.01?fmt("%.4f s",t):timecode(t),11.7f,pal.muted,Mono);
    }
    unclip();
    a=screen(d.a);z=screen(d.b);
    clip(b);
    Clip view=d.clip;view.offset=d.left;view.duration=d.span;
    box({a,b.y,z-a,b.h},alpha(pal.accent,28));
    waveform(b,view,blend(pal.graph,pal.blue,.59f),true);
    if(z>b.x&&a<b.right()){
        auto first=std::max(a,b.x),last=std::min(z,b.right());
        if(last>first){
            clip({first,b.y,last-first,b.h});
            waveform(b,view,pal.mint,true);
            unclip();
        }
    }
    float previous=b.x-100;
    for(int i=0;i<int(parts.size());++i){
        auto x=screen(double(parts[i].first)/src.rate);
        if(x<b.x-1||x>b.right()||x-previous<4)continue;
        if(i>0)for(float y=b.y+22;y<b.bottom();y+=6)line(x,y,x,y+3,alpha(pal.gold,150));
        if(x-previous>87){
            auto label=parts[i].keys?tr("Клавиши","Keys"):fmt(tr("Проход %d","Pass %d"),i+1);
            auto tag=R{x+4,b.y+1,width(label,11.9f,Strong)+10,19};
            box(tag,alpha(pal.graph,228),3);
            text(tag,label,11.9f,pal.gold,Strong,Center);
        }
        previous=x;
    }
    if(cuePlay){
        float head=screen(clamp(d.a+transport.position(),d.a,d.b));
        line(head,b.y,head,b.bottom(),pal.ink,1.8f);
    }else if(hot(b))line(mouse.x,b.y,mouse.x,b.bottom(),alpha(pal.ink,175));
    unclip();
    for(float x:{a,z})if(x>=b.x-.5f&&x<=b.right()+.5f){
        line(x,b.y-6,x,b.bottom()+3,pal.accent,1.5f);
        box({x-4,b.y-8,8,15},pal.accent,2);
        box({x-4,b.bottom()-6,8,11},pal.accent,2);
    }
    hint(b,tr("Протяните по волне, чтобы выделить. Двойной щелчок — один проход. Правая кнопка — всё. Колесо — масштаб, Shift — сдвиг.",
        "Drag to select. Double-click one pass or right-click for all. Scroll to zoom, Shift + wheel to pan."));
}
}
