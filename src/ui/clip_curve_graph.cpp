#include "studio.hpp"

namespace ml::ui {
void Studio::curveGraph(R r){
    auto& d=curveDraft;auto& layer=d.active();
    auto& l=layer.curve;auto& pts=l.points;
    auto& selected=d.edit.node;
    const auto& c=*current();
    const auto param=clipRange(c.midi,d.edit.lane);
    auto ink=l.enabled?colors[d.edit.lane]:pal.faint;
    auto area=r.sub(55,30,r.w-74,r.h-47);d.area=area;
    auto ruler=area.shift(0,-29).top(24);
    double length=layer.duration(d.length);
    auto x=[&](double phase){return area.x+float((phase-d.origin)/d.span)*area.w;};
    auto phase=[&](float px){return clamp(d.origin+d.span*area.nx(px),0.,1.);};
    auto y=[&](float value){return area.bottom()-area.h*(value-d.floor)/(d.ceiling-d.floor);};
    double step=std::min(1.,4./(length*d.divisions));
    if(hot(r)&&wheel){
        if(shift)d.origin-=d.span*.092*wheel;
        else{
            double next=clamp(d.span*std::pow(1.3,-wheel),1.e-5,1.);
            d.origin+=(d.span-next)*area.nx(mouse.x);d.span=next;
        }
        d.origin=clamp(d.origin,0.,1-d.span);wheel=0;
    }
    bool focus=hot(area.inset(-5));
    auto snap=[&](double t){
        if(!d.snap||shift||step>1.5*d.span)return t;
        if(1-t<std::min(.25*step,.012*d.span))return 1.;
        return clamp(std::round(t/step)*step,0.,1.);
    };
    auto t=snap(phase(mouse.x));
    auto value=param.actual(param.normalized(std::lerp(d.ceiling,d.floor,area.ny(mouse.y))));
    if(hit(ruler)){
        double q=t*length-layer.offset;
        q-=std::floor(q/d.length)*d.length;
        d.cue=clamp(doc.spanTime(c.start,q),0.,std::max(0.,c.duration-.0001));
        if(cuePlay)transport.seek(c.start+d.cue);
    }
    hint(ruler,tr("Перенести старт прослушивания","Set preview start"));
    auto lower=[&](double u){return std::lower_bound(pts.begin(),pts.end(),u,[](auto& a,double b){return a.t<b;});};
    int near=-1;
    if(focus){
        float dist=81;
        for(auto it=lower(std::max(0.,phase(mouse.x-10)));it!=pts.end()&&it->t<=phase(mouse.x+10);++it){
            float dx=x(it->t)-mouse.x,dy=y(it->value)-mouse.y;
            float sq=dx*dx+dy*dy;
            if(sq<dist){near=int(it-pts.begin());dist=sq;}
        }
        pointer(near>=0||alt?ImGuiMouseCursor_ResizeAll:ImGuiMouseCursor_Hand);
    }
    constexpr Id move=90442,draw=90443,bend=90444;
    if(focus&&rightClick&&near>=0){curveRemove(near);near=-1;}
    else if(focus&&pressed){
        int left=int(lower(phase(mouse.x))-pts.begin())-1;
        if(alt&&int(pts.size())>=2){
            selected=clamp(near>=0?near:left,0,int(pts.size())-2);
            d.startValue=pts[selected].bend;
            startDrag(bend,d.startValue);
        }else if(d.draw){
            startDrag(draw,0);
            d.prev=t;d.prevValue=value;
        }else if(near>=0){
            selected=near;
            if(dbl){curveChange();pts.edit()[selected].hold=!pts[selected].hold;}
            else{
                d.grab=pts[selected].t-phase(mouse.x);
                d.startValue=pts[selected].value;
                startDrag(move,0);
            }
        }else if(pts.size()<65536){
            curveChange(true);l.enabled=true;
            selected=int(l.split(t));pts.edit()[selected].value=value;
            d.grab=0;d.startValue=value;
            startDrag(move,0);
        }
    }
    if(down&&!pressed&&active(move)&&selected>=0&&selected<int(pts.size())){
        double lo=selected?pts[selected-1].t+1.e-9:0.;
        double hi=selected+1<int(pts.size())?pts[selected+1].t-1.e-9:1.;
        auto target=snap(phase(mouse.x)+d.grab);
        target=lo<=hi?clamp(target,lo,hi):pts[selected].t;
        if(ctrl||std::abs(mouse.x-drag.from.x)<1.5f)target=pts[selected].t;
        float dest=param.actual(param.normalized(d.startValue+(drag.from.y-mouse.y)*(d.ceiling-d.floor)/area.h));
        if(pts[selected].t!=target||pts[selected].value!=dest){
            curveChange(true);auto& node=pts.edit()[selected];
            node.t=target;node.value=dest;
        }
    }
    if(active(bend)&&down&&!pressed&&selected>=0&&selected+1<int(pts.size())){
        auto dir=pts[selected].value<=pts[selected+1].value?1.f:-1.f;
        float b=clamp(d.startValue+dir*(mouse.y-drag.from.y)*.009f,-.985f,.985f);
        if(pts[selected].bend!=b){
            curveChange(true);auto& node=pts.edit()[selected];node.hold=false;node.bend=b;
        }
    }
    if(active(draw)&&down&&(pressed||t!=d.prev||value!=d.prevValue)){
        curveChange(true);
        auto old=pts;
        double spacing=d.snap&&!shift?step:d.span/std::max(8.f,area.w*.35f);
        l.paint(d.prev,d.prevValue,t,value,spacing,ctrl);
        if(pts.size()>65536){pts=old;d.warning=tr("Достигнут предел точек","Point limit reached");}
        else {d.prev=t;d.prevValue=value;l.enabled=true;}
        auto at=lower(t-1.e-9);
        selected=at==pts.end()?int(pts.size())-1:int(at-pts.begin());
    }
    box(r,pal.graph,7);
    clip(r);
    // Keep an overview for this zoom. No source decoding or per-frame
    // peak scans while dragging an envelope on a long recording.
    int n=std::max(1,int(std::ceil(area.w)));
    double first=d.origin*length-layer.offset,width=d.span*length;
    if(c.src){
        if(d.waveStart!=first||d.waveEnd!=width||int(d.background.size())!=n){
            d.waveStart=first;d.waveEnd=width;d.background.resize(n);
            auto sample=[&](double q){return int64_t(std::llround(c.sourceAt(doc.spanTime(c.start,q))*c.src->rate));};
            for(int i=0;i<n;++i){
                double from=first+width*i/n;
                from-=std::floor(from/d.length)*d.length;
                auto a=sample(from),b=sample(std::min(d.length,from+width/n));
                if(b<a)std::swap(a,b);
                auto peak=c.src->overview(a,std::max(b,a+1));
                d.background[i]={peak.lo,peak.hi};
            }
        }
        float h=area.h*.38f/clamp(c.src->peak,.06f,1.f);
        for(int i=0;i<n;++i){
            auto [lo,hi]=d.background[i];
            box({area.x+i,area.cy()-hi*h,1,std::max(1.f,(hi-lo)*h)},alpha(pal.faint,64));
        }
    }else if(c.midi&&!c.notes.empty()){
        clip(area);
        auto& index=notesFor(c);
        float dy=std::min(13.f,area.h*.72f/std::max(1,index.high-index.low+1));
        double base=std::floor(first/d.length)*d.length;
        int budget=2400;
        for(int i=0;i<32&&base<first+width&&budget>0;++i,base+=d.length){
            index.visit(first-base,first+width-base,[&](auto& note){
                if(budget--<=0)return;
                float px=x((base+note.beat+layer.offset)/length);
                float y=area.cy()+((index.high+index.low)*.5f-note.key)*dy;
                box({px,y-dy*.42f,std::max(2.f,float(area.w*note.length/width)-1),std::max(2.f,dy*.84f)},alpha(pal.blue,62),2);
            });
        }
        unclip();
    }
    auto ordinate=[&](float v){
        if(param.unit==Unit::dB||param.step>=1)return fmt("%.0f",v);
        return fmt("%.2f",v);
    };
    int rows=param.unit==Unit::dB&&d.ceiling==6&&d.floor==-24?5:4;
    for(int i=0;i<=rows;++i){
        auto v=std::lerp(d.floor,d.ceiling,float(i)/rows);
        auto py=y(v);
        bool zero=std::abs(v-param.initial)<.0001;
        line(area.x,py,area.right(),py,alpha(zero?pal.faint:pal.border,zero?158:95));
        text({r.x+2,py-10,42,20},ordinate(v),11.7f,zero?pal.text:pal.muted,Mono,Right);
    }
    auto unit=param.unit==Unit::dB?"dB":param.unit==Unit::Percent?"%":param.unit==Unit::Semitone?"st":"";
    text(r.sub(0,1,44,21),unit,11.5f,ink,Mono,Right);
    double tick=step;
    while(tick/d.span*area.w<12)tick*=2;
    while(tick/d.span*area.w>150)tick*=.5;
    float last=area.x-75;
    for(double u=std::ceil(d.origin/tick-1.e-8)*tick;u<=d.origin+d.span+1.e-9;u+=tick){
        auto px=x(u);
        bool main=std::abs(std::remainder(u*length,1.))<1.e-6;
        line(px,area.y,px,area.bottom(),alpha(main?pal.faint:pal.border,main?105:67));
        if(px-last>56&&(main||tick*area.w/d.span>45)){
            auto s=fmt("%.4f",std::abs(u*length));
            while(s.ends_with('0'))s.pop_back();
            if(s.ends_with('.'))s.pop_back();
            text({std::min(px-2,r.right()-45),r.y+1,60,22},s,11.5f,pal.muted,Mono);
            last=px;
        }
    }
    auto base=param.initial;
    if(pts.empty()){
        for(float px=area.x;px<area.right()-3;px+=8)line(px,y(base),px+4,y(base),ink);
    }else{
        LaneCursor reader;reader.bind(&l);vector<ImVec2> path;path.reserve(n+8);
        C color=alpha(ink,42);
        for(int j=0;j<=n;++j){
            double u=d.origin+d.span*j/n;
            float v=reader?reader.read(u):l.rawAt(u);
            float px=area.x+area.w*j/n,py=y(v);
            path.push_back({px,py});
            if(j<n)box({px,std::min(py,y(base)),1,std::abs(y(base)-py)},color);
        }
        dl->AddPolyline(path.data(),int(path.size()),ink,ImDrawFlags_None,2.1f);
        float last=-1.e7f;
        for(auto p=lower(d.origin-1.e-9);p!=pts.end()&&p->t<=d.origin+d.span+1.e-9;++p){
            int i=int(p-pts.begin());bool active=i==selected;
            float px=x(p->t),py=y(p->value);
            if(!active&&near!=i&&px<last+6)continue;
            if(active)line(px,area.y,px,area.bottom(),alpha(ink,123));
            if(p->hold){
                box({px-4,py-4,8,8},active?pal.ink:ink,1);
                outline({px-4.5f,py-4.5f,9,9},pal.graph,1,1.5f);
            }else{
                circ(px,py,5,pal.graph);circ(px,py,3.8f,active?pal.ink:ink);
            }
            if(active||i==near)circ(px,py,7.3f,ink,1.6f);
            last=px;
        }
    }
    if(cuePlay||d.cue>0){
        double elapsed=cuePlay?std::max(0.,transport.position()-c.start):d.cue;
        double total=doc.spanBeats(c.start,elapsed);
        if(!c.midi&&c.duration>1.e-8){
            double cycles=std::floor(elapsed/c.duration);
            total=cycles*d.length+doc.spanBeats(c.start,elapsed-cycles*c.duration);
        }
        auto loop=std::floor(total/d.length)*d.length;
        auto px=x(layer.phase(total-loop,d.length,loop));
        if(px>=area.x&&px<=area.right()){
            line(px,area.y,px,area.bottom(),pal.ink,1.5f);
            dl->AddTriangleFilled({px-5,area.y-5},{px+5,area.y-5},{px,area.y+1},pal.ink);
        }
    }
    if(focus||active(move)||active(draw)||active(bend)){
        auto shown=active(move)||active(bend)?selected:near;
        bool exists=shown>=0&&shown<int(pts.size());
        double at=exists?pts[shown].t:t;
        float v=exists?pts[shown].value:value;
        if(!exists){
            line(x(t),area.y,x(t),area.bottom(),alpha(ink,120));
            line(area.x,y(v),area.right(),y(v),alpha(ink,80));
            circ(x(t),y(v),3.7f,pal.ink);
        }
        auto label=fmt("%.3f   ·   %s",at*length,param.value(v).c_str());
        R tag{clamp(x(at)-70,area.x,area.right()-140),y(v)+(y(v)<area.y+37?14:-36),140,24};
        box(tag,ink,4);text(tag,label,11.7f,pal.base,Mono,Center);
    }else if(pts.empty()){
        auto msg=tr("Щёлкните на графике или выберите форму ниже","Click the graph or choose a shape below");
        R tag{area.cx()-196,area.cy()-16,392,32};
        box(tag,alpha(pal.control,241),5);text(tag,msg,13.2f,pal.text,Strong,Center);
    }
    unclip();
}
}
