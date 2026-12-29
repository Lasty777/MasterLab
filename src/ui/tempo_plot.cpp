#include "studio.hpp"
#include "time_grid.hpp"

namespace ml::ui {
void Studio::tempoPlot(R r){
    auto& d=conductor;
    auto& p=d.timing;
    box(r,pal.graph,7);outline(r,pal.line,7);
    R chart=r.sub(49,39,r.w-70,r.h-74);
    auto top=chart.shift(0,-32).top(27);
    auto bottom=R{chart.x,chart.bottom()+3,chart.w,28};
    auto x=[&](double q){return chart.x+float((q-d.origin)/d.span)*chart.w;};
    auto y=[&](double bpm){return chart.bottom()-float((bpm-d.floor)/(d.ceiling-d.floor))*chart.h;};
    auto quarter=[&](float px){
        double raw=d.origin+d.span*chart.nx(px);
        if(d.snap&&!alt){
            auto bar=p.barAt(raw);
            double step=4./d.grid;
            raw=std::min(bar.next,bar.start+std::round((raw-bar.start)/step)*step);
        }
        return clamp(raw,0.,500000.);
    };
    auto tempo=[&](float py){
        double precision=shift?100.:1.;
        return std::round((d.ceiling-chart.ny(py)*(d.ceiling-d.floor))*precision)/precision;
    };
    Id handle=controlId(chart,1);
    bool dragging=active(handle)&&down&&live;
    if(hot(r)&&wheel&&!dragging){
        if(shift)d.origin=clamp(d.origin-wheel*d.span*.09,0.,std::max(0.,500000.-d.span));
        else if(alt){
            auto extent=clamp(d.ceiling-d.floor-wheel*10.,20.,290.);
            auto center=(d.ceiling+d.floor)*.5;
            d.floor=clamp(center-extent*.5,30.,320.-extent);d.ceiling=d.floor+extent;
        }else tempoZoom(std::pow(.77,wheel),chart.nx(mouse.x));
        wheel=0;
    }
    int hovered=-1;
    auto firstVisible=[&](double from){
        return int(std::lower_bound(d.marks.begin(),d.marks.end(),from,
            [](auto& m,double q){return m.beat<q;})-d.marks.begin());
    };
    int begin=firstVisible(d.origin-1.e-7);
    int end=firstVisible(d.origin+d.span+1.e-7);
    bool hover=hot(chart.inset(-8));
    if(hover){
        double best=12*12;
        auto at=firstVisible(d.origin+d.span*(mouse.x-chart.x-13)/chart.w);
        for(int i=at;i<end;++i){
            auto& m=d.marks[i];
            auto dx=x(m.beat)-mouse.x,dy=y(m.bpm)-mouse.y;
            if(dx>13)break;
            if(auto dist=dx*dx+dy*dy;dist<best){best=dist;hovered=i;}
        }
        pointer(hovered>=0?ImGuiMouseCursor_ResizeAll:ImGuiMouseCursor_Hand);
    }
    if(!dragging&&hover&&(pressed||rightClick)){
        if(hovered>=0){
            tempoSelect(hovered,false);
            if(rightClick){tempoRemove();return;}
            if(dbl&&hovered+1<int(d.marks.size())){
                tempoChange();d.marks[d.index].ramp=!d.marks[d.index].ramp;tempoUpdate();return;
            }
        }else{
            if(rightClick)return;
            tempoInsert(quarter(mouse.x),tempo(mouse.y));
        }
        startDrag(handle,0);
        d.dragBeat=d.marks[d.index].beat;d.dragBpm=d.marks[d.index].bpm;
        return;
    }
    if(dragging&&!pressed){
        auto& m=d.marks[d.index];
        auto dx=mouse.x-drag.from.x,dy=mouse.y-drag.from.y;
        if(std::abs(dx)>.5||std::abs(dy)>.5||d.dragging){
            double q=d.dragBeat;
            if(d.index&&std::abs(dx)>1.5){
                double min=d.marks[d.index-1].beat+1.e-5;
                double max=d.index+1<int(d.marks.size())?d.marks[d.index+1].beat-1.e-5:500000.;
                double step=d.snap&&!alt?4./d.grid:1./960;
                auto first=d.dragBeat-(m.meter.valid()?0.:std::remainder(d.dragBeat-p.barAt(d.dragBeat).start,step));
                double target=d.dragBeat+dx*d.span/chart.w;
                if(max>=min)q=clamp(first+std::round((target-first)/step)*step,min,max);
            }
            double bpm=std::abs(dy)<.7?d.dragBpm:tempo(y(d.dragBpm)+dy);
            if(q!=m.beat||m.bpm!=bpm){
                tempoChange(true);
                m.beat=q;m.bpm=bpm;tempoUpdate();
            }
        }
        pointer(ImGuiMouseCursor_ResizeAll);
    }
    if(hit(bottom)||hit(top)){
        d.cue=quarter(mouse.x);
        if(cuePlay)transport.seek(p.seconds(d.cue));
    }
    hint(bottom,tr("Позиция предпрослушивания","Preview position"));
    text({r.x+2,top.y,39,top.h},"BPM",11.8f,pal.muted,Strong,Right);
    double step=d.ceiling-d.floor>130?40:d.ceiling-d.floor>65?20:d.ceiling-d.floor>30?10:5;
    for(double value=std::ceil(d.floor/step)*step;value<=d.ceiling;value+=step){
        auto py=std::round(y(value));
        line(chart.x,py,chart.right(),py,pal.line);
        text({r.x,py-9,38,18},fmt("%.0f",value),11.5f,pal.muted,Mono,Right);
    }
    float last=chart.x-66;
    musicalGrid(p,d.origin,d.origin+d.span,4./d.grid,chart.w,[&](double q,const BarPosition& pos,bool start,bool beat){
        float px=std::round(x(q));
        line(px,chart.y,px,chart.bottom(),start?pal.border:alpha(pal.line,beat?192:103));
        if((!start&&(!beat||chart.w*pos.meter.unit()/d.span<54))||px<last+49||px>chart.right()-24)return;
        text({px+2,bottom.y,60,bottom.h},pos.text(q),11.5f,start?pal.text:pal.muted,Mono);last=px;
    });
    clip(chart.inset(-1));
    float prevY=y(p.tempoAt(p.seconds(d.origin)));
    auto segment=p.segmentAtBeat(d.origin);
    for(int col=0;col<int(chart.w);++col){
        double q=d.origin+d.span*(col+1)/chart.w;
        auto part=p.segmentAtBeat(q);
        double speed=part.speed(part.seconds(q));
        auto py=y(speed),px=chart.x+col;
        auto shade=alpha(pal.mint,clamp(int(54-30*chart.ny(py)),12,55));
        float low=clamp((py+prevY)*.5f,chart.y,chart.bottom());
        if(low<chart.bottom())gradient({px,low,1.f,chart.bottom()-low},shade,alpha(pal.mint,5));
        if(segment.start!=part.start&&segment.slope==0&&py!=prevY){
            float edge=x(part.start);
            line(edge,prevY,edge,py,pal.mint,1.8f);
        }
        prevY=py;segment=part;
    }
    // Draw the line over the fill. Bound work for imported MIDI ramps
    // with thousands of nearly coincident tempo messages.
    std::array<V,1024> points{};
    size_t n=0;
    auto flush=[&]{
        if(n>1)dl->AddPolyline(points.data(),int(n),pal.mint,0,2.1f);
        n=0;
    };
    auto add=[&](float px,float py){
        if(n==points.size()){auto tail=points[n-1];flush();points[n++]=tail;}
        points[n++]={px,py};
    };
    double prev=d.origin;
    auto pos=p.segmentAtBeat(prev);
    auto speed=pos.speed(pos.seconds(prev));
    add(x(prev),y(speed));
    for(int i=begin;i<=end;++i){
        double next=i<end?d.marks[i].beat:d.origin+d.span;
        bool jump=!pos.slope&&i<end;
        int count=pos.slope?clamp(int((next-prev)*chart.w/d.span/4),1,256):1;
        if(i<end&&i!=d.index&&x(next)-x(prev)<.8&&end-begin>1200)continue;
        for(int k=1;k<=count;++k){
            double q=std::lerp(prev,next,double(k)/count);
            double bpm=pos.speed(pos.seconds(q));
            add(x(q),y(bpm));
        }
        if(jump){flush();add(x(next),y(d.marks[i].bpm));}
        prev=next;pos=p.segmentAtBeat(next);
    }
    flush();
    unclip();
    if(hover&&!dragging&&hovered<0){
        auto q=quarter(mouse.x);
        float px=x(q),py=y(tempo(mouse.y));
        line(px,chart.y,px,chart.bottom(),alpha(pal.mint,90));
        line(chart.x,py,chart.right(),py,alpha(pal.mint,48));
        circ(px,py,4,pal.mint,1.5f);
        R tip{clamp(px+11,chart.x,chart.right()-148),clamp(py-33,chart.y,chart.bottom()-26),148,26};
        box(tip,pal.hot,4);
        text(tip,p.barAt(q).text(q)+fmt("   %.2f BPM",tempo(mouse.y)),12,pal.ink,Mono,Center);
    }
    auto playQ=cuePlay?p.quarter(transport.position()):d.cue;
    if(float px=x(playQ);px>=chart.x&&px<=chart.right()){
        line(px,chart.y,px,chart.bottom(),alpha(pal.ink,155),1.3f);
        dl->AddTriangleFilled({px-5,chart.bottom()+2},{px+5,chart.bottom()+2},{px,chart.bottom()-5},pal.ink);
    }
    float meterEnd=chart.x-9,pointEnd=chart.x-9;
    for(int i=begin;i<end;++i){
        auto& m=d.marks[i];
        float px=x(m.beat),py=y(m.bpm);
        if(m.meter.valid()&&px>meterEnd+3){
            R badge{std::min(px-2,chart.right()-45),top.y+2,48,22};
            box(badge,alpha(pal.gold,29),4);
            text(badge,m.meter.text(),12.5f,pal.gold,Mono,Center);meterEnd=badge.right();
            if(hit(badge))tempoSelect(i,false);
        }
        if(i==d.index||py<chart.y-1||py>chart.bottom()+1)continue;
        if(i!=hovered&&px<pointEnd+6)continue;
        pointEnd=px;
        circ(px,py,hovered==i?7:5.5f,pal.graph);circ(px,py,hovered==i?5.7f:4.2f,pal.mint);
        if(i+1<end&&x(d.marks[i+1].beat)-px<70)continue;
        if(px>chart.right()-24||std::abs(x(d.marks[d.index].beat)-px)<67)continue;
        bool drop=i>0&&!d.marks[i-1].ramp&&d.marks[i-1].bpm>m.bpm;
        R label{px-20,py+(drop||py<chart.y+20?8:-25),40,17};
        if(label.bottom()<=chart.bottom())text(label,fmt("%.4g",m.bpm),11.5f,pal.mint,Mono,Center);
    }
    auto& m=d.marks[d.index];float px=x(m.beat),py=y(m.bpm);
    if(chart.inset(-2).has({px,py})){
        circ(px,py,14,alpha(pal.accent,40));circ(px,py,8,pal.graph);
        circ(px,py,6,pal.accent);circ(px,py,3,pal.ink);
        R tag{clamp(px-36,chart.x,chart.right()-72),py+(py<chart.y+36?14:-38),72,23};
        box(tag,pal.accent,5);text(tag,fmt("%.2f",m.bpm),13,pal.graph,Mono,Center);
    }
}
}
