#include "fades.hpp"
namespace ml::fade {
namespace {
double before(const Clip& c){
    auto excess=(c.src->duration()-c.offset)/c.speed-c.duration;
    return std::max(0.,c.reverse?excess:c.offset/c.speed);
}
double after(const Clip& c){
    auto excess=(c.src->duration()-c.offset)/c.speed-c.duration;
    return std::max(0.,c.reverse?c.offset/c.speed:excess);
}
void trim(const Clip& old,Clip& c,double lo,double hi,const Timebase& time){
    c.offset=old.offset+(old.reverse?old.end()-hi:lo-old.start)*old.speed;
    c.start=lo;c.duration=hi-lo;
    if(lo!=old.start||hi!=old.end())
        c.trimEnvelopes(time.between(old.start,lo),time.spanBeats(old.start,old.duration));
    c.constrain();
}
}
bool available(const Clip& c){return c.src&&!c.midi&&c.speed>0&&c.duration>minSpan;}
bool paired(const Clip& a,const Clip& b,int rate){
    if(!a.fadeOut||!b.fadeIn||a.sessionOnly||b.sessionOnly||a.start>b.start||a.end()>b.end())return false;
    double d=a.end()-b.start,tolerance=std::max(1.1/rate,d*1.e-7);
    return d>0&&std::abs(a.fadeOut-d)<tolerance&&std::abs(b.fadeIn-d)<tolerance;
}
Bounds bounds(const Clip& a,const Clip& b,const Options& set,int rate){
    if(!available(a))return {};
    if(set.mode!=Mode::Join)return {a.start,a.end(),set.mode==Mode::In?a.start:a.end()};
    if(!available(b)||a.id==b.id||a.start>b.start||a.sessionOnly||b.sessionOnly)return {};
    if(set.slide){
        auto len=std::min(a.duration,b.duration);
        return {std::max(0.,a.end()-len),a.end(),a.end()};
    }
    const double min=std::max(minSpan,1./rate);
    double lo=std::max({a.start,b.start-before(b),0.}),hi=std::min(b.end(),a.end()+after(a));
    if(hi-lo<min-1.e-9)return {};
    return {lo,hi,(a.end()+b.start)*.5};
}
Options initial(const Clip& a,const Clip& b,Mode mode,int rate){
    Options o;o.mode=mode;
    if(mode!=Mode::Join){
        bool in=mode==Mode::In;
        o.a=a.edgeCurve(in);o.bendA=(in?a.inShape:a.outShape).bend;
        float len=(in?a.fadeIn:a.fadeOut)*1000;
        o.lengthMs=len>0?len:float(std::min(.01,a.duration*.2)*1000.);
    }else{
        double original=a.end()-b.start;
        if(original>minSpan)o.lengthMs=float(original*1000);
        else if(a.src==b.src&&std::abs(a.sourceAt(a.duration)-b.sourceAt(0))<.0001){
            o.a=o.b=Curve::Smooth;o.lengthMs=4;
        }
        if(paired(a,b,rate)){
            o.a=a.edgeCurve(false);o.b=b.edgeCurve(true);
            o.bendA=a.outShape.bend;o.bendB=b.inShape.bend;
            o.linked=o.a==o.b&&std::abs(o.bendA+o.bendB)<1.e-5f;
        }
        if(bounds(a,b,o,rate).maximum()<std::max(minSpan,1./rate))o.slide=true;
    }
    o.lengthMs=std::min(o.lengthMs,float(bounds(a,b,o,rate).maximum()*1000));
    return o;
}
Preview prepare(const Clip& a,const Clip& b,const Options& o,const Timebase& time,int rate){
    Preview p;
    const auto space=bounds(a,b,o,rate);
    double d=clamp(double(finite(o.lengthMs))*.001,0.,space.maximum());
    if(!available(a)||!space.maximum())return p;
    p.a=a;
    if(o.mode!=Mode::Join){
        bool in=o.mode==Mode::In;
        p.a.fade(in,float(d),o.a,o.bendA);
        p.from=in?a.start:a.end()-d;p.to=p.from+d;
    }else{
        if(d<minSpan-1.e-9||d<1./rate-1.e-9)return p;
        p.b=b;
        if(o.slide){
            p.from=a.end()-d;p.to=a.end();
            p.b.moveTo(p.from,time);
        }else{
            // Preserve absolute source time and the outside boundaries of the pair.
            const auto ideal=space.middle+finite(o.shiftMs)*.001-d*.5;
            p.from=clamp(ideal,space.left,std::max(space.left,space.right-d));
            p.to=p.from+d;
            trim(a,p.a,a.start,p.to,time);
            trim(b,p.b,p.from,b.end(),time);
        }
        p.a.fade(false,float(d),o.a,o.bendA);
        p.b.fade(true,float(d),o.linked?o.a:o.b,o.linked?-o.bendA:o.bendB);
        if(std::abs(p.a.end()-p.to)>1.e-6||std::abs(p.b.start-p.from)>1.e-6)return p;
    }
    p.valid=true;
    return p;
}
Frame source(const Clip& c,double absolute){
    if(!c.src||absolute<c.start||absolute>=c.end())return {};
    double index=c.sourceAt(absolute-c.start)*c.src->rate;
    const auto i=int64_t(std::floor(index));
    float f=float(index-i);
    return (*c.src)[i]*(1-f)+(*c.src)[i+1]*f;
}
void measure(Preview& p,Mode mode,int rate){
    p.peak=p.rms=p.correlation=0;
    p.measured=false;
    if(!p.valid||p.length()<=0)return;
    const int n=clamp(int(std::min(8192.,std::ceil(p.length()*rate))),1,8192);
    double aa=0,ab=0,bb=0,rms=0;
    const float ga=toGain(p.a.gain),gb=toGain(p.b.gain);
    for(int i=0;i<n;++i){
        double t=p.from+(p.length()*i)/n;
        auto left=source(p.a,t)*ga;
        auto right=mode==Mode::Join?source(p.b,t)*gb:Frame{};
        aa+=left.l*left.l+left.r*left.r;
        bb+=right.l*right.l+right.r*right.r;
        ab+=left.l*right.l+left.r*right.r;
        auto x=left*p.a.envelope(t-p.a.start)+right*p.b.envelope(t-p.b.start);
        p.peak=std::max(p.peak,x.peak());
        rms+=x.l*x.l+x.r*x.r;
    }
    p.rms=float(std::sqrt(rms/(2*n)));
    if(aa*bb>1.e-16){
        p.correlation=clamp(float(ab/std::sqrt(aa*bb)),-1.f,1.f);
        p.measured=true;
    }
}
Curve suggest(const Preview& p){
    return p.measured&&p.correlation>.55f?Curve::Smooth:Curve::EqualSmooth;
}
void commit(Track& track,const Preview& p,Mode mode){
    auto* a=track.find(p.a.id);
    auto* b=mode==Mode::Join?track.find(p.b.id):nullptr;
    if(!p.valid||!a||track.frozen||(mode==Mode::Join&&!b))
        throw Error(tr("Не удалось применить фейды","Could not apply fades"));
    *a=p.a;
    if(b)*b=p.b;
    track.sort();
}
double zero(const Clip& c,double at,int rate,double radius){
    if(!available(c)||at<c.start||at>c.end()||radius<=0||rate<1)return at;
    const auto first=int64_t(std::floor((c.start+minSpan)*rate))+1;
    const auto last=int64_t(std::ceil((c.end()-minSpan)*rate))-1;
    int64_t lo=std::max(first,int64_t(std::ceil((at-radius)*rate)));
    int64_t hi=std::min(last,int64_t(std::floor((at+radius)*rate)));
    if(lo>hi)return at;
    Frame before=source(c,double(lo-1)/rate);
    double best=1.e30,found=at;
    // Favor near-zero boundaries in both channels. A pure DC offset has
    // no crossing and intentionally leaves the exact cursor untouched.
    for(int64_t i=lo;i<=hi;i++){
        double t=double(i)/rate;
        Frame next=source(c,t);
        auto crosses=[](float x,float y){return (x!=y&&x*y<=0);};
        if(crosses(before.l,next.l)||crosses(before.r,next.r)){
            auto cost=std::max(before.peak(),next.peak())+.4*(before+next).peak()
                      +std::abs(t-at)/radius*std::max(.0001f,c.src->peak)*.22;
            if(cost<best){best=cost;found=t;}
        }
        before=next;
    }
    return found;
}
}
