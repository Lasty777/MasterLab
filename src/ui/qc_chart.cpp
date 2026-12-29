#include "studio.hpp"
#include "shade.hpp"

namespace ml::ui {
void Studio::qcChart(R area){
    auto& q=qc;
    auto& data=report.history;
    box(area,pal.graph,6);
    auto top=area.top(30).pad(11,0);
    auto flag=[&](int i,const char* text,C color,bool& value){
        auto r=top.sub(i*92.f,4,87,23);
        if(button(r,nullptr,text,value?Active:Plain,{},12,value?color:pal.faint))value=!value;
    };
    flag(0,"LUFS-M",pal.accent,q.showM);
    flag(1,"LUFS-S",pal.mint,q.showS);
    flag(2,"dBTP",pal.gold,q.showPeak);
    if(data.empty()||q.span<=0)return;
    const auto duration=report.wet.seconds;
    auto fit=[&]{q.left=0;q.span=duration;};
    if(icon(top.end(25),ic::RotateCcw,tr("Показать весь файл","Fit full file")))fit();
    double gain=duration/q.span;
    text(top.end(105).left(72),fmt("%.1f×",gain),12,pal.muted,Mono,Right);
    auto readout=top.sub(289,0,top.w-400,top.h);
    auto g=area.sub(41,36,area.w-63,area.h-61);
    auto x=[&](double t){return g.x+g.w*float((t-q.left)/q.span);};
    auto at=[&](float x){return q.left+g.nx(x)*q.span;};
    auto y=[&](float v){return g.y+g.h*clamp((3-v)/57.f,0.f,1.f);};
    constexpr Id select=94094,move=94095;
    if(hot(g)){
        pointer(shift?ImGuiMouseCursor_ResizeAll:ImGuiMouseCursor_ResizeEW);
        if(wheel){
            auto t=at(mouse.x);
            q.span=clamp(q.span*std::exp(-wheel*.22),std::min(duration,1.),duration);
            q.left=clamp(t-g.nx(mouse.x)*q.span,0.,duration-q.span);wheel=0;
        }
        if(hit(g)){
            if(dbl)fit();
            else if(shift)startDrag(move,float(q.left));
            else{q.anchor=at(mouse.x);startDrag(select,0);}
        }
    }
    if(active(move)&&down)q.left=clamp(drag.value-(mouse.x-drag.from.x)*q.span/g.w,0.,duration-q.span);
    if(active(select)&&(down||released)){
        auto t=at(mouse.x);
        q.selected=-1;
        if(std::abs(mouse.x-drag.from.x)>3&&std::abs(t-q.anchor)>.05){
            q.from=std::min(t,q.anchor);q.to=std::max(t,q.anchor);q.focus=q.from;
        }else qcFocus(t);
        if(released&&cuePlay){qcPlay();if(cuePlay)transport.seek(q.from);}
    }
    double position=cuePlay?transport.position():q.focus;
    double query=hot(g)?at(mouse.x):position;
    auto bin=[&](double t)->const HistoryPoint&{return data[std::min(size_t(std::max(0.,t)*10),data.size()-1)];};
    auto& v=bin(query);
    auto label=timecode(query)+"    M "+level(v.momentary)+"    S "+level(v.shortTerm)+"    TP "+level(v.peak)+fmt("    L/R %+.2f",v.correlation);
    text(readout,label,12.3f,pal.text,Mono,Left);
    for(float level:{0,-6,-12,-18,-24,-30,-36,-42,-48}){
        if(g.h<155&&std::fmod(level,12)!=0)continue;
        float pos=y(level);
        line(g.x,pos,g.right(),pos,pal.line);
        text({area.x+3,pos-8,31,16},fmt("%.0f",level),11.5f,pal.muted,Mono,Right);
    }
    auto step=std::max(.1,step125(q.span*110./g.w));
    for(double t=std::ceil(q.left/step)*step;t<=q.left+q.span+1.e-8;t+=step){
        float xx=x(t);
        line(xx,g.y,xx,g.bottom(),alpha(pal.line,164));
        text({clamp(xx-43,area.x,area.right()-86),g.bottom()+4,86,17},timecode(t,step<1.),11.5f,pal.muted,Mono,Center);
    }
    clip(g.inset(-1));
    float goal=y(scanIsExport?exportTarget:doc.target);
    for(float j=g.x;j<g.right();j+=7)line(j,goal,j+3,goal,alpha(pal.ink,110));
    float cap=y(q.rules.ceiling);
    line(g.x,cap,g.right(),cap,alpha(pal.red,102));
    auto left=x(q.from),right=x(q.to);
    box({left,g.y,right-left,g.h},alpha(pal.accent,33));
    int n=clamp(int(q.span*10)+2,2,std::min(int(g.w),1024));
    if(q.cacheFrom!=q.left||q.cacheSpan!=q.span||int(q.cache.size())!=n){
        q.cacheFrom=q.left;q.cacheSpan=q.span;
        q.cache.assign(n,QCView::Bin{});
        for(int i=0;i<n;++i){
            auto t=q.left+q.span*i/n;
            int first=clamp(int(t*10),0,int(data.size())-1);
            int next=clamp(int((t+q.span/n)*10),first+1,int(data.size()));
            auto& bin=q.cache[i];
            for(int j=first;j<next;++j){
                bin.m=std::max(bin.m,data[j].momentary);
                bin.s=std::max(bin.s,data[j].shortTerm);
                bin.p=std::max(bin.p,data[j].peak);
            }
        }
    }
    auto curve=[&](auto field,C color,float w,bool fill){
        std::array<V,1024> points;
        for(int i=0;i<n;++i){
            auto p=q.cache[i].*field;
            points[i]={g.x+i*g.w/(n-1),y(p)};
        }
        if(fill)shade(dl,points.data(),n,g.bottom(),alpha(color,59),alpha(color,1));
        dl->AddPolyline(points.data(),n,color,0,w);
    };
    if(q.showPeak){
        curve(&QCView::Bin::p,alpha(pal.gold,217),1.25f,false);
        for(int i=0;i<n;++i)if(q.cache[i].p>q.rules.ceiling+.01f){
            auto xx=g.x+i*g.w/(n-1);line(xx,cap,xx,y(q.cache[i].p),pal.red,2);
        }
    }
    if(q.showM)curve(&QCView::Bin::m,pal.accent,1.6f,true);
    if(q.showS)curve(&QCView::Bin::s,pal.mint,1.9f,true);
    for(auto edge:{left,right})line(edge,g.y,edge,g.bottom(),alpha(pal.accent,170),1.5f);
    if(hot(g))line(mouse.x,g.y,mouse.x,g.bottom(),pal.muted);
    line(x(position),g.y,x(position),g.bottom(),pal.ink,1.6f);
    if(!cuePlay&&q.showPeak)circ(x(position),y(bin(position).peak),3.1f,pal.ink);
    unclip();
}
}
