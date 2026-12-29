#include "studio.hpp"
#include "shade.hpp"

namespace ml::ui {
void Studio::fadeGraph(R r){
    using Edge=fade::Mode;
    auto& d=fadeDraft;auto& o=d.opt;auto& p=d.preview;
    bool join=o.mode==Edge::Join;
    auto top=r.top(29);
    auto label=[&](R b,const Clip& c,C ink,const char* key){
        box(b.left(28),alpha(ink,28),5);
        text(b.left(28),key,13,ink,Bold,Center);
        text(b.sub(37,0,b.w-38,29),c.name.empty()?tr("Аудио","Audio"):c.name,13.3f,pal.ink,Strong);
        hint(b,utf8(c.file));
    };
    float w=(r.w-223)*.5f;
    if(join){
        if(button(top.left(28),ic::ChevronLeft,{},d.prior&&!d.left?Fill:Disabled,tr("Стык слева","Previous join"),15)){fadeStart(o.mode,true);return;}
        label(top.sub(36,0,w,29),d.a,pal.mint,"A");
        glyph(top.sub(40+w,0,24,29),ic::ArrowRightLeft,pal.muted,15);
        label(top.sub(69+w,0,w,29),d.b,pal.accent,"B");
        if(button(top.end(146).left(28),ic::ChevronRight,{},d.next&&d.left?Fill:Disabled,tr("Стык справа","Next join"),15)){fadeStart(o.mode,false);return;}
    }else label(top.left(r.w-146),d.a,pal.mint,"A");
    if(icon(top.end(94).left(29),ic::ZoomOut,tr("Отдалить","Zoom out")))d.breadth=std::min(d.breadth*1.35f,20.f);
    if(icon(top.end(62).left(29),ic::ScanLine,tr("Весь переход","Fit transition")))d.breadth=1.65f;
    if(icon(top.end(30),ic::ZoomIn,tr("Приблизить","Zoom in")))d.breadth=std::max(d.breadth/1.35f,1.04f);
    r=r.foot(r.h-39);
    box(r,pal.graph,7);outline(r,pal.line,7);
    if(!p.valid){
        text(r.pad(10,0),d.warning,14,pal.gold,Strong,Center);return;
    }
    const auto body=r.pad(12,9);
    const auto g=body.foot(body.h-25);
    bool sizing=active(22114)||active(22115)||active(22116);
    if(hot(r)&&wheel&&!sizing){
        d.breadth=clamp(d.breadth*std::pow(1.23f,-wheel),1.04f,20.f);
        wheel=0;
    }
    double middle=(p.from+p.to)*.5;
    d.span=sizing?d.dragSpan:std::max(p.length(),.004)*d.breadth;
    d.viewStart=sizing?d.dragStart:middle-d.span*.5;
    auto x=[&](double t){return g.x+g.w*float((t-d.viewStart)/d.span);};
    auto time=[&](float v){return d.viewStart+(v-g.x)/g.w*d.span;};
    auto t0=x(p.from),t1=x(p.to);
    R play={g.x,g.y,g.w,std::round(g.h*.54f)};
    R chart={g.x,play.bottom()+12,g.w,g.bottom()-play.bottom()-17};
    clip(r.inset(2));
    float l=clamp(t0,g.x,g.right()),h=clamp(t1,g.x,g.right());
    box({l,g.y,h-l,g.h},alpha(pal.accent,11));
    for(int i=0;i<=24;++i){
        float at=g.x+g.w*i/24;
        line(at,g.y,at,g.bottom(),alpha(pal.border,i%3==0?107:53));
        line(at,g.y-3,at,g.y+1,alpha(pal.muted,110));
    }
    auto ruler=body.top(19);
    text(ruler.left(128),timecode(std::max(0.,d.viewStart)),11.7f,pal.faint,Mono);
    text(ruler.end(128),timecode(d.viewStart+d.span),11.7f,pal.faint,Mono,Right);
    text(ruler,fmt(tr("%.2f мс   ·   %.0f сэмплов","%.2f ms   ·   %.0f samples"),1000*p.length(),doc.rate*p.length()),12.2f,pal.text,Mono,Center);
    auto wave=[&](const Clip& c,R lane,C ink){
        clip(lane);
        line(lane.x,lane.cy(),lane.right(),lane.cy(),alpha(ink,53));
        const auto& src=*c.src;
        float scale=.43f*lane.h/std::max(.08f,src.peak);
        const auto begin=std::max(g.x,x(c.start)),end=std::min(g.right(),x(c.end()));
        float pixels=float(d.span*src.rate*c.speed/g.w);
        float previous=lane.cy(),dry=lane.cy();
        const int n=int(std::max(0.f,std::ceil(end-begin)));
        for(int i=0;i<n;++i){
            auto px=begin+i;
            auto at=time(px);auto local=at-c.start;
            float amount=c.envelope(local);
            if(pixels<1.6f){
                auto sample=fade::source(c,at);
                float y=lane.cy()-sample.l*scale,v=lane.cy()+(y-lane.cy())*amount;
                if(i){
                    line(px-1,dry,px,y,alpha(ink,54));
                    line(px-1,previous,px,v,alpha(ink,234),1.5f);
                }
                previous=v;dry=y;
            }else{
                double a=c.sourceAt(local)*src.rate;
                double b=c.sourceAt(time(px+1)-c.start)*src.rate;
                auto range=src.overview(int64_t(std::floor(std::min(a,b))),int64_t(std::ceil(std::max(a,b))));
                auto drawWave=[&](float value,C color){
                    float hi=lane.cy()-range.hi*scale*value,lo=lane.cy()-range.lo*scale*value;
                    box({px,hi,1,std::max(.8f,lo-hi)},color);
                };
                drawWave(1,alpha(ink,44));
                drawWave(amount,alpha(ink,218));
            }
        }
        unclip();
    };
    if(join){
        wave(p.a,play.top(play.h*.5f-3),pal.mint);
        wave(p.b,play.foot(play.h*.5f-3),pal.accent);
        box(play.sub(0,play.h*.5f,g.w,1),pal.line);
    }else wave(p.a,play,pal.mint);
    line(g.x,chart.y-6,g.right(),chart.y-6,pal.line);
    for(int i=0;i<3;++i)line(g.x,chart.y+chart.h*i/2,g.right(),chart.y+chart.h*i/2,alpha(pal.border,110));
    auto lev=[&](float value){return chart.bottom()-value*chart.h;};
    auto gain=[&](bool second,double at){
        const auto& c=second?p.b:p.a;
        if(at<c.start||at>c.end())return 0.f;
        return c.envelope(at-c.start);
    };
    auto trace=[&](bool right,C color){
        constexpr int count=351;
        std::array<V,count> data;
        for(int i=0;i<count;++i){
            float px=chart.x+chart.w*i/(count-1);
            data[i]={px,lev(gain(right,time(px)))};
        }
        shade(dl,data.data(),count,chart.bottom(),alpha(color,55),alpha(color,6));
        dl->AddPolyline(data.data(),count,color,0,2.1f);
    };
    trace(false,pal.mint);
    if(join)trace(true,pal.accent);
    bool sideHandle=false;
    for(int side=0;side<2;++side){
        const Id id=22114+side;
        bool movable=join?(!o.slide||!side):(o.mode==Edge::In?side==1:side==0);
        float at=side?t1:t0;
        bool hover=movable&&hot(g)&&std::abs(mouse.x-at)<7;
        if(at<g.x-4||at>g.right()+4)continue;
        if(hover||active(id)){sideHandle=true;pointer(ImGuiMouseCursor_ResizeEW);}
        auto ink=hover||active(id)?pal.ink:alpha(pal.text,movable?152:79);
        line(at,g.y,at,g.bottom(),ink);
        if(movable){
            box({at-4,g.y-2,8,11},ink,2);
            if(hover&&pressed){
                d.dragStart=d.viewStart;d.dragSpan=d.span;
                startDrag(id,o.lengthMs);
            }
        }
    }
    if(sizing&&(down||released)){
        auto delta=(mouse.x-drag.from.x)*d.dragSpan/g.w;
        if(active(22116))o.shiftMs=drag.value+float(delta*1000);
        else{
            double oldMid=d.dragStart+d.dragSpan*.5;
            if(join&&!o.slide){
                double from=oldMid-drag.value*.0005,to=oldMid+drag.value*.0005;
                if(active(22114))from=std::min(to-.00003,from+delta);
                else to=std::max(from+.00003,to+delta);
                o.lengthMs=float((to-from)*1000);
                o.shiftMs=float(((to+from)*.5-fade::bounds(d.a,d.b,o,doc.rate).middle)*1000);
            }else o.lengthMs=drag.value+float(delta*(active(22114)?-1000:1000));
        }
    }
    bool dot=false;
    for(int i=0;i<(join?2:1);++i){
        double t=p.from+p.length()*(join?(i?.69:.31):.5);
        auto xx=x(t),yy=lev(gain(i!=0,t));
        C col=i?pal.accent:pal.mint;
        bool hover=!sideHandle&&hot({xx-10,yy-10,20,20});
        auto id=Id(22117+i);
        bool on=hover||active(id);
        if(on){dot=true;pointer(ImGuiMouseCursor_ResizeNS);}
        if(on)circ(xx,yy,11,alpha(col,40));
        circ(xx,yy,6,col);circ(xx,yy,3,on?pal.ink:pal.graph);
        if(hover&&pressed){
            d.activeB=i;
            if(dbl){if(!i||o.linked)o.bendA=0;else o.bendB=0;}
            else startDrag(id,i?o.bendB:o.bendA);
        }
        if(active(id)&&(down||released)){
            float value=clamp(drag.value+(drag.from.y-mouse.y)*(shift?.001f:.01f),-.98f,.98f);
            if(i){o.bendB=value;if(o.linked)o.bendA=-value;}
            else o.bendA=value;
        }
    }
    if(!dot&&!sideHandle&&!sizing&&join&&!o.slide&&hot(g)&&mouse.x>t0&&mouse.x<t1){
        pointer(ImGuiMouseCursor_ResizeAll);
        if(pressed){d.dragStart=d.viewStart;d.dragSpan=d.span;startDrag(22116,o.shiftMs);}
    }
    if(cuePlay){
        auto cursor=x(transport.position());
        if(cursor>=g.x&&cursor<=g.right())line(cursor,g.y,cursor,g.bottom(),pal.ink,1.4f);
    }else if(hot(g)&&!down&&!sizing&&!dot&&!sideHandle){
        auto at=time(mouse.x);
        line(mouse.x,g.y,mouse.x,g.bottom(),alpha(pal.ink,98));
        auto desc=fmt(tr("%+.2f мс   ·   A %s dB","%+.2f ms   ·   A %s dB"),(at-middle)*1000,level(toDb(gain(false,at))).c_str());
        if(join)desc+="   ·   B "+level(toDb(gain(true,at)))+" dB";
        hint(g,desc);
    }
    unclip();
}
}
