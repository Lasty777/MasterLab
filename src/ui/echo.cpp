#include "studio.hpp"
#include "audio/space.hpp"
namespace ml::ui {
void Studio::echoPanel(R r,Slot& m){
    auto& p=m.p;
    auto& d=device(m.type);
    bool link=p[15]>=.5f;
    auto pair=[&](R part,int j){
        auto tint=j?pal.mint:pal.accent;
        text(part.left(20),j?"R":"L",13,tint,Bold,Center);
        auto pick=part.sub(22,0,part.w-121,part.h);
        auto time=part.end(94);
        bool readOnly=link&&j;
        int n=readOnly?0:j;
        int index=clamp(int(p[n]),0,divisionCount-1);
        auto label=index?divisionName(index):tr("Время","Time");
        if(readOnly)text(pick,label,13,pal.muted,Strong,Center);
        else if(select(pick,label,tr("Деление такта · T — триоль · D — с точкой","Tempo division · T = triplet · D = dotted"),tint)){
            Choices rows;
            for(int i=0;i<divisionCount;++i){
                auto name=i?divisionName(i):tr("Миллисекунды","Milliseconds");
                auto ms=i?fmt("%.1f ms",delayMilliseconds(float(i),0,doc.tempoAt(cursor))):"";
                rows.emplace_back(name,[this,id=m.id,n,i]{
                    if(auto* f=findSlot(bus().fx,id)){
                        rememberChange(f->name());f->p[n]=float(i);
                    }
                },nullptr,ms,i==index);
            }
            pop(std::move(rows),pick,219);
        }
        if(index||readOnly){
            box(time,pal.graph,4);
            text(time,d.args[n+2].value(delayMilliseconds(p[n],p[n+2],doc.tempoAt(cursor))),12.8f,readOnly?pal.muted:tint,Mono,Center);
            if(!readOnly)hint(time,tr("Для свободной задержки выберите «Миллисекунды»","Choose Milliseconds to set a free delay time"));
        }else{
            field(time,p[n+2],d.args[n+2],true,{},tint);
            spaceMenu(time,m,n+2);
        }
        if(!readOnly)spaceMenu(pick,m,n);
    };
    float h=clamp(.355f*r.h,65.f,106.f);
    auto top=r.top(28);
    float span=std::min(242.f,(r.w-52)*.5f);
    pair(top.left(span),0);
    pair(top.sub(span+44,0,span,top.h),1);
    auto sync=top.sub(span+6,0,32,28);
    if(button(sync,link?ic::Link2:ic::Link2Off,{},link?Active:Fill,tr("Связать время в обоих каналах","Link the delay time for both channels"),15)){
        rememberChange(m.name());p[15]=link?0:1;
    }
    spaceMenu(sync,m,15);
    if(r.w>735){
        auto tail=top.end(top.w-2*span-60);
        text(tail,fmt("%.2f BPM",doc.tempoAt(cursor)),13,pal.muted,Mono,Right);
    }
    auto graph=r.sub(0,35,r.w,r.h-h-43);
    box(graph,pal.graph,5);
    float msL=delayMilliseconds(p[0],p[2],doc.tempoAt(cursor)),msR=link?msL:delayMilliseconds(p[1],p[3],doc.tempoAt(cursor));
    float beat=60000.f/float(doc.tempoAt(cursor));
    float duration=std::max(msL,msR)*4.65f;
    float tick=beat;
    while(duration/tick>12)tick*=2;
    while(duration/tick<4)tick*=.5f;
    auto tabs=graph.end(124).pad(8,3);
    auto& color=spaceView.color;
    float y=tabs.cy();
    if(button({tabs.x,y-28,tabs.w,26},nullptr,tr("Повторы","Delay"),color?Plain:Active,{},12.5f))color=false;
    if(button({tabs.x,y+2,tabs.w,26},nullptr,tr("Окраска","Color"),color?Active:Plain,{},12.5f))color=true;
    box({tabs.x-8,graph.y+8,1,graph.h-16},pal.border);
    auto g=graph.sub(23,5,graph.w-161,graph.h-10);
    text(graph.left(22).top(graph.h*.5f),"L",12,pal.accent,Bold,Center);
    text(graph.left(22).foot(graph.h*.5f),"R",12,pal.mint,Bold,Center);
    auto x=[&](float ms){return g.x+g.w*ms/duration;};
    for(float ms=0;ms<=duration;ms+=tick){
        line(x(ms),g.y,x(ms),g.bottom(),pal.line);
        if(g.h>98&&ms>0&&x(ms)+27<g.right())
            text({x(ms)-26,g.bottom()-15,52,16},fmt("%.2f",.001*ms),11,pal.faint,Mono,Center);
    }
    float center=g.cy();
    line(g.x,center,g.right(),center,pal.border);
    auto stem=[&](bool right,float at,float level){
        if(at>=duration||level<.004f)return;
        float px=x(at),dy=std::max(2.f,std::sqrt(level)*(g.h*.42f-(g.h>98?11:0)))*(right?1.f:-1.f);
        C tint=right?pal.mint:pal.accent;
        float broad=clamp(p[10]*g.w/duration,1.8f,10.f);
        box({px-broad,std::min(center,center+dy),2*broad,std::abs(dy)},alpha(tint,64),1);
        line(px,center,px,center+dy,tint,2);
        circ(px,center+dy,2.4f,tint);
    };
    // A row of Pascal-like stereo feedback paths. All paths with the
    // same number of left and right repeats arrive at the same instant.
    std::array<Frame,18> repeats{};repeats[1].l=repeats[0].r=1;
    auto cross=p[5]*.01f,feedback=p[4]*.01f;
    clip(g);
    for(int row=1;row<=16;++row){
        std::array<Frame,18> next{};
        for(int i=0;i<=row;++i){
            auto v=repeats[i];
            float at=i*msL+(row-i)*msR;
            stem(false,at,v.l);stem(true,at,v.r);
            next[i+1].l+=feedback*std::lerp(v.l,v.r,cross);
            next[i].r+=feedback*std::lerp(v.r,v.l,cross);
        }
        repeats=next;
    }
    unclip();
    if(hot(g))hint(g,fmt("%.1f ms    ·    %.2f BPM",g.nx(mouse.x)*duration,doc.tempoAt(cursor)));
    spaceKnobs(r.foot(h),m,color?9:4,color?6:5);
}
}
