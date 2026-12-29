#include "studio.hpp"

namespace ml::ui {
void Studio::phaseTraces(R r){
    auto& q=alignment;
    box(r,pal.graph,6);outline(r,pal.line,6);
    auto top=r.pad(12,5).top(23);
    auto key=[&](R tag,C color,string label){
        circ(tag.x+4,tag.cy(),3,color);
        text(tag.shift(13).left(tag.w-15),label,12,color,Strong);
    };
    float w=(top.w-260)*.5f;
    if(auto* t=doc.track(q.reference))key(top.left(w),pal.mint,t->name);
    if(auto* t=doc.track(q.target))key(top.shift(w).left(w),pal.accent,t->name);
    if(q.signals){
        text(top.end(258).left(105),fmt("%.2f ms",1000*q.span/doc.rate),11.5f,pal.muted,Mono,Right);
        if(icon(top.end(141).left(29),ic::ScanLine,tr("Показать атаку","Zoom to transient")))phaseFit();
        if(icon(top.end(107).left(29),ic::Maximize2,tr("Показать весь замер","Fit measurement"))){q.left=0;q.span=q.signals->length;}
    }
    if(icon(top.end(68).left(30),ic::Layers,tr("Наложить сигналы","Overlay waveforms"),q.overlay))q.overlay=!q.overlay;
    if(icon(top.end(30),ic::ArrowRightLeft,tr("Поменять опорную и сдвигаемую дорожки","Swap reference and moving track"))&&q.reference){
        phasePair(q.target,q.reference);return;
    }
    auto graph=r.sub(10,34,r.w-20,r.h-56);
    if(!q.signals){
        line(graph.x,graph.cy(),graph.right(),graph.cy(),pal.line);
        glyph(graph.top(graph.h*.5f),ic::AudioLines,pal.muted,31);
        text(graph.foot(graph.h*.5f),q.reference?tr("Нажмите «Измерить», чтобы сравнить дорожки","Click Measure to compare tracks"):
            tr("Для сравнения добавьте вторую дорожку","Add a second track to compare recordings"),13,pal.muted,Regular,Center);
        return;
    }
    auto& s=*q.signals;
    if(hot(graph)){
        pointer(ImGuiMouseCursor_ResizeEW);
        hint(graph,tr("Колесо — масштаб · Тянуть — прокрутка · Щелчок — слушать отсюда","Wheel to zoom · Drag to pan · Click to set preview start"));
        if(wheel){
            double x=graph.nx(mouse.x),pivot=q.left+x*q.span;
            q.span=clamp(q.span*std::pow(1.33,-wheel),16.,double(s.length));
            q.left=pivot-q.span*x;wheel=0;
        }
        if(pressed)startDrag(9025,float(q.left));
    }
    if(active(9025)){
        if(down)q.left=drag.value-(mouse.x-drag.from.x)*q.span/graph.w;
        if(released&&std::abs(mouse.x-drag.from.x)<3){
            q.head=(q.left+graph.nx(mouse.x)*q.span)/s.rate;if(cuePlay)transport.seek(q.head);
        }
    }
    q.left=clamp(q.left,0.,std::max(0.,double(s.length)-q.span));
    if(q.overlay)line(graph.x,graph.cy(),graph.right(),graph.cy(),pal.border);
    else for(float z:{.25f,.75f})line(graph.x,graph.y+graph.h*z,graph.right(),graph.y+graph.h*z,pal.border);
    double step=std::max(1.,step125(q.span*79/graph.w));
    for(double sample=std::ceil(q.left/step)*step;sample<=q.left+q.span;sample+=step){
        float x=graph.x+graph.w*float((sample-q.left)/q.span);
        line(x,graph.y,x,graph.bottom(),pal.line);
        auto label=q.span<160?fmt("%d",int(sample)):fmt("%.2f",1000*sample/s.rate);
        if(x+width(label,10.5f,Mono)+4<graph.right())text({x+3,graph.bottom()+2,74,17},label,10.5f,pal.muted,Mono);
    }
    clip(graph);
    auto wave=[&](const Source& src,C tint,double delay,bool invert,int index){
        float y=q.overlay?graph.cy():graph.y+graph.h*(index?.75f:.25f);
        double start=q.left+s.padding-delay*doc.rate*.001,dx=q.span/graph.w;
        float scale=(q.overlay?.46f:.225f)*graph.h*(invert?-1:1)/std::max(.00001f,src.peak);
        auto channel=q.result?q.result->channel:q.scan.channel;
        float prev=0;
        for(int x=0;x<int(graph.w);++x){
            double pos=start+x*dx;
            auto i=int64_t(std::floor(pos));
            auto value=[&](int64_t j){return phaseComponent(src[j],channel);};
            if(dx>2.75){
                float lo=1e7f,hi=-1e7f;
                if(dx<48){
                    for(int64_t j=i;j<pos+dx;++j){float v=value(j);lo=std::min(lo,v);hi=std::max(hi,v);}
                }else{auto peak=src.overview(i,int64_t(pos+dx)+1);lo=peak.lo;hi=peak.hi;}
                float a=y-lo*scale,b=y-hi*scale;
                box({graph.x+x,std::min(a,b),1,std::max(.7f,std::abs(a-b))},alpha(tint,q.overlay?138:209));
            }else{
                float z=y-std::lerp(value(i),value(i+1),float(pos-i))*scale;
                if(x)line(graph.x+x-1,prev,graph.x+x,z,tint,index?1.45f:2.f);
                prev=z;
            }
        }
    };
    wave(*s.a,pal.mint,s.baseMs,s.basePolarity,0);
    wave(*s.b,alpha(pal.accent,213),q.delay,q.flip,1);
    auto head=cuePlay?transport.position():q.head;
    float x=graph.x+graph.w*float((head*s.rate-q.left)/q.span);
    if(x>=graph.x&&x<=graph.right())line(x,graph.y,x,graph.bottom(),pal.ink,1.3f);
    unclip();
}
void Studio::phaseCurve(R r){
    auto& q=alignment;
    box(r,pal.graph,6);outline(r,pal.line,6);
    auto top=r.pad(12,5).top(22);
    text(top.left(245),tr("Корреляция при сдвиге","Correlation by track delay"),13,pal.text,Strong);
    if(!q.result||!q.signals){
        text(r,tr("По оси X — сдвиг второй дорожки, мс","The horizontal axis shows the second track’s delay in ms"),12.6f,pal.muted,Regular,Center);
        return;
    }
    auto& v=*q.result;auto& pair=*q.signals;
    double msPerSample=1000./pair.rate;
    double radius=v.margin*msPerSample;
    float sign=q.flip!=pair.basePolarity?-1.f:1.f;
    auto b=r.sub(39,34,r.w-56,r.h-58);
    auto ms=[&](float x){return pair.baseMs+radius*(2*b.nx(x)-1);};
    auto pixel=[&](double value){return b.cx()+b.w*.5f*float((value-pair.baseMs)/radius);};
    auto y=[&](float v){return b.cy()-v*b.h*.5f;};
    if(hot(b)&&pressed)startDrag(9026,0);
    if(active(9026)&&down){
        double delay=ms(mouse.x);
        if(!q.scan.fractional)delay=std::round(delay/msPerSample)*msPerSample;
        phaseEdit(delay,q.flip);
    }
    if(hot(b)){
        pointer(ImGuiMouseCursor_ResizeEW);
        auto lag=(pair.baseMs-ms(mouse.x))/msPerSample;
        hint(b,fmt("%+.4f ms   ·   r = %+.3f",ms(mouse.x),sign*v.at(lag)));
    }
    auto lag=(pair.baseMs-q.delay)/msPerSample;
    bool inside=std::abs(lag)<=v.margin;
    float amount=inside?sign*float(v.at(lag)):0;
    text(top.end(159),inside?fmt("r  %+.4f",amount):tr("За окном","Outside window"),13,amount<0?pal.red:pal.mint,Mono,Right);
    for(int k=-1;k<=1;++k){
        line(b.x,y(k),b.right(),y(k),k?pal.line:pal.border);
        text({r.x+2,y(k)-8,31,16},k==0?"0":k>0?"+1":"−1",11,pal.muted,Mono,Right);
    }
    for(int i=0;i<5;++i){
        double d=pair.baseMs+radius*(i*.5-1);
        auto x=pixel(d);
        line(x,b.y,x,b.bottom(),pal.line);
        text({clamp(x-34,b.x-6,b.right()-62),b.bottom()+3,68,17},fmt("%+.2f",d),10.7f,pal.muted,Mono,Center);
    }
    int w=std::max(1,int(b.w));
    for(int i=0;i<w;++i){
        int from=i*2*v.margin/w,to=std::min((i+1)*2*v.margin/w+1,2*v.margin+1);
        float lo=0,hi=0;
        for(int j=from;j<to;++j){
            float score=sign*v.curve[2*v.margin-j];
            lo=std::min(lo,score);hi=std::max(hi,score);
        }
        float x=b.x+i;
        box({x,y(hi),1,std::max(.45f,b.cy()-y(hi))},alpha(pal.mint,175));
        box({x,b.cy(),1,std::max(.45f,y(lo)-b.cy())},alpha(pal.red,164));
    }
    auto best=pixel(v.delayMs);
    line(best,b.y,best,b.bottom(),pal.gold);
    if(inside){
        auto x=pixel(q.delay);
        line(x,b.y,x,b.bottom(),pal.accent,1.65f);
        circ(x,y(amount),4,pal.accent);circ(x,y(amount),2,pal.ink);
    }
}
}
