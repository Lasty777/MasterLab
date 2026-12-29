#include "studio.hpp"
namespace ml::ui {
void Studio::analytics(R r){
    r=r.pad(10,6);
    auto top=r.top(29);
    auto row=r.foot(r.h-39);
    float x=top.x;
    auto take=[&](float w){R b{x,top.y,w,top.h};x+=w+5;return b;};
    if(tabId==Tab::Loudness){
        text(take(169),hasScan?tr("Анализ проекта","Project analysis"):tr("При прослушивании","Live loudness"),14,pal.ink,Strong);
        auto trace=[&](const char* title,C c){auto b=take(88);circ(b.x+7,b.cy(),3,c);text(b.sub(16,0,72,b.h),title,12.5f,pal.text,Strong);};
        trace("LUFS-M",pal.accent);trace("LUFS-S",pal.mint);trace("dBTP",pal.gold);
        if(button(top.end(313).left(126),ic::RotateCcw,tr("Сброс","Reset"),Fill)){
            hasScan=false;meters.reset(doc.rate);
        }
        if(button(top.end(178),ic::Activity,tr("Полный анализ","Full analysis"),Active))analyzeMix();
        loudness(row);return;
    }
    spectrumBar(top);
    if(tabId==Tab::Spectrum){
        if(row.h>146){
            spectrumFooter(row.foot(23));
            row=row.top(row.h-25);
        }
        if(row.h>155&&prefs.scopeStereo){
            float h=clamp(row.h*.155f,30.f,69.f);
            correlationPlot(row.foot(h));
            row=row.top(row.h-h-5);
        }
        spectrum(row);
    }else waterfall(row);
}
void Studio::plotHistory(R r,const vector<HistoryPoint>& points,float target){
    box(r,pal.graph,6);
    R grid{r.x+40,r.y+13,r.w-59,r.h-37};
    auto y=[&](float v){return grid.y+grid.h*clamp(v/-48,0.f,1.f);};
    for(float tick:{0,-6,-12,-18,-24,-30,-36,-42,-48}){
        if(grid.h<142&&std::fmod(tick,12))continue;
        float pos=y(tick);
        line(grid.x,pos,grid.right(),pos,pal.line);
        text({r.x,pos-8,32,16},fmt("%.0f",tick),11.5f,pal.muted,Mono,Right);
    }
    auto duration=std::max(4.,points.size()*.1);
    auto step=step125(duration*94/grid.w);
    for(double t=0;t<=duration;t+=step){
        float x=grid.x+grid.w*float(t/duration);
        line(x,grid.y,x,grid.bottom(),alpha(pal.border,115));
        text({x-22,grid.bottom()+3,52,16},timecode(t,false),11,pal.muted,Mono,Center);
    }
    float targetY=y(target);
    for(float x=grid.x;x<grid.right()-3;x+=7)line(x,targetY,x+3,targetY,alpha(pal.ink,121));
    if(points.empty())return;
    auto trace=[&](C c,auto field){
        vector<V> verts;int interval=std::max(1,int(points.size()/std::max(1.f,grid.w)));
        verts.reserve(points.size()/interval+1);
        for(size_t i=0;i<points.size();i+=interval){
            float value=field(points[i]);
            for(size_t k=i+1;k<points.size()&&k<i+interval;++k)value=std::max(value,field(points[k]));
            verts.emplace_back(grid.x+float(i*.1/duration)*grid.w,y(value));
        }
        dl->AddPolyline(verts.data(),int(verts.size()),c,0,1.6f);
    };
    trace(alpha(pal.gold,175),[](auto p){return p.peak;});
    trace(pal.accent,[](auto p){return p.momentary;});
    trace(pal.mint,[](auto p){return p.shortTerm;});
    if(hot(grid)){
        auto n=size_t(std::round(duration*grid.nx(mouse.x)*10));
        if(n>=points.size())return;
        auto& p=points[n];
        auto label=timecode(n*.1,false)+"   M "+level(p.momentary)+"   S "+level(p.shortTerm)+"   TP "+level(p.peak);
        line(mouse.x,grid.y,mouse.x,grid.bottom(),pal.text);
        R tip{clamp(mouse.x-158,grid.x,grid.right()-318),grid.y+3,318,24};
        box(tip,pal.panel,4);text(tip,label,12,pal.ink,Mono,Center);
    }
}
void Studio::loudness(R r){
    const auto& m=hasScan?report.wet:meters.report;
    const auto& history=hasScan?report.history:meters.meter.history();
    R b=r.end(192);auto chart=r.left(r.w-205);
    plotHistory(chart,history,doc.target);
    float step=b.h/8;
    int index=0;
    auto item=[&](const char* label,float value,C col=0){
        R row=b.sub(0,step*index++,b.w,step);
        text(row.left(100),label,13,pal.muted,Strong);
        text(row.end(87),level(value),14.5f,col?col:pal.ink,Mono,Right);
    };
    item("LUFS-I",m.integrated,pal.mint);item("Max LUFS-S",m.maxShort);item("Max LUFS-M",m.maxMomentary);
    item("LRA",m.loudnessRange);item("dBTP",m.truePeak,pal.gold);item("RMS",m.rms);
    item("Crest",m.crest);item(tr("Корреляция","Correlation"),m.correlation,pal.accent);
    if(hasScan&&hit(b))show(Window::Report);
}
}
