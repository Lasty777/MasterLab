#include "studio.hpp"
#include "shade.hpp"

namespace ml::ui {
namespace {
string meterLabel(float v,int i){
    return i==4?fmt("%+.2f",v):level(v);
}
string deviceReadback(const Slot& m){
    auto p=m.p.data();
    switch(m.type){
    case Fx::Comp:return fmt("%.1f dB     %.2f:1",p[0],p[1]);
    case Fx::Limiter:return fmt("%+.1f dB   ·   %.2f dBTP",p[0],p[1]);
    case Fx::Bass:return fmt("%.0f Hz    %.0f%%",p[0],p[1]);
    case Fx::Stereo:return fmt("%.0f%%",p[0]);
    case Fx::DeEss:return fmt("%.0f Hz   −%.1f dB",p[0],p[2]);
    case Fx::Graphic:return fmt("%+.1f … %+.1f dB",*std::min_element(p,p+20),*std::max_element(p,p+20));
    case Fx::Utility:return "DC   ·   12 Hz";
    default:return "";
    }
}
}
void Studio::assistantNumbers(R area){
    auto& a=assistant.study->original.wet;
    auto& candidate=*assistant.result;
    auto& b=candidate.report.wet;
    box(area,pal.graph,6);
    auto r=area.pad(13,10);
    auto top=r.top(23);
    text(top.left(110),tr("Измерения","Readings"),13.8f,pal.ink,Strong);
    text(top.end(126).left(61),"A",13,pal.accent,Bold,Right);
    text(top.end(55),"B",13,pal.mint,Bold,Right);
    box(r.sub(0,29,r.w,1),pal.border);
    float h=(r.h-75)/6;
    auto row=[&](int i,const char* label,float a,float b,C tint=0){
        R part=r.sub(0,35+i*h,r.w,h);
        text(part.left(90),label,12.5f,pal.muted,Strong);
        text(part.end(126).left(61),meterLabel(a,i),13,pal.text,Mono,Right);
        text(part.end(58),meterLabel(b,i),13,tint?tint:pal.mint,Mono,Right);
    };
    row(0,"LUFS-I",a.integrated,b.integrated,candidate.limited?pal.gold:0);
    row(1,"dBTP",a.truePeak,b.truePeak,candidate.over?pal.red:0);
    row(2,"LRA",a.loudnessRange,b.loudnessRange);
    row(3,tr("Пик-фактор","Crest"),a.crest,b.crest);
    row(4,tr("Коррел.","Correlation"),a.correlation,b.correlation,b.correlation<-.05?pal.red:0);
    row(5,"RMS",a.rms,b.rms);
    box(r.foot(34).top(1),pal.line);
    text(r.foot(24).left(r.w-78),tr("Макс. сжатие","Max reduction"),12,pal.muted,Strong);
    text(r.foot(24).end(82),fmt("%.1f dB",candidate.maxReduction),13,pal.gold,Mono,Right);
    hint(r.foot(30),tr("Максимальное подавление в последнем лимитере","Maximum gain reduction in the final limiter"));
}
void Studio::assistantChart(R area){
    auto& view=assistant;
    auto& result=*view.result;
    box(area,pal.graph,6);
    auto r=area.pad(10,9);
    auto head=r.top(26);
    auto tab=[&](R b,int i,const char* title){
        if(button(b,nullptr,title,view.view==i?Active:Plain,{},12.5f))view.view=i;
    };
    tab(head.left(99),0,tr("Спектр","Spectrum"));tab(head.sub(103,0,124,26),1,tr("Громкость","Loudness"));
    tab(head.sub(231,0,99,26),2,tr("Цепочка","Rack"));
    if(view.view==2){
        auto rows=r.foot(r.h-35);
        auto n=int(result.rack.size());
        float h=std::min(35.f,rows.h/std::max(1,n));
        for(int i=0;i<n;++i){
            auto& m=result.rack[i];auto boxRow=rows.sub(0,h*i,rows.w,h-3);
            box(boxRow,pal.head,4);
            glyph(boxRow.left(30),ic::Power,pal.mint,14);
            text(boxRow.sub(36,0,boxRow.w-225,boxRow.h),m.name(),12.6f,pal.ink,Strong);
            text(boxRow.end(177).pad(8,0),deviceReadback(m),12,pal.text,Mono,Right);
        }
        return;
    }
    text(head.end(91).left(39),"A",12,pal.accent,Bold,Right);
    text(head.end(33),"B",12,pal.mint,Bold,Center);
    auto& a=view.study->original;
    auto& b=result.report;
    bool loud=view.view==1;
    auto g=r.sub(32,45,r.w-54,r.h-74);
    float floor=loud?-48.f:-84.f;
    auto y=[&](float v){return g.y+g.h*clamp(v/floor,0.f,1.f);};
    for(float level=0;level>=floor;level-=12){
        float pos=y(level);
        line(g.x,pos,g.right(),pos,pal.line);
        text({g.x-34,pos-8,28,16},fmt("%.0f",level),11.5f,pal.muted,Mono,Right);
    }
    double length=view.study->before->duration();
    auto tick=[&](float x,string label){
        line(x,g.y,x,g.bottom(),alpha(pal.line,145));
        text({x-28,g.bottom()+6,56,19},label,11.5f,pal.muted,Mono,Center);
    };
    if(loud){
        for(int i=0;i<=4;++i)tick(g.x+g.w*i/4,timecode(i*length/4,false));
        float aim=y(result.options.target);
        for(float x=g.x;x<g.right()-3;x+=7)line(x,aim,x+4,aim,alpha(pal.gold,160));
    }else{
        for(auto i:{0,3,6,9,12,15,19})tick(g.x+g.w*i/19,graphicHz[i]<1000?fmt("%.0f",graphicHz[i]):fmt("%.1fk",graphicHz[i]/1000));
    }
    auto gain=[&](const Analysis& data){
        if(loud||!view.match)return 0.f;
        return std::min(a.wet.integrated,b.wet.integrated)-data.wet.integrated;
    };
    auto sample=[&](const Analysis& data,float t){
        if(loud){
            if(data.history.empty())return -160.f;
            return data.history[size_t(std::round(t*(data.history.size()-1)))].momentary;
        }
        float f=t*19;int i=clamp(int(f),0,18);
        auto v=[&](int n){return data.spectrum[clamp(n,0,19)];};
        float k=f-i;
        float l=v(i),z=v(i+1),m=.5f*(z-v(i-1)),n=.5f*(v(i+2)-l);
        return (1-k)*l+k*z+k*(1-k)*((1-k)*(l-z+m)+k*(z-l-n))+gain(data);
    };
    clip(g.inset(-2));
    auto plot=[&](const Analysis& data,C color){
        std::array<V,385> trace;
        for(int i=0;i<385;++i){
            auto t=float(i)/384;
            trace[i]={g.x+t*g.w,y(sample(data,t))};
        }
        shade(dl,trace.data(),int(trace.size()),g.bottom(),alpha(color,52),alpha(color,3));
        dl->AddPolyline(trace.data(),int(trace.size()),color,0,1.8f);
    };
    plot(a,pal.accent);plot(b,pal.mint);
    if(loud&&cuePlay){
        float px=g.x+g.w*float(view.head/length);
        line(px,g.y,px,g.bottom(),pal.ink);
    }
    unclip();
    if(hot(g)){
        float t=g.nx(mouse.x);
        string label=loud?timecode(t*length,false):hz(31*std::pow(2,9.5f*t));
        line(mouse.x,g.y,mouse.x,g.bottom(),pal.faint);
        hint(g,label+fmt("    A %.1f    B %.1f   ",sample(a,t),sample(b,t))+(loud?"LUFS-M":view.match?tr("дБ · с выравниванием","dB · matched"):"dB"));
    }
}
}
