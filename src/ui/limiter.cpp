#include "studio.hpp"
#include "audio/limiting.hpp"
#include "shade.hpp"

namespace ml::ui {
namespace lim=ml::limiting;
void Studio::limiterPanel(R r,Slot& m){
    auto& p=m.p;
    const auto& d=device(m.type);
    bool ms=p[lim::MidSide]>.5f,tp=p[lim::TruePeak]>.5f;
    const bool small=r.w<752;
    auto bind=[&](R b,int i){
        if(context(b)&&i!=lim::Ahead){
            if(shift)quickMacro(m.id,i);
            else setAutomation(bus().id,{Target::Parameter,m.id,i});
        }
    };
    float x=0;
    auto take=[&](float w){auto b=r.sub(x,0,w,25);x+=w+5;return b;};
    auto presets=take(small?96:121);
    if(button(presets,ic::SlidersHorizontal,tr("Пресеты","Presets"),Fill,
        tr("Сохраняют выбранный вход и потолок","Preserves your current input and ceiling"))){
        Choices rows;
        for(int i=0;i<lim::presets;++i)rows.emplace_back(lim::name(i),[this,i]{
            if(auto* e=effect();e&&e->type==Fx::Limiter){
                rememberChange(e->name());limiting::preset(*e,i);limiterPage=0;
            }
        });
        pop(std::move(rows),presets,240);
    }
    auto item=[&](R b,int index,const char* label,const char* hint,C color){
        bool on=p[index]>.5f;
        if(button(b,nullptr,label,on?Active:Fill,hint,12.7f,on?color:pal.text)){
            rememberChange(m.name());p[index]=on?0:1;
        }
        bind(b,index);
    };
    item(take(103),lim::TruePeak,"True Peak 4×",tr("Учитывать пики между сэмплами до и после ограничения",
        "Detect inter-sample peaks before and after limiting"),pal.mint);
    item(take(58),lim::MidSide,ms?"M / S":"L / R",tr("Обработка по каналам или отдельно по центру и краям",
        "Process left and right or mid and side"),pal.accent);
    if(icon(take(28),meters.frozen?ic::Play:ic::Pause,tr("Остановить график","Freeze display"),meters.frozen))
        meters.frozen=!meters.frozen;
    auto w=std::min(123.f,(r.w-x-99)*.5f);
    auto info=take(r.w-x-w*2-10);
    int lag=lim::latency(m,doc.rate);
    auto delay=fmt(tr("%.2f мс","%.2f ms"),lag*1000./doc.rate);
    if(info.w>160)delay=string(tr("Задержка   ","Latency   "))+delay;
    text(info,delay,12.3f,pal.muted,Mono,Center);
    hint(info,fmt(tr("%d сэмплов с передискретизацией. Минимум для двух ступеней — 48 сэмплов.",
                     "%d samples including oversampling. Two stages need at least 48 samples."),lag));
    for(int j=0;j<2;++j){
        auto label=j?tr("Характер","Character"):tr("Ограничение","Limit");
        if(button(take(w),nullptr,label,limiterPage==j?Active:Fill,{},12.5f))limiterPage=j;
    }
    float h=clamp(r.h*.32f,58.f,104.f);
    auto knobs=r.foot(h);
    const int indices[][6]={{lim::Input,lim::Ceiling,lim::Ahead,lim::Hold,lim::Release,lim::Adaptive},
                            {lim::PeakLink,lim::ReleaseLink,lim::Knee,lim::Clip,lim::Lift,lim::Threshold}};
    float width=std::min(knobs.w/6,172.f);
    for(int i=0;i<6;++i){
        auto arg=indices[limiterPage][i];
        auto b=knobs.sub((knobs.w-6*width)*.5f+width*i,0,width-2,h);
        auto tint=i<2?pal.accent:i<4?pal.gold:pal.mint;
        string label;
        if(arg==lim::Ceiling)label=fmt(tp?"%.2f dBTP":"%.2f dBFS",p[arg]);
        if(arg==lim::Ahead&&doc.rate*p[arg]<48000.f)label=fmt("%.2f ms",48000.f/doc.rate);
        knob(b,p[arg],d.args[arg],tint,true,label);
        mappedIndicator(b,m,arg);bind(b,arg);
    }
    auto area=r.sub(0,32,r.w,r.h-h-39);
    if(area.h<36)return;
    auto details=area.end(small?169.f:205.f);
    auto graph=area.left(area.w-details.w-6);
    box(graph,pal.graph,6);box(details,pal.graph,6);
    auto now=meters.live.limiter;
    bool labels=graph.h>=92;
    float margin=labels?24:7;
    auto g=graph.sub(32,margin,graph.w-65,graph.h-margin-18);
    if(g.h<=4)return;
    clip(graph);
    if(labels){
        auto top=graph.pad(8,3).top(17);
        float start=0;
        auto legend=[&](const char* title,C ink){
            circ(top.x+start+6,top.cy(),2.7f,ink);
            float here=Canvas::width(title,12,Strong);
            text(top.sub(start+16,0,here+4,17),title,12,pal.muted,Strong);
            start+=here+35;
        };
        legend(tr("Вход","Input"),pal.accent);legend(tr("Выход","Output"),pal.mint);
        legend(tr("Ослабление","Reduction"),pal.gold);
        if(top.w-start>106)text(top.end(top.w-start),fmt("GR  −%.1f dB",meters.live.gr),12.5f,pal.gold,Mono,Right);
    }
    constexpr int n=256;
    static_assert(n==int(std::tuple_size_v<decltype(meters.levels)>));
    auto& history=meters.levels;
    auto get=[&](int i)->const HistoryMeter::Detector&{
        return history[(meters.nextLevel+clamp(i,0,n-1))%n];
    };
    float offset=float(meters.collect)/std::max(1,meters.rate);
    if(transport.playing()&&!meters.frozen)offset=std::min(1.f,offset+float(std::max(0.,clock-meters.detectorTime)*40));
    auto coord=[&](int i){return g.x+g.w*(i+1-offset)/(n-1);};
    auto dbY=[&](float db){return g.y+g.h*clamp((12-db)/60,0.f,1.f);};
    for(int i=0;i<=5;++i){
        float db=12.f-12*i,y=dbY(db);
        auto c=i==1?pal.border:alpha(pal.border,87);
        line(g.x,y,g.right(),y,c);
        if(i==1||i==5||g.h>=109||(i==3&&g.h>53))
            text({g.x-30,y-8,25,16},fmt("%+.0f",db),11,pal.faint,Mono,Right);
    }
    for(int gr:{0,6,12,18,24}){
        float y=g.y+g.h*gr/24;
        if(g.h>90||gr%12==0)text({g.right()+5,y-8,27,16},fmt("%d",gr),11,alpha(pal.gold,173),Mono);
    }
    for(int seconds=0;seconds<=6;++seconds){
        float x=g.right()-seconds*g.w/6.4f;
        line(x,g.y,x,g.bottom(),alpha(pal.border,76));
        text({x-23,g.bottom()+1,46,16},seconds?fmt("−%d",seconds):"0 s",11,pal.faint,Mono,Center);
    }
    clip(g);
    std::array<V,n> pre,post,change;
    for(int i=0;i<n;++i){
        auto& sample=get(i);
        float x=coord(i);
        pre[i]={x,dbY(toDb(sample.limiter.driven))};
        post[i]={x,dbY(toDb(sample.post))};
        change[i]={x,g.y+g.h*clamp(sample.gr/24.f,0.f,1.f)};
    }
    shade(dl,pre.data(),n,g.bottom(),alpha(pal.accent,80),alpha(pal.accent,6));
    dl->AddPolyline(pre.data(),n,alpha(pal.accent,215),0,1.3f);
    shade(dl,post.data(),n,g.bottom(),alpha(pal.mint,89),alpha(pal.mint,4));
    dl->AddPolyline(post.data(),n,pal.mint,0,1.6f);
    shade(dl,change.data(),n,g.y,alpha(pal.gold,89),alpha(pal.gold,23));
    dl->AddPolyline(change.data(),n,pal.gold,0,1.8f);
    float lineY=dbY(p[lim::Ceiling]);
    for(float x=g.x;x<g.right();x+=8)line(x,lineY,x+4,lineY,alpha(pal.ink,103));
    if(hot(g)){
        int i=clamp(int(g.nx(mouse.x)*(n-1)+offset),0,n-1);
        auto& point=get(i);now=point.limiter;
        line(mouse.x,g.y,mouse.x,g.bottom(),alpha(pal.ink,176));
        circ(mouse.x,change[i].y,2.7f,pal.gold);circ(mouse.x,post[i].y,2.7f,pal.mint);
        auto label=fmt("−%.2f s   %s   →   %s dB    GR −%.2f",(n-1-i)*.025,level(toDb(now.driven)).c_str(),
                       level(toDb(point.post)).c_str(),point.gr);
        float tw=std::min(g.w-4,Canvas::width(label,11.9f,Mono)+14);
        R tip{clamp(mouse.x-tw*.5f,g.x+2,g.right()-tw-2),mouse.y<g.cy()?g.bottom()-23:g.y+2,tw,21};
        box(tip,pal.base,4);outline(tip,pal.border,4);text(tip,label,11.9f,pal.text,Mono,Center);
    }
    unclip();unclip();
    auto side=details.pad(small?9:12,5);
    float row=clamp((side.h-(side.h>103?22:0))/4.f,14.f,32.f);
    auto heading=side.top(row);
    text(heading.left(66),tr("Пик","Peak"),12.6f,pal.muted,Strong);
    auto result=toDb(now.output);
    text(heading.end(side.w-44),level(result)+" dBTP",13.1f,result>p[lim::Ceiling]+.015f?pal.red:pal.mint,Mono,Right);
    auto bar=[&](int i,const char* label,float strength,C tint){
        auto a=side.sub(0,row*i,side.w,row);
        text(a.left(i==3?55:22),label,12.3f,pal.text,Strong);
        float w=i==3?59:21;
        auto strip=a.sub(w,(a.h-5)*.5f,a.w-w-55,5);
        box(strip,pal.control,2.5f);
        if(strength>0)box(strip.left(strip.w*clamp(strength/12.f,0.f,1.f)),tint,2.5f);
        text(a.end(54),fmt("−%.2f",strength),12.3f,tint,Mono,Right);
    };
    if(side.h>58){
        bar(1,ms?"M":"L",now.changeL,pal.gold);
        bar(2,ms?"S":"R",now.changeR,pal.gold);
        bar(3,tr("Защита","Guard"),now.guard,pal.accent);
    }
    if(side.h>103){
        auto bottom=side.foot(20);
        text(bottom.left(side.w*.56f),fmt("Clip −%.1f",now.clip),11.7f,pal.muted,Mono);
        text(bottom.end(side.w*.44f),fmt("↑ +%.1f",now.lift),11.7f,pal.mint,Mono,Right);
    }
    if(side.h>202){
        auto link=side.sub(0,row*4+10,side.w,46);
        auto title=fmt(tr("Связь   %.0f %%","Link   %.0f %%"),now.link*100);
        text(link.top(21),title,13,pal.muted,Strong);box(link.foot(4),pal.control,2);
        box(link.foot(4).left(now.link*link.w),pal.mint,2);
    }
    hint(details,tr("Уменьшение усиления в дБ. Вторая ступень следит за пиками в собранном стереосигнале.",
        "Gain reduction in dB. The guard checks peaks after recombining the stereo output."));
}
}
