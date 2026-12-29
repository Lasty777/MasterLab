#include "studio.hpp"
namespace ml::ui {
void Studio::imageField(R rect,const StereoMeter::Stats& stats){
    auto& d=imaging;
    box(rect,pal.graph,7);
    clip(rect);
    bool xy=d.mode==2;
    auto b=rect.pad(13,11);
    auto top=b.top(22);
    text(top.left(167),xy?tr("ГОНИОМЕТР","VECTORSCOPE"):tr("СТЕРЕОПОЛЕ","STEREO FIELD"),12.6f,pal.text,Strong);
    auto status=!d.analysis.available()?"—":d.hold?tr("ПАУЗА","HOLD"):fmt("%.2f s",std::min(12.,d.serial/double(doc.rate)));
    text(top.end(105),status,12.4f,d.hold?pal.gold:pal.muted,Mono,Right);
    auto field=b.sub(0,30,b.w,b.h-61);
    float x=field.cx(),y=xy?field.cy():field.bottom()-7;
    float radius=xy?std::min(field.h*.472f,field.w*.428f):std::min(field.h-26,field.w*.456f);
    if(!xy)y-=(field.h-radius-26)*.46f;
    radius=std::max(radius,20.f);
    auto coord=[&](float a,float r){
        return V{x+std::sin(a)*radius*r,y-std::cos(a)*radius*r};
    };
    float bound=xy?float(pi):float(pi/2);
    for(int k=1;k<=4;++k){
        dl->PathArcTo({x,y},radius*k*.25f,-float(pi/2)-bound,-float(pi/2)+bound,xy?96:62);
        dl->PathStroke(k==4?pal.border:pal.line,0,k==4?1.3f:1.f);
    }
    for(int i=xy?-12:-6;i<=(xy?11:6);++i){
        auto angle=float(i*pi/12);
        auto p=coord(angle,1.04f);
        auto q=coord(angle,i%3?.86f:0.f);
        line(q.x,q.y,p.x,p.y,i%3?pal.line:pal.border);
    }
    for(int i=-1;i<=1;++i){
        auto p=coord(float(i*pi/4),1.08f);
        text({p.x-13,p.y-10,26,18},i<0?"L":!i?"M":"R",12.3f,!i?pal.text:pal.muted,Strong,Center);
    }
    if(!xy)for(int i:{-1,1}){
        auto p=coord(float(i*pi/2),1.03f);
        text({p.x-12,p.y-26,24,18},"S",12,pal.gold,Strong,Center);
    }
    if(!d.mode){
        std::array<V,StereoMeter::bins> trace;
        float adjust=d.autoGain?1:std::max(.03f,toGain(d.gain)*d.peak);
        for(int i=0;i<StereoMeter::bins;++i){
            float angle=float((i-60)*pi/120),dist=std::abs(i-60)/60.f;
            C c=dist>.5f?blend(pal.gold,pal.red,(dist-.5f)*2):blend(pal.mint,pal.accent,dist*2);
            float val=clamp(d.trace[i]*adjust,.0f,1.f);
            auto end=coord(angle,val);
            auto tail=coord(angle,std::min(d.peaks[i]*adjust,1.f));
            trace[i]=tail;
            if(val>.001f){
                auto split=coord(angle,val*.69f);
                line(x,y,split.x,split.y,alpha(c,93),2.3f);
                line(split.x,split.y,end.x,end.y,alpha(c,202),2.2f);
                circ(end.x,end.y,1.2f,c);
            }
        }
        if(stats.valid())dl->AddPolyline(trace.data(),int(trace.size()),alpha(pal.ink,111),0,1.3f);
    }else{
        int count=std::min({d.analysis.available(),d.analysis.rate()/11,prefs.eco?1200:3200});
        float k=radius*.96f*(d.autoGain?1/std::max(.001f,d.peak):toGain(d.gain));
        V prev{};
        for(int i=count-1;i>=0;--i){
            auto a=d.analysis.sample(i);
            float left=-a.side(),mid=a.mid();
            if(!xy&&mid<0){left=-left;mid=-mid;}
            float norm=std::hypot(left,mid);
            float scale=k*norm>radius?radius/norm:k;
            V p{x+scale*left,y-scale*mid};
            float weight=1-i/float(count);
            C c=std::abs(mid)<std::abs(left)?pal.gold:pal.mint;
            if(xy){
                if(i!=count-1)dl->AddLine(prev,p,alpha(c,10+int(74*weight*weight)),1.12f);
            }else if(norm*k>.6f){
                dl->AddRectFilled({p.x-.86f,p.y-.86f},{p.x+.86f,p.y+.86f},alpha(c,48+int(weight*137)));
            }
            prev=p;
        }
    }
    circ(x,y,2,pal.ink);
    string note=d.mode==0?tr("Распределение энергии","Energy distribution"):d.mode==1?
        tr("Амплитуда отсчётов","Sample amplitude"):tr("По вертикали Mid, по горизонтали Side","Vertical Mid, horizontal Side");
    if(hot(field)){
        float angle=std::atan2(mouse.x-x,y-mouse.y);
        if(angle>pi/2)angle-=float(pi);
        if(angle<-pi/2)angle+=float(pi);
        auto p=coord(angle,1.f);
        auto base=coord(angle,xy?-1.f:0.f);
        line(base.x,base.y,p.x,p.y,alpha(pal.ink,182),1.6f);
        note=fmt(tr("Угол   %+.1f°    ·    %s","Angle   %+.1f°    ·    %s"),angle*180/pi,
                 std::abs(angle)>pi/4?tr("Преобладает Side","Side dominates"):tr("Преобладает Mid","Mid dominates"));
    }
    text(b.foot(23),note,12.5f,pal.muted,Regular,Center);
    unclip();
}
void Studio::imageStats(R rect,const StereoMeter::Stats& s){
    box(rect,pal.head,6);
    auto b=rect.pad(12,9);
    auto& d=imaging;
    float col=std::round(b.w/3);
    auto item=[&](int i,const char* label,string value,C c,string_view tip){
        auto r=b.sub(i*col,0,col,b.h-41);
        text(r.top(18),label,12.1f,pal.muted,Strong,Center);
        text(r.foot(r.h-18),value,b.h>107?22:19,c,Mono,Center);
        if(i>0)box(r.left(1).pad(0,3),pal.border);
        hint(r,tip);
    };
    float corr=s.correlation();
    item(0,tr("Корреляция","Correlation"),s.validPair()?fmt("%+.2f",corr):"—",
        corr<0?pal.red:corr<.25?pal.gold:pal.mint,tr("Связь левого и правого канала. Отрицательные значения указывают на потери в моно",
        "Relationship between left and right. Negative values indicate cancellation in mono"));
    item(1,"Side",s.valid()?fmt("%.1f%%",s.sidePercent()):"—",pal.accent,
        tr("Доля мощности Side в общей мощности Mid и Side","Side energy as a fraction of total Mid and Side energy"));
    float loss=s.monoDb();
    item(2,tr("Моно, дБ","Mono, dB"),!s.valid()?"—":loss<-120?"−∞":fmt("%.1f",std::min(loss,0.f)),loss<-6?pal.gold:pal.blue,
        tr("Уровень (L + R) / 2 относительно стерео RMS","Level of (L + R) / 2 relative to stereo RMS"));
    auto ratio=b.foot(30);
    text(ratio.left(16),"L",12,pal.text,Mono);
    text(ratio.end(16),"R",12,pal.text,Mono,Right);
    auto scale=ratio.pad(22,0).top(5).shift(0,12);
    box(scale,pal.control,3);
    float off=scale.cx()+scale.w*.5f*s.balance();
    if(s.valid()){
        box({std::min(scale.cx(),off),scale.y,std::abs(scale.cx()-off),5},pal.blue,2);
        circ(off,scale.cy(),4.4f,pal.ink);
    }
    for(int i=-3;i<=3;++i){
        float x=scale.cx()+scale.w*i*.125f;
        line(x,scale.y-5,x,scale.y-1,i?pal.faint:pal.text);
    }
    hint(ratio,fmt(tr("Баланс энергии %+.1f%%   ·   L %.1f   R %.1f dBFS   ·   %d Гц","Energy balance %+.1f%%   ·   L %.1f   R %.1f dBFS   ·   %d Hz"),
        100*s.balance(),toDb(s.rmsL()),toDb(s.rmsR()),d.analysis.rate()));
}
}
