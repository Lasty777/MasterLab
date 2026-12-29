#include "studio.hpp"

namespace ml::ui {
void Studio::imageWave(R rect){
    auto& d=imaging;
    const auto& samples=d.analysis;
    box(rect,pal.graph,7);
    auto b=rect.pad(13,10);
    auto bar=b.top(26);
    text(bar.left(bar.w-300),tr("ОСЦИЛЛОГРАФ","OSCILLOSCOPE"),12.6f,pal.text,Strong);
    const int scales[]={2,5,10,20,50,100,200,400};
    auto time=bar.end(279).left(87);
    auto name=[&](int n){return fmt(tr("%d мс","%d ms"),scales[n]);};
    if(select(time,name(d.time),tr("Длина видимого участка","Visible waveform length"))){
        vector<string> values;for(int i=0;i<8;++i)values.push_back(name(i));
        options(time,values,d.time,[this](int v){imaging.time=v;});
    }
    if(button(bar.end(184).left(75),nullptr,d.ms?"M / S":"L / R",d.ms?Active:Fill,
        tr("Переключить каналы осциллографа","Switch oscilloscope channels")))d.ms=!d.ms;
    if(button(bar.end(102),ic::ScanLine,tr("Триггер","Trigger"),d.sync?Active:Fill,
        tr("По восходящему пересечению нуля левого канала или Mid","Anchor to a positive zero crossing of Left or Mid")))d.sync=!d.sync;
    auto graph=b.sub(22,34,b.w-27,b.h-38);
    if(hot(graph)&&wheel){d.time=clamp(d.time+(wheel>0?-1:1),0,7);wheel=0;}
    int n=std::max(2,int(std::round(scales[d.time]*samples.rate()*.001)));
    int start=d.sync?samples.trigger(n,d.ms):n-1;
    auto get=[&](int i){return StereoMeter::components(samples.sample(start-i),d.ms);};
    for(int k=0;k<=10;++k){
        float x=graph.x+graph.w*k/10;
        line(x,graph.y,x,graph.bottom(),k==5?pal.border:pal.line);
    }
    auto top=graph.top(graph.h*.5f-3),bottom=graph.foot(graph.h*.5f-3);
    float gain=d.autoGain?.95f/std::max(.001f,d.peak):toGain(d.gain);
    for(int channel=0;channel<2;++channel){
        auto r=channel?bottom:top;
        C c=channel?pal.accent:pal.mint;
        text({b.x,r.cy()-10,17,20},channel?(d.ms?"S":"R"):(d.ms?"M":"L"),12.3f,c,Strong);
        line(r.x,r.cy(),r.right(),r.cy(),pal.border);
        if(!samples.available())continue;
        int w=std::max(2,int(r.w));
        auto level=[&](int i){auto a=get(i);return channel?a.r:a.l;};
        auto y=[&](float v){return r.cy()-r.h*.5f*clamp(v*gain,-1.f,1.f);};
        clip(r);
        int count=std::min(n,w);
        vector<V> verts;verts.reserve(count);
        for(int i=0;i<count;++i){
            auto first=int(int64_t(i)*n/count),last=int(int64_t(i+1)*n/count);
            float a=level(first),lo=a,hi=a;
            for(int j=first+1;j<last;++j){
                auto v=level(j);lo=std::min(lo,v);hi=std::max(hi,v);
            }
            float x=r.x+r.w*i/(count-1);
            if(last>first+1)line(x,y(lo),x,y(hi),alpha(c,188),1.f);
            verts.emplace_back(x,y(a));
        }
        if(!prefs.eco&&n<w*2)dl->AddPolyline(verts.data(),count,alpha(c,34),0,4.7f);
        dl->AddPolyline(verts.data(),count,alpha(c,n>w*2?149:240),0,1.43f);
        unclip();
    }
    if(hot(graph)&&samples.available()){
        int i=int(graph.nx(mouse.x)*(n-1)+.5f);
        auto v=get(i);
        line(mouse.x,graph.y,mouse.x,graph.bottom(),pal.ink);
        auto point=fmt("%+.3f ms    %s %+.4f    %s %+.4f",1000.*(i-start)/samples.rate(),d.ms?"M":"L",v.l,d.ms?"S":"R",v.r);
        auto tip=graph.sub(clamp(mouse.x-155-graph.x,0.f,graph.w-310),1,310,25);
        box(tip,pal.panel,5);text(tip,point,12,pal.ink,Mono,Center);
    }
}
void Studio::imageHistory(R rect){
    auto& m=imaging.analysis;
    box(rect,pal.graph,7);
    auto b=rect.pad(13,8);
    auto bar=b.top(22);
    text(bar.left(106),tr("ИСТОРИЯ","HISTORY"),12.6f,pal.text,Strong);
    float x=bar.right()-231;
    circ(x,bar.cy(),3,pal.mint);
    text({x+9,bar.y,117,bar.h},tr("Корреляция","Correlation"),12.4f,pal.text,Strong);
    circ(x+123,bar.cy(),3,pal.accent);
    text({x+132,bar.y,94,bar.h},"Side 0–100%",12.4f,pal.text,Strong);
    R g=b.sub(25,29,b.w-32,b.h-45);
    for(int i=-1;i<=1;++i){
        auto y=g.cy()-i*g.h*.5f;
        line(g.x,y,g.right(),y,i?pal.line:pal.border);
        if(g.h>=42||i)text({b.x,y-8,20,16},i==1?"+1":i?"−1":"0",11,pal.muted,Mono,Right);
    }
    for(int i=0;i<=6;++i){
        float x=g.x+g.w*i/6.f;
        line(x,g.y,x,g.bottom(),alpha(pal.border,115));
        text({x-20,g.bottom()+2,40,16},i==6?"0":fmt("−%d",12-i*2),11.2f,pal.muted,Mono,Center);
    }
    text(bar.sub(102,0,bar.w-358,22),tr("12 секунд","12 seconds"),12.4f,pal.muted);
    for(bool side:{false,true}){
        std::array<V,StereoMeter::points> trace;
        int count=0;
        auto draw=[&]{
            if(count>1)dl->AddPolyline(trace.data(),count,side?pal.accent:pal.mint,0,side?1.38f:1.7f);
            count=0;
        };
        for(int j=m.saved()-1;j>=0;--j){
            auto& cell=m.history(j);
            if(side?!cell.valid():!cell.validPair()){draw();continue;}
            float x=g.right()-g.w*j/(StereoMeter::points-1);
            float a=side?cell.sidePercent()*.02f-1:cell.correlation();
            auto y=g.cy()-g.h*.5f*a;
            if(!side&&a<0)box({x,g.cy(),g.w/StereoMeter::points+1,y-g.cy()},alpha(pal.red,61));
            trace[count++]={x,y};
        }
        draw();
    }
    if(hot(g)){
        int age=int((1-g.nx(mouse.x))*(StereoMeter::points-1)+.5f);
        if(age>=m.saved())return;
        auto& cell=m.history(age);
        auto value=cell.validPair()?fmt("%+.3f",cell.correlation()):"—";
        auto info=fmt("−%.2f s    r  %s    Side %.1f%%",age*.02,value.c_str(),cell.sidePercent());
        line(mouse.x,g.y,mouse.x,g.bottom(),pal.ink);
        R tip{clamp(mouse.x-130,g.x,g.right()-266),g.y,266,25};
        box(tip,pal.panel,4);text(tip,info,12.4f,pal.ink,Mono,Center);
    }
}
void Studio::imageBands(R rect){
    box(rect,pal.graph,7);
    auto b=rect.pad(13,9);
    auto bar=b.top(22);
    text(bar.left(b.w-171),tr("ФАЗА ПО ЧАСТОТАМ","CORRELATION BY BAND"),12.6f,pal.text,Strong);
    text(bar.end(150),fmt("FFT %d",meters.analyzer.size()),12.3f,pal.muted,Mono,Right);
    auto g=b.foot(b.h-27);
    const char* labels[]={"20–60","60–120","120–240","240–480","480–950","0.95–1.9k","1.9–3.8k","3.8–7.6k","7.6–20k"};
    for(int i=0;i<9;++i){
        auto& band=imaging.bands[i];
        bool active=band.level>-110;
        auto val=band.correlation;
        C col=val<0?pal.red:val<.25?pal.gold:pal.mint;
        float w=g.w/9;
        auto part=g.sub(i*w,0,w,g.h).pad(2,0);
        auto height=part.h-42;
        auto chart=part.sub(0,20,part.w,height);
        box(chart,pal.head,3);
        if(active){
            float len=std::max(1.f,std::abs(val)*chart.h*.5f);
            R bar=chart.pad(5,0).top(len).shift(0,chart.h*.5f-(val>=0?len:0.f));
            gradient(bar,alpha(col,val>0?218:89),alpha(col,val>0?89:218));
            box(val>0?bar.top(1.7f):bar.foot(1.7f),col);
        }
        line(chart.x,chart.cy(),chart.right(),chart.cy(),pal.border);
        text(part.top(18),active?fmt("%+.2f",val):"—",12.5f,active?col:pal.faint,Mono,Center);
        text(part.foot(21),labels[i],std::min(11.9f,part.w/5.05f),pal.muted,Regular,Center);
        if(active)hint(part,fmt(tr("%s Гц   ·   Корреляция %+.3f   ·   Side %.1f%%","%s Hz   ·   Correlation %+.3f   ·   Side %.1f%%"),
                         labels[i],val,100*band.sideShare));
    }
}
}
