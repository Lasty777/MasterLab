#include "studio.hpp"
#include "shade.hpp"

namespace ml::ui {
void Studio::riderGraph(R r){
    auto& d=rider;
    box(r,pal.graph,7);
    if(!d.scan||!d.draft||d.draft->points.empty()){
        R mid=r.pad(25,15);
        glyph({mid.cx()-24,mid.cy()-62,48,42},d.warning.empty()?ic::AudioLines:ic::Info,d.warning.empty()?pal.mint:pal.gold,31);
        text({mid.x,mid.cy()-15,mid.w,31},d.warning.empty()?tr("Измерьте выбранный канал","Analyze the selected channel"):d.warning,16,
             d.warning.empty()?pal.ink:pal.gold,Strong,Center);
        text({mid.x,mid.cy()+19,mid.w,25},d.options.mode==ride::Mode::Duck?tr("Выберите музыку сверху, а дорожку голоса справа.","Select the music above and the voice on the right."):
            tr("Сначала измерим уровень после эффектов и фейдера, затем предложим кривую.","Measure the signal after devices and the fader to generate a curve."),13,pal.muted,Regular,Center);
        text({mid.x,mid.cy()+50,mid.w,22},fmt("%s    –    %s",timecode(d.start).c_str(),timecode(d.end).c_str()),12.5f,pal.blue,Mono,Center);
        if(!d.warning.empty())hint(r,d.warning);
        return;
    }
    auto& data=*d.scan;auto& draft=*d.draft;
    auto& series=draft.points;
    auto& opt=d.calculated;
    bool duck=opt.mode==ride::Mode::Duck;
    auto title=r.top(36).pad(14,0);
    auto tag=[&](float x,float w,C c,const char* name){
        auto slot=title.sub(x,0,w,36);
        circ(slot.x+4,slot.cy(),3,c);text(slot.sub(14,0,w-16,36),name,12.4f,pal.text,Strong);
    };
    tag(0,68,pal.blue,tr("До","Input"));
    tag(70,113,pal.mint,tr("Прогноз","Estimate"));
    if(data.guide)tag(184,121,pal.gold,duck?tr("Голос","Voice"):tr("Ориентир","Guide"));
    if(draft.ready()){
        text(title.end(305),fmt(tr("Разброс  %.1f  →  %.1f dB","Spread  %.1f  →  %.1f dB"),draft.spreadIn,draft.spreadOut),13,pal.ink,Mono,Right);
        hint(title.end(285),tr("Разность 90-го и 10-го процентилей уровней активных фраз. После обработки показана оценка до мастера.",
            "90th minus 10th percentile of active window levels. Output is estimated before the master."));
    }
    R grid=r.sub(55,39,r.w-73,r.h-69);
    R upper=grid.top(std::round(grid.h*.60f)-7),lower=grid.foot(std::floor(grid.h*.40f)-10);
    auto length=data.end-data.start;
    const double interval=double(data.step)/data.rate;
    auto when=[&](int i){return data.seconds(i);};
    auto indexAt=[&](double t){return clamp(int((t-data.start)/interval),0,int(series.size())-1);};
    auto read=[&]{return d.left+grid.nx(mouse.x)*d.span;};
    if(hot(grid)&&wheel){
        double pivot=read();
        d.span=clamp(d.span*std::pow(.77,wheel),std::min(length,.2),length);
        d.left=clamp(pivot-grid.nx(mouse.x)*d.span,data.start,data.end-d.span);wheel=0;
    }
    if(hit(grid)){
        if(dbl){d.left=data.start;d.span=length;}
        else if(shift)startDrag(16543,float(d.left));
        else{
            d.head=clamp(read(),data.start,data.end-.001);
            if(cuePlay)transport.seek(d.head);
        }
    }
    if(active(16543)&&down)d.left=clamp(drag.value+(drag.from.x-mouse.x)*d.span/grid.w,data.start,data.end-d.span);
    auto x=[&](double seconds){return grid.x+float((seconds-d.left)/d.span)*grid.w;};
    const float floor=std::min(-60.f,std::floor((opt.floor-6)/12.f)*12);
    auto level=[&](float value){return upper.y+upper.h*clamp((3-value)/(3-floor),0.f,1.f);};
    auto limit=std::max(3.f,3.f*std::ceil(std::max(draft.boost,-draft.cut)/3.f));
    auto yGain=[&](float value){return lower.cy()-clamp(value/limit,-1.f,1.f)*(lower.h*.5f-2);};
    auto lineY=[&](float y,string label,bool strong=false){
        text({r.x+1,y-9,43,18},label,11.4f,pal.muted,Mono,Right);
        line(grid.x,y,grid.right(),y,strong?pal.border:pal.line);
    };
    for(int k=0;k>=floor;k-=upper.h<140&&floor<-72?24:12)lineY(level(float(k)),std::to_string(k));
    for(int i:{1,0,-1})lineY(yGain(i*limit),i?fmt("%+.0f",i*limit):"0",!i);
    for(int i=0;i<6;++i){
        double t=d.left+d.span*i/5.;
        float px=x(t);
        line(px,grid.y,px,grid.bottom(),alpha(pal.line,145));
        text({px-(i==5?76.f:i?38.f:0.f),r.bottom()-25,76,21},timecode(t,d.span<45),11.5f,pal.muted,Mono,i==5?Right:i?Center:Left);
    }
    clip(grid.inset(-1));
    float goal=level(draft.target);
    if(!duck&&draft.ready())for(float px=grid.x;px<grid.right()-3;px+=8)line(px,goal,px+4,goal,alpha(pal.mint,120));
    float gate=level(opt.floor);
    for(float px=grid.x;px<grid.right()-3;px+=7)line(px,gate,px+3,gate,alpha(pal.gold,110));
    const int first=std::max(0,indexAt(d.left)-1),last=std::min(int(series.size())-1,indexAt(d.left+d.span)+1);
    const int stride=std::max(1,int((last-first)/(grid.w*1.2f)));
    float previousX=x(when(first)),beforeY=level(series[first].before),afterY=beforeY,guideY=level(series[first].reference);
    float gainY=yGain(series[first].change);
    for(int i=first;;i=std::min(last,i+stride)){
        const auto& pt=series[i];
        float px=x(when(i));
        float a=level(pt.before),b=level(pt.before+pt.change),c=level(pt.reference),gain=yGain(pt.change);
        if(i>first){
            if(pt.before>-96||a!=beforeY){
                V segment[]={{previousX,beforeY},{px,a}};
                shade(dl,segment,2,upper.bottom(),alpha(pal.blue,55),alpha(pal.blue,4));
                line(previousX,beforeY,px,a,alpha(pal.blue,213),1.35f);
                if(draft.ready())line(previousX,afterY,px,b,pal.mint,1.8f);
            }
            if(data.guide&&(pt.reference>-96||c!=guideY))line(previousX,guideY,px,c,alpha(pal.gold,205),1.35f);
            C col=pt.change>=0?pal.accent:pal.gold;
            if(draft.ready()){
                V segment[]={{previousX,gainY},{px,gain}};
                if((gainY-lower.cy())*(gain-lower.cy())<0){
                    float at=std::lerp(previousX,px,(lower.cy()-gainY)/(gain-gainY));
                    V crossing[]={{previousX,gainY},{at,lower.cy()},{px,gain}};
                    auto previousColor=gainY<=lower.cy()?pal.accent:pal.gold;
                    shade(dl,crossing,2,lower.cy(),alpha(previousColor,82),alpha(previousColor,9));
                    shade(dl,crossing+1,2,lower.cy(),alpha(col,82),alpha(col,9));
                }else shade(dl,segment,2,lower.cy(),alpha(col,82),alpha(col,9));
                line(previousX,gainY,px,gain,col,1.8f);
            }
        }
        previousX=px;beforeY=a;afterY=b;guideY=c;gainY=gain;
        if(i==last)break;
    }
    if(cuePlay&&transport.playing())d.head=transport.position();
    if(d.head>=d.left&&d.head<=d.left+d.span){
        float px=x(d.head);line(px,grid.y,px,grid.bottom(),pal.ink,1.3f);
        dl->AddTriangleFilled({px-5,grid.y},{px+5,grid.y},{px,grid.y+6},pal.ink);
    }
    unclip();
    if(hot(grid)){
        pointer(shift?ImGuiMouseCursor_ResizeEW:ImGuiMouseCursor_Hand);
        float px=mouse.x;
        line(px,grid.y,px,grid.bottom(),pal.muted);
        auto& q=series[indexAt(read())];
        string label=fmt("%s   %+.1f dB",timecode(read()).c_str(),q.change);
        R tip{clamp(px+10,grid.x,grid.right()-181),lower.y+4,181,24};
        box(tip,pal.hot,4);text(tip,label,12.4f,pal.ink,Mono,Center);
        hint(grid,tr("Щелчок выбирает начало прослушивания · Колесо масштабирует · Shift и перетаскивание сдвигают график",
                     "Click to set playback position · Scroll to zoom · Shift-drag to pan"));
    }
}
}
