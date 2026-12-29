#include "dsp.hpp"
#include "parallel.hpp"
#include <numeric>
#include "quality.hpp"
#include "instruments.hpp"
#include "space.hpp"
#include "spectral.hpp"
#include "limiting.hpp"

namespace ml {
Coeff Coeff::design(FilterType type,float freq,float gain,float q,int sr) {
    double omega=2*pi*clamp<double>(freq,5.,.489*sr)/sr;
    double co=std::cos(omega),si=std::sin(omega);
    double A=std::exp2(double(gain)/12.041199826559248);
    double alpha=si/(2*std::max(.08,double(q)));
    double v=2*std::sqrt(A)*alpha;
    auto norm=[](double b0,double b1,double b2,double a0,double a1,double a2){
        return Coeff{b0/a0,b1/a0,b2/a0,a1/a0,a2/a0};
    };
    switch(type){
    case FilterType::LowShelf:
        return norm(A*((A+1)-(A-1)*co+v),2*A*((A-1)-(A+1)*co),A*((A+1)-(A-1)*co-v),
                    (A+1)+(A-1)*co+v,-2*((A-1)+(A+1)*co),(A+1)+(A-1)*co-v);
    case FilterType::HighShelf:
        return norm(A*((A+1)+(A-1)*co+v),-2*A*((A-1)+(A+1)*co),A*((A+1)+(A-1)*co-v),
                    (A+1)-(A-1)*co+v,2*((A-1)-(A+1)*co),(A+1)-(A-1)*co-v);
    case FilterType::LowPass:return norm(.5*(1-co),1-co,.5*(1-co),1+alpha,-2*co,1-alpha);
    case FilterType::HighPass:return norm(.5*(1+co),-1-co,.5*(1+co),1+alpha,-2*co,1-alpha);
    case FilterType::Notch:return norm(1,-2*co,1,1+alpha,-2*co,1-alpha);
    case FilterType::BandPass:return norm(alpha,0,-alpha,1+alpha,-2*co,1-alpha);
    default:return norm(1+alpha*A,-2*co,1-alpha*A,1+alpha/A,-2*co,1-alpha/A);
    }
}
float Coeff::response(float freq,int rate)const{
    const auto z=std::polar(1.,-2*pi*freq/rate);
    return toDb(float(std::abs((b0+b1*z+b2*z*z)/(1.+a1*z+a2*z*z))));
}
float eqResponse(const Slot& m,float freq,int rate,int channel) {
    float db=0;
    if(m.type==Fx::Eq){
        for(int i=0;i<bands;++i){
            auto* p=m.p.data()+i*eqStride;
            if(p[5]<.5f||(int(p[4])&&channel&&int(p[4])!=channel))continue;
            if(int(p[3])<=2&&std::abs(p[1])<.001f)continue;
            db+=Coeff::design(FilterType(int(p[3])),p[0],p[1],p[2],rate).response(freq,rate);
        }
    }else if(m.type==Fx::Graphic) {
        for(int i=0;i<20;++i)if(std::abs(m.p[i])>.001f)
            db+=Coeff::design(FilterType::Bell,graphicHz[i],m.p[i],2.65f,rate).response(freq,rate);
    }else if(m.type==Fx::Filter){
        db=(Coeff::design(FilterType::HighPass,m.p[0],0,m.p[2],rate).response(freq,rate)
           +Coeff::design(FilterType::LowPass,m.p[1],0,m.p[2],rate).response(freq,rate))*float(int(m.p[3]/12));
    }else if(m.type==Fx::Tilt) {
        db=Coeff::design(FilterType::LowShelf,m.p[1],-m.p[0],.707f,rate).response(freq,rate)
          +Coeff::design(FilterType::HighShelf,m.p[1],m.p[0],.707f,rate).response(freq,rate);
    }
    return db;
}
float transferDb(float level,float threshold,float ratio,float knee){
    const float d=level-threshold,slope=1.f/ratio-1;
    if(knee>.001f&&std::abs(d)<knee*.5f){
        const auto x=d+knee*.5f;return slope*x*x/(2*knee);
    }
    return d<=0?0:d*slope;
}
namespace {
inline float coef(float time,int rate){return 1.f-std::exp(-1000.f/(std::max(.01f,time)*rate));}
inline float lowCoeff(float frequency,int rate){return 1.f-std::exp(-float(2*pi)*frequency/rate);}
inline float follow(float& value,float target,float up,float down){
    value+=(target-value)*(target>value?up:down);return value;
}
inline Frame stereo(Frame x,float width) {
    auto m=x.mid(),s=x.side()*width;return {m+s,m-s};
}
inline float soft(float x,float edge) {
    if(edge<=.0001f)return clamp(x,-1.f,1.f);
    auto a=std::abs(x),k=1-edge;
    return a<=k?x:std::copysign(k+edge*std::tanh((a-k)/edge),x);
}
Coeff allpass(const Coeff& c){return {c.a2,c.a1,1,c.a1,c.a2};}
struct LR4 {
    // Cascaded Butterworth low-passes. Subtraction from the matching
    // all-pass yields the complementary LR4 high-pass. Every lower branch
    // receives the phase shift of each subsequent crossover as well.
    struct Split { Filter low1,low2,phase,earlier[2]; } split[3];
    void tune(const Slot& m,int rate){
        for(int i=0;i<3;++i){
            auto& stage=split[i];
            auto c=Coeff::design(FilterType::LowPass,m.p[i],0,.70710678118f,rate);
            stage.low1.c=stage.low2.c=c;
            stage.phase.c=stage.earlier[0].c=stage.earlier[1].c=allpass(c);
        }
    }
    std::array<Frame,4> next(Frame sample){
        std::array<Frame,4> x;
        for(int i=0;i<3;++i){
            auto& s=split[i];
            for(int j=0;j<i;++j)x[j]=s.earlier[j].next(x[j]);
            x[i]=s.low2.next(s.low1.next(sample));
            sample=s.phase.next(sample)-x[i];
        }
        x[3]=sample;
        return x;
    }
};
struct BandProcessor {
    LR4 audio,key;
    BandLevels display;
    float envelope[4]{},energy[4]{};
    float run(const Slot& m,int rate,std::span<Frame> data,const Frame* side,float& mix){
        display={};display.id=m.id;
        audio.tune(m,rate);
        if(side)key.tune(m,rate);
        float a[4],r[4];
        bool solo=false;
        for(int i=0;i<4;++i){
            const auto* p=m.p.data()+bandOffset(i);
            a[i]=coef(p[2],rate);r[i]=coef(p[3],rate);
            solo|=p[10]>.5f;
        }
        const float k=coef(12,rate),step=(m.mix-mix)/data.size();
        const bool delta=m.p[3]>.5f;
        float reduction=0;
        for(size_t j=0;j<data.size();++j){
            auto parts=audio.next(data[j]);
            auto detection=side?key.next(side[j]):parts;
            Frame wet{},dry{};
            for(int i=0;i<4;++i){
                auto* p=m.p.data()+bandOffset(i);
                auto v=parts[i],d=detection[i];
                float detector=d.peak();
                energy[i]+=k*((d.l*d.l+d.r*d.r)*.5f-energy[i]);
                int mode=int(p[8]);
                if(mode==1)detector=std::sqrt(std::max(0.f,energy[i]));
                display.levels[i]=std::max(display.levels[i],detector);
                float level=toDb(detector);
                float target=mode<2?-transferDb(level,p[0],p[1],p[4]):-transferDb(-level,-p[0],p[1],p[4]);
                float amount=follow(envelope[i],std::min(p[7],target),a[i],r[i]);
                if(p[9]>=.5f)amount=0;
                if(mode==3)amount=-amount;
                if(std::abs(amount)>std::abs(display.changes[i]))display.changes[i]=-amount;
                dry+=v;
                if((solo&&p[10]<.5f)||p[9]>1.5f)continue;
                reduction=std::max(amount,reduction);
                Frame shaped=p[9]>.5f?v:stereo(v,p[6]*.01f)*toGain(p[5]-amount);
                wet+=delta?shaped-v:shaped;
            }
            mix+=step;
            data[j]=delta?wet*mix:dry+(wet-dry)*mix;
        }
        mix=m.mix;
        return reduction;
    }
};
struct Splitter {
    Frame lo{},mid{};
    std::array<Frame,3> next(Frame x,float low,float high){
        lo+=(x-lo)*low;mid+=(x-mid)*high;
        return {lo,mid-lo,x-mid};
    }
};
}
int latencyOf(const Slot& m,int rate) {
    if(!m.enabled)return 0;
    if(m.type==Fx::Spectral)return spectral::size(m);
    if(m.type==Fx::Convolution)return m.impulse&&!m.impulse->missing()?impulseLatency:0;
    if(int taps=linearLength(m))return partition+taps/2;
    if(m.type==Fx::Limiter)return limiting::latency(m,rate);
    if(int n=oversample(m);n>1)return RateMultiplier::latency(n);
    if(m.type==Fx::Plugin&&m.plugin)return m.plugin->latency();
    return 0;
}
struct Processor::State {
    Fx type;
    int rate{},latency{};
    DelayLine align,tape;
    std::array<DelayLine,8> room;
    std::array<Frame,8> memory{};
    std::array<Filter,20> filters{};
    int filterCount{};
    std::array<float,maxParams> last{};
    std::unique_ptr<spectral::Dynamics> spectralDynamics;
    std::unique_ptr<SpaceProcessor> space;
    std::unique_ptr<Synth> synth;
    std::unique_ptr<BandProcessor> band;
    std::unique_ptr<Fir> fir;
    std::unique_ptr<RateMultiplier> up;
    std::unique_ptr<limiting::Processor> limiter;
    Splitter split;
    float env[4]{},control[4]{},gr{},mix{};
    int counter{};
    double phase{};
    bool changed{true};
    State(const Slot& m,int sr,shared_ptr<const FirKernel> kernel):type(m.type),rate(sr),latency(latencyOf(m,sr)),align(type==Fx::Limiter?0:latency),mix(m.mix){
        if(type==Fx::Spectral)spectralDynamics=std::make_unique<spectral::Dynamics>(m,sr);
        if(type==Fx::Convolution||type==Fx::Echo)space=std::make_unique<SpaceProcessor>(m,sr);
        if(type==Fx::Poly)synth=std::make_unique<Synth>(sr);
        if(type==Fx::FourBand)band=std::make_unique<BandProcessor>();
        if(linearLength(m))fir=std::make_unique<Fir>(kernel?std::move(kernel):make_shared<FirKernel>(m,sr));
        if(type==Fx::Limiter)limiter=std::make_unique<limiting::Processor>(m,sr);
        else if(int n=oversample(m);n>1)up=std::make_unique<RateMultiplier>(n);
        if(type==Fx::Delay)tape.resize(sr*2+2);
        if(type==Fx::Chorus)tape.resize(sr/10+1);
        if(type==Fx::Room){
            tape.resize(sr/5+2);
            for(auto& d:room)d.resize(int(sr*.09)+1);
        }
    }
    void reset() {
        if(spectralDynamics)spectralDynamics->reset();
        if(space)space->reset();
        if(synth)synth->reset();
        if(band)*band={};
        if(fir)fir->reset();
        if(up)up->reset();
        align.clear();tape.clear();for(auto& r:room)r.clear();
        memory.fill({});filters.fill({});if(limiter)limiter->reset();split={};
        std::fill_n(env,4,0.f);std::fill_n(control,4,0.f);
        gr=0;phase=0;counter=0;changed=true;
    }
    void tune(const Slot& m) {
        if(!changed&&m.p==last)return;
        changed=false;last=m.p;filterCount=0;
        auto& p=m.p;
        auto add=[&](FilterType t,float freq,float gain,float q,int mode=0){
            auto& x=filters[filterCount++];
            x.c=Coeff::design(t,freq,gain,q,rate*oversample(m));x.mode=mode;
        };
        switch(type){
        case Fx::Eq:
            for(int i=0;i<bands;++i){
                auto* a=p.data()+i*eqStride;
                if(a[5]<.5f || (a[3]<3&&std::abs(a[1])<.001f)) continue;
                add(FilterType(int(a[3])),a[0],a[1],a[2],int(a[4]));
            }break;
        case Fx::Graphic:
            for(int i=0;i<20;++i)if(std::abs(p[i])>.0001f)add(FilterType::Bell,graphicHz[i],p[i],2.65f);
            break;
        case Fx::Filter:
            for(int i=0;i<int(p[3]/12);++i){add(FilterType::HighPass,p[0],0,p[2]);add(FilterType::LowPass,p[1],0,p[2]);}
            break;
        case Fx::Tilt:add(FilterType::LowShelf,p[1],-p[0],.707f);add(FilterType::HighShelf,p[1],p[0],.707f);break;
        case Fx::Rotate:
            for(int i=0;i<int(p[2]);++i){
                auto& f=filters[filterCount++];
                f.c=allpass(Coeff::design(FilterType::LowPass,p[0],0,p[1],rate));f.mode=int(p[3]);
            }
            break;
        case Fx::Dynamic:add(FilterType::BandPass,p[0],0,p[1]);filters[1].c=filters[0].c;break;
        case Fx::DeEss:add(FilterType::HighPass,p[0],0,.707f);filters[1].c=filters[0].c;break;
        case Fx::Exciter:case Fx::Bass:add(FilterType::HighPass,p[0],0,.707f);break;
        case Fx::Utility:if(p[4]>.5f)add(FilterType::HighPass,12,0,.707f);break;
        default:break;
        }
    }
    bool run(const Slot& m,std::span<Frame> x,const BlockContext& ctx);
};
Processor::Processor(const Slot& m,int sr,shared_ptr<const FirKernel> kernel):s(std::make_unique<State>(m,sr,std::move(kernel))){}
Processor::~Processor()=default;
void Processor::reset(){s->reset();}
int Processor::latency()const{return s->latency;}
Fx Processor::type()const{return s->type;}
bool Processor::matches(const Slot& m,int rate)const{
    return s->type==m.type&&s->rate==rate&&(!s->limiter||s->limiter->matches(m))&&(!s->space||s->space->matches(m,rate));
}
float Processor::reduction()const{return s->gr;}
const BandLevels* Processor::meters()const{return s->band?&s->band->display:nullptr;}
bool Processor::process(const Slot& m,std::span<Frame> x,const BlockContext& ctx){
    if(x.empty()||!m.enabled)return true;
    s->gr=0;
    if(s->band){s->gr=s->band->run(m,s->rate,x,ctx.side,s->mix);return true;}
    if(s->limiter){s->gr=s->limiter->process(m,x,ctx.scope);return true;}
    std::array<Frame,blockMax> dry;
    bool blend=m.mix!=1||s->mix!=1;
    if(blend||s->latency)for(size_t i=0;i<x.size();++i)dry[i]=s->align.tick(x[i]);
    if(!s->run(m,x,ctx)){
        if(s->latency)std::copy_n(dry.begin(),x.size(),x.begin());
        return false;
    }
    if(blend){
        auto step=(m.mix-s->mix)/x.size();
        for(size_t i=0;i<x.size();++i){
            s->mix+=step;x[i]=dry[i]+(x[i]-dry[i])*s->mix;
        }
        s->mix=m.mix;
    }
    return true;
}
bool Processor::State::run(const Slot& m,std::span<Frame> x,const BlockContext& ctx){
    const auto& p=m.p;
    if(spectralDynamics){gr=spectralDynamics->process(m,x,ctx.side,ctx.scope);return true;}
    if(space){space->process(m,x,ctx.bpm,ctx.side);return true;}
    if(synth){synth->play(m,x,ctx.notes,ctx.midiOffset,ctx.bpm);return true;}
    if(fir){fir->process(x,ctx.kernel);return true;}
    auto nonlinear=[&](const auto& shape){
        if(up)up->process(x,shape);
        else for(auto& y:x)y=shape(y);
    };
    tune(m);
    switch(type) {
    case Fx::Rotate:case Fx::Eq:case Fx::Graphic:case Fx::Filter:case Fx::Tilt:
        for(int i=0;i<filterCount;++i)for(auto& y:x)y=filters[i].next(y);
        break;
    case Fx::Comp:{
        float a=coef(p[2],rate),r=coef(p[3],rate),makeup=toGain(p[5]);
        for(size_t i=0;i<x.size();++i){
            auto side=ctx.side?ctx.side[i]:x[i];
            float target=-transferDb(toDb(side.peak()),p[0],p[1],p[4]);
            float d=follow(env[0],target,a,r);gr=std::max(gr,d);x[i]=x[i]*(makeup*toGain(-d));
        }
    }break;
    case Fx::Multiband:case Fx::Imager:{
        float lo=lowCoeff(p[0],rate),hi=lowCoeff(p[1],rate),a=coef(p[6],rate),r=coef(p[7],rate);
        for(auto& y:x) {
            auto parts=split.next(y,lo,hi);Frame result{};
            for(int i=0;i<3;++i){
                auto v=parts[i];
                if(type==Fx::Imager)result+=stereo(v,p[i+2]*.01f);
                else{
                    float d=follow(env[i],-transferDb(toDb(v.peak()),p[2+i],p[5],4),a,r);
                    gr=std::max(gr,d);
                    if(p[11]<.5f||int(p[11])==i+1)result+=v*toGain(p[i+8]-d);
                }
            }
            y=result;
        }
    }break;
    case Fx::Gate:{
        float a=coef(p[2],rate),r=coef(p[4],rate),threshold=toGain(p[0]),closed=toGain(p[1]);
        for(size_t i=0;i<x.size();++i){
            auto peak=(ctx.side?ctx.side[i]:x[i]).peak();
            if(peak>=threshold)counter=int(rate*p[3]*.001f);
            float gain=follow(env[0],counter>0?1.f:closed,a,r);
            if(counter>0)--counter;
            x[i]=x[i]*gain;gr=std::max(gr,-toDb(gain));
        }
    }break;
    case Fx::Dynamic:case Fx::DeEss:{
        bool dyn=type==Fx::Dynamic;
        float a=coef(p[dyn?4:3],rate),r=coef(p[dyn?5:4],rate);
        for(size_t i=0;i<x.size();++i){
            auto& y=x[i];
            auto band=filters[0].next(y);
            auto detector=ctx.side?filters[1].next(ctx.side[i]):band;
            float above=std::max(0.f,toDb(detector.peak())-p[dyn?2:1]);
            float target=dyn?p[3]*clamp(above/12.f,0.f,1.f):-std::min(p[2],above*.8f);
            auto d=follow(env[0],std::abs(target),a,r);gr=std::max(gr,d);
            y+=band*(toGain(dyn&&p[3]>0?d:-d)-1.f);
        }
    }break;
    case Fx::Transient:{
        float fast=coef(1,rate),slow=coef(p[2],rate),fall=coef(19,rate);
        for(auto& y:x){
            auto quick=follow(env[0],y.peak(),fast,fall);
            auto body=follow(env[1],y.peak(),slow*3,slow);
            float attack=clamp((quick-body)/(.001f+quick),0.f,1.f);
            float sustain=clamp((body-quick)/(.001f+body),0.f,1.f);
            y=y*toGain(.12f*(attack*p[0]+sustain*p[1]));
        }
    }break;
    case Fx::Saturate:{
        auto k=toGain(p[0]),bias=p[1]*.005f,offset=std::tanh(bias),g=toGain(p[2]);
        auto sat=[&](float v){return (std::tanh(v*k+bias)-offset)*g;};
        nonlinear([&](Frame y){return Frame{sat(y.l),sat(y.r)};});
    }break;
    case Fx::Exciter:{
        auto k=toGain(p[1]),amount=p[2]*.01f;
        nonlinear([&](Frame y){
            auto part=filters[0].next(y);
            y.l+=amount*(std::tanh(part.l*k)-part.l);
            y.r+=amount*(std::tanh(part.r*k)-part.r);
            return y;
        });
    }break;
    case Fx::Stereo:{
        float mid=toGain(p[1]),side=toGain(p[2])*p[0]*.01f,pan=p[3]*.01f;
        for(auto& y:x) {
            float a=y.mid()*mid,b=y.side()*side;
            y={(a+b)*std::min(1.f,1-pan),(a-b)*std::min(1.f,1+pan)};
        }
    }break;
    case Fx::Bass:
        for(auto& y:x){
            float d=(filters[0].next(y).side()-y.side())*p[1]*.01f;
            y.l+=d;y.r-=d;
        }break;
    case Fx::Clipper:{
        auto ceiling=toGain(p[1]),drive=toGain(p[0])/ceiling,edge=p[2]*.01f;
        nonlinear([&](Frame y){return Frame{soft(y.l*drive,edge)*ceiling,soft(y.r*drive,edge)*ceiling};});
    }break;
    case Fx::Utility:{
        auto gain=toGain(p[0]);
        Frame mul{p[1]>.5f?-gain:gain,p[2]>.5f?-gain:gain};
        for(auto& y:x){
            if(filterCount)y=filters[0].next(y);
            y=y*mul;if(p[3]>.5f)std::swap(y.l,y.r);
        }
    }break;
    case Fx::Delay:{
        float feedback=p[1]*.01f,f=lowCoeff(p[2],rate),cross=p[3]*.01f;
        int delay=int(p[0]*.001f*rate);
        for(auto& y:x){
            auto v=tape.read(delay);
            memory[0]+=(v-memory[0])*f;auto u=memory[0];
            tape.push(y+(u*(1-cross)+Frame{u.r,u.l}*cross)*feedback);
            y=v;
        }
    }break;
    case Fx::Room:{
        const float k=rate*(.55f+p[0]*.007f),decay=.35f+.00625f*p[1],damp=.93f-p[2]*.0087f;
        int length[8];constexpr float scale[]={.0297f,.0331f,.0367f,.0393f,.0421f,.0467f,.0497f,.0531f};
        for(int i=0;i<8;++i)length[i]=int(k*scale[i]);
        for(auto& y:x){
            auto z=tape.read(int(rate*p[3]*.001));tape.push(y);
            Frame total{};
            for(int i=0;i<8;++i){
                auto v=room[i].read(length[i]);memory[i]+=(v-memory[i])*damp;total+=memory[i];
            }
            for(int i=0;i<8;++i){
                auto feed=total*.25f-memory[i];
                if(i&1)std::swap(feed.l,feed.r);
                room[i].push((i%3?z:Frame{z.r,z.l})*float((i&2)?-1:1)+feed*decay);
            }
            y=stereo(total*.25f,p[4]*.01f);
        }
    }break;
    case Fx::Chorus:case Fx::Phaser:case Fx::Tremolo:{
        for(auto& y:x){
            auto wave=float(std::sin(phase)),offset=float(std::cos(phase));
            if(type==Fx::Chorus){
                float depth=p[1]*.001f*rate,d=p[2]*.001f*rate;
                Frame wet{tape.interpolated(d+depth*(.5f+.5f*wave)).l,tape.interpolated(d+depth*(.5f+.5f*offset)).r};
                tape.push(y);y=wet;
            }else if(type==Fx::Phaser){
                auto freq=clamp(p[1]*std::exp2(wave*p[2]*.02f),20.f,rate*.44f);
                float t=std::tan(float(pi)*freq/rate),a=(1-t)/(1+t);
                for(int s=0;s<4;++s){
                    auto v=memory[s]-y*a;memory[s]=y+v*a;y=v;
                }
            }else{
                float d=p[1]*.005f,st=p[2]*.01f;
                y=y*Frame{1-d+d*wave,1-d+d*std::lerp(wave,-wave,st)};
            }
            phase+=2*pi*p[0]/rate;if(phase>=2*pi)phase-=2*pi;
        }
    }break;
    case Fx::Crush:{
        auto scale=std::exp2(p[0]-1);
        for(auto& y:x){
            if(counter<=0){
                memory[0]={std::round(y.l*scale)/scale,std::round(y.r*scale)/scale};
                counter=int(p[1]);
            }
            --counter;y=memory[0];
        }
    }break;
    case Fx::Plugin:return m.plugin&&m.plugin->process(x.data(),int(x.size()),ctx.frame,ctx.bpm,ctx.notes,ctx.offline,ctx.changes,ctx.side,ctx.clock);
    default:break;
    }
    return true;
}
void Rack::build(const Bus& b,int rate,const Rack* reuse,int upstream,bool synthOnly,Id parent,int branch){
    instruments=synthOnly;
    latency=0;nodes.clear();path.clear();
    if(b.bypass&&!instruments)return;
    if(!parent){nodes.reserve(b.fx.size());path.reserve(b.fx.size());}
    for(size_t i=0;i<b.fx.size();++i){
        const auto& m=b.fx[i];
        if(m.type==Fx::Arp||(m.type==Fx::Poly)!=instruments)continue;
        if(parent?(m.parent!=parent||m.branch!=branch||!m.branchable()):m.parent!=0)continue;
        auto& step=path.emplace_back();step.id=m.id;step.slot=int(i);
        if(!m.enabled)continue;
        if(m.type==Fx::Parallel){
            const ParallelUnit* before=nullptr;
            if(reuse)for(auto& old:reuse->path)if(old.id==m.id)before=old.group.get();
            step.group=make_shared<ParallelUnit>(b,m,rate,before,upstream+latency);
            latency+=step.group->latency;
            if(int64_t(latency)+upstream>int64_t(rate)*60)throw Error(tr("Слишком большая задержка цепи","Rack latency exceeds one minute"));
            continue;
        }
        step.node=int(nodes.size());
        // Static FIR kernels are prepared here, outside the audio callback.
        // Parameter lanes need direct coefficient updates on every block.
        const bool direct=linearLength(m)&&phaseAutomated(m,b);
        int lag=direct?0:latencyOf(m,rate);
        if(int64_t(latency)+lag+upstream>int64_t(rate)*60)
            throw Error(tr("Слишком большая задержка цепи","Rack latency exceeds one minute"));
        const Node* prior=nullptr;
        if(reuse)for(auto& prev:reuse->nodes)if(prev.id==m.id&&prev.proc->latency()==lag&&prev.proc->matches(m,rate)){prior=&prev;break;}
        Node node{m.id,prior?prior->proc:nullptr,m.sidechain,{},{}};
        for(auto& lane:b.lanes){
            if(lane.target!=Target::Parameter||!lane.enabled||lane.slot!=m.id||lane.points.empty())continue;
            if(m.type==Fx::Plugin){
                if(lane.pluginName.empty())continue;
            }else if(lane.param<0||lane.param>=int(device(m.type).args.size())||(m.type==Fx::Limiter&&lane.param==3))continue;
            node.bindings.push_back({{&lane},nullptr,lane.param});
        }
        for(const auto& map:b.macros.mappings){
            if(!map.on||map.slot!=m.id||!map.valid(m)||(map.arg>=0&&b.directLane(m.id,map.arg)))continue;
            LaneCursor control;
            control.bind(b.lane(Target::Macro,0,map.macro));
            if(control||b.macros.drives(firstMacroTarget+map.macro)||(m.type==Fx::Plugin&&map.arg>=0))
                node.bindings.push_back({control,&map,map.arg});
        }
        if(!node.bindings.empty()){
            node.active=std::make_unique<Slot>(m);
            if(m.type==Fx::Plugin)node.changes.resize(std::min<size_t>(maxEvents,node.bindings.size()));
        }
        if(!direct&&linearLength(m)){
            if(prior&&prior->kernel&&prior->kernel->params==m.p&&prior->kernel->rate==rate)
                node.kernel=prior->kernel;
            else node.kernel=make_shared<FirKernel>(m,rate);
        }
        if(!node.proc){
            if(direct){Slot copy=m;copy.phase=0;node.proc=make_shared<Processor>(copy,rate);}
            else node.proc=make_shared<Processor>(m,rate,node.kernel);
        }
        const int offset=latency+upstream;
        if(m.sidechain&&offset){
            if(prior&&prior->side==m.sidechain&&prior->sideAlign&&prior->sideAlign->size()==offset)
                node.sideAlign=prior->sideAlign;
            else node.sideAlign=make_shared<DelayLine>(offset);
        }
        nodes.emplace_back(std::move(node));
        latency+=lag;
    }
}
void Rack::reset(){
    for(auto& step:path)if(step.group)step.group->reset();
    for(auto& item:nodes){item.gainReduction=0;item.proc->reset();if(item.sideAlign)item.sideAlign->clear();}
}
void Rack::meters(std::span<BandLevels> result,int& filled)const{
    for(const auto& item:nodes)if(const auto* values=item.proc->meters()){
        if(filled>=int(result.size()))return;
        result[filled++]=*values;
    }
    for(const auto& step:path)if(step.group){
        if(filled>=int(result.size()))return;
        result[filled++]=step.group->meter;
        for(auto& lane:step.group->lanes)lane.meters(result,filled);
    }
}
float Rack::reduction()const{
    float value=0;
    for(auto& n:nodes)value=std::max(value,n.gainReduction);
    for(auto& step:path)if(step.group)value=std::max(value,step.group->reduction());
    return value;
}
namespace {
void pluginCurve(Rack::Modulation& b,const Slot& m,const Bus& bus,int64_t frame,int rate,int n,plug::Change& c,const MotionEngine* motion){
    auto* mapping=b.macro;
    c.id=mapping?mapping->pluginId:b.source.lane->pluginId;
    c.count=0;
    const bool driven=mapping&&motion&&motion->drives(firstMacroTarget+mapping->macro);
    if(!b.source&&!driven){
        c.begin=c.end=mapping->at(m,bus.macros.dials[mapping->macro].value)*.01f;
        return;
    }
    auto read=[&](int i){
        float v=b.read(m,bus,frame+i,rate,motion);
        return mapping?v*.01f:clamp(v,0.f,1.f);
    };
    c.begin=read(0);
    if(n<=1){c.end=c.begin;return;}
    size_t index=b.source.index;
    const bool legacy=m.info.kind==plug::Kind::Vst2;
    bool curve=mapping&&mapping->curve!=0;
    auto knot=[&](int sample){
        if(sample<=0||sample>=(legacy?n:n-1)||c.count>=14)return;
        int pos=c.count;
        while(pos&&c.knots[pos-1].sample>sample)--pos;
        if(pos&&c.knots[pos-1].sample==sample)return;
        for(int i=c.count;i>pos;--i)c.knots[i]=c.knots[i-1];
        c.knots[pos].sample=sample;++c.count;
    };
    // Preserve discontinuities first. A VST3 queue interpolates between
    // adjacent points, so a held value also needs a point before the step.
    bool moving=driven;
    if(b.source){
      const auto& points=b.source.lane->points;
      for(size_t j=index;j<points.size()&&c.count<14;++j){
        if(j&&points[j-1].bend!=0)curve=true;
        int64_t at=int64_t(std::ceil(points[j].t*rate-1e-8))-frame;
        if(at>=n)break;
        if(!legacy&&j&&points[j-1].hold&&c.count<=12)knot(int(at)-1);
        knot(int(at));
    }
      moving|=c.count||(index&&index<points.size()&&!points[index-1].hold&&points[index-1].value!=points[index].value);
    }
    if(moving&&(driven||curve||legacy)){
        int chunks=clamp(driven?(n+31)/32:(n+63)/64,2,14);
        for(int j=1;j<chunks;++j)knot(n*j/chunks);
    }
    for(int j=0;j<c.count;++j)c.knots[j].value=read(c.knots[j].sample);
    c.end=read(n-1);
}
// A plug-in block has only one host time signature and one PPQ origin.
// Send a new context at a tempo marker, including one inside an audio block.
int timeWindow(const BlockContext& ctx,int available){
    if(!ctx.timing||!ctx.timing->tempoMap)return available;
    auto& parts=ctx.timing->tempoMap->parts;
    double time=double(ctx.frame)/ctx.rate;
    auto p=std::upper_bound(parts.begin(),parts.end(),time,
        [](double at,const auto& part){return at<part.time;});
    if(p==parts.end())return available;
    auto delta=int64_t(std::ceil(p->time*ctx.rate))-ctx.frame;
    return int(clamp<int64_t>(delta,1,available));
}
bool hosted(Rack::Node& node,const Slot& m,std::span<Frame> data,BlockContext ctx,const Bus& bus){
    int total=0;
    for(auto& input:node.bindings){
        if(input.arg<0){
            node.active->mix=input.read(m,bus,ctx.frame+int(data.size())-1,ctx.rate,ctx.motion)*.01f;
        }else if(total<maxEvents){
            pluginCurve(input,m,bus,ctx.frame,ctx.rate,int(data.size()),node.changes[total++],ctx.motion);
        }
    }
    ctx.changes={node.changes.data(),size_t(total)};
    return node.proc->process(node.active?*node.active:m,data,ctx);
}
bool splitHost(Rack::Node& node,const Slot& m,std::span<Frame> data,const BlockContext& ctx,const Bus& bus){
    int n=int(data.size()),count=timeWindow(ctx,n);
    if(count==n)return hosted(node,m,data,ctx,bus);
    int part=0;
    for(int offset=0;offset<n;){
        MidiBuffer notes;
        int from=ctx.midiOffset+offset;
        BlockContext slice{ctx.rate,ctx.frame+offset,ctx.bpm,notes,ctx.offline,ctx.side?ctx.side+offset:nullptr,
            {},ctx.kernel,ctx.clock,0,ctx.scope,ctx.motion,ctx.timing};
        slice.refresh();
        // Keep pathological maps from monopolizing a real-time bridge.
        count=part>=7&&!ctx.offline?n-offset:timeWindow(slice,n-offset);
        for(int k=0;k<ctx.notes.count;++k){
            auto e=ctx.notes.events[k];
            if(e.sample>=from&&e.sample<from+count)notes.add(e.sample-from,e.status,e.key,e.value);
        }
        if(!hosted(node,m,data.subspan(offset,count),slice,bus))return false;
        offset+=count;++part;
    }
    return true;
}
bool modulate(Rack::Node& node,std::span<Frame> data,const BlockContext& context,const Bus& bus){
    auto& m=*node.active;
    const auto& args=device(m.type).args;
    bool ok=true;
    int resolution=(m.type==Fx::Utility||m.type==Fx::Stereo)?1:32;
    for(int start=0;start<int(data.size());){
        auto ctx=context;ctx.frame+=start;ctx.midiOffset+=start;ctx.refresh();
        if(ctx.side)ctx.side+=start;
        int count=std::min(int(data.size())-start,resolution-int(ctx.frame&(resolution-1)));
        for(auto& input:node.bindings){
            float v=input.read(m,bus,ctx.frame,ctx.rate,ctx.motion);
            if(input.arg<0)m.mix=v*.01f;
            else{
                auto& def=args[input.arg];
                m.p[input.arg]=def.safe(def.step>=1?std::round(v):v);
            }
            if(count>1&&input.source){
                double next=input.source.nextTime()*ctx.rate-double(ctx.frame);
                if(next<count)count=std::max(1,int(std::ceil(next-1e-8)));
            }
        }
        if(!node.proc->process(m,data.subspan(start,count),ctx))ok=false;
        node.gainReduction=std::max(node.gainReduction,node.proc->reduction());
        start+=count;
    }
    return ok;
}
}
bool Rack::process(const Bus& bus,std::span<Frame> data,BlockContext ctx,
                   const vector<std::pair<Id,const Frame*>>* sources){
    if(bus.bypass&&!instruments){
        if(ctx.scope&&ctx.scope->source&&std::any_of(bus.fx.begin(),bus.fx.end(),[&](const Slot& m){return m.id==ctx.scope->source;})){
            ctx.scope->input(ctx.scope->source,data,ctx.frame);
            ctx.scope->output(ctx.scope->source,data,ctx.frame);
        }
        return true;
    }
    bool ok=true;
    for(auto& step:path){
        if(step.slot>=int(bus.fx.size())||bus.fx[step.slot].id!=step.id)return false;
        const auto& m=bus.fx[step.slot];
        ctx.refresh();
        if(ctx.scope)ctx.scope->input(m.id,data,ctx.frame);
        if(!m.enabled){
            if(ctx.scope)ctx.scope->output(m.id,data,ctx.frame);
            continue;
        }
        if(step.group){
            if(!step.group->process(bus,m,data,ctx,sources))ok=false;
            ctx.frame-=step.group->latency;
            if(ctx.scope){
                ctx.scope->output(m.id,data,ctx.frame);
                if(ctx.scope->source==m.id)ctx.scope->gainReduction=step.group->reduction();
            }
            continue;
        }
        if(step.node<0)return false;
        auto* profile=ctx.scope?ctx.scope->profile:nullptr;
        double started=profile?now():0.;
        auto& node=nodes[step.node];
        auto& proc=node.proc;
        ctx.kernel=&node.kernel;
        ctx.side=nullptr;
        if(m.sidechain&&sources)for(auto& [id,signal]:*sources)if(id==m.sidechain){ctx.side=signal;break;}
        std::array<Frame,blockMax> delayedSide;
        if(ctx.side&&node.sideAlign){
            for(size_t i=0;i<data.size();++i)delayedSide[i]=node.sideAlign->tick(ctx.side[i]);
            ctx.side=delayedSide.data();
        }
        node.gainReduction=0;
        if(node.active&&m.type!=Fx::Plugin){
            if(!modulate(node,data,ctx,bus))ok=false;
        }else{
            if(m.type==Fx::Plugin){
                if(!splitHost(node,m,data,ctx,bus))ok=false;
            }else if(!proc->process(m,data,ctx))ok=false;
            node.gainReduction=proc->reduction();
        }
        ctx.frame-=proc->latency();
        if(profile)profile->add(m.id,started,proc->latency());
        if(ctx.scope){
            ctx.scope->output(m.id,data,ctx.frame);
            if(ctx.scope->source==m.id)ctx.scope->gainReduction=node.gainReduction;
        }
    }
    return ok;
}
}
