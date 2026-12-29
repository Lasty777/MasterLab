#include "space.hpp"
#include "dsp.hpp"
#include "instruments.hpp"

namespace ml {
namespace {
struct Tempo { const char* name; double beats; };
constexpr Tempo times[]={
    {"ms",0},{"1/64",1./16},{"1/32 T",1./12},{"1/32",1./8},{"1/16 T",1./6},{"1/32 D",3./16},
    {"1/16",1./4},{"1/8 T",1./3},{"1/16 D",3./8},{"1/8",.5},{"1/4 T",2./3},{"1/8 D",.75},
    {"1/4",1},{"1/2 T",4./3},{"1/4 D",1.5},{"1/2",2},{"1/2 D",3},{"1/1",4}
};
static_assert(std::size(times)==divisionCount);
Frame width(Frame x,float w){
    float a=x.mid(),b=x.side()*w;
    return {a+b,a-b};
}
float saturate(float x){
    // Soft saturation with unity small-signal gain keeps the feedback stable.
    return x/std::sqrt(1+x*x);
}
struct DualTap {
    float a{-1},b{-1},fade{};
    void target(float n){
        if(a<0){a=b=n;fade=1;return;}
        if(fade>=1&&std::abs(b-n)>.001f){a=b;b=n;fade=0;}
    }
    template<class Read> float get(float mod,float step,const Read& read){
        if(fade>=1)return read(b+mod);
        fade=std::min(1.f,fade+step);
        return std::lerp(read(a+mod),read(b+mod),fade);
    }
};
}
const char* divisionName(int index){return times[clamp(index,0,divisionCount-1)].name;}
float delayMilliseconds(float division,float freeMs,double bpm){
    int selected=clamp(int(division+.5f),0,divisionCount-1);
    return selected?float(times[selected].beats*60000./clamp(bpm,30.,320.)):clamp(freeMs,1.f,4000.f);
}
double rackTail(const Bus& b,double bpm){
    if(b.bypass)return 0;
    auto repeats=[](float feedback){return feedback<=0?1.:1.+std::floor(std::log(.00025)/std::log(std::min(.9999,double(feedback))));};
    double seconds=0;
    for(auto& m:b.fx)if(m.enabled&&m.mix>0){
        auto& p=m.p;
        switch(m.type){
        case Fx::Convolution:{
            if(!m.impulse)break;
            auto source=impulseSource(*m.impulse);if(!source)break;
            auto [a,z]=impulseRange(*m.impulse,*source);
            seconds+=std::min(Impulse::maxTime,(z-a)*.01*m.impulse->size)+.001*p[0]+.01;
        }break;
        case Fx::Room:
            seconds+=.001*p[3]+.0531*(.55+.007*p[0])*repeats(.35f+.00625f*p[1]);break;
        case Fx::Delay:seconds+=.001*p[0]*repeats(.01f*p[1]);break;
        case Fx::Echo:{
            auto a=delayMilliseconds(p[0],p[2],bpm);
            auto z=p[15]>=.5f?a:delayMilliseconds(p[1],p[3],bpm);
            seconds+=.001*(std::max(a,z)+p[10])*repeats(.01f*p[4]);break;
        }
        case Fx::Poly:seconds+=p[synth::Release]*.0015;break;
        case Fx::Chorus:seconds+=.001*(p[1]+p[2]);break;
        default:break;
        }
    }
    return clamp(seconds,0.,30.);
}
double effectTail(const Project& project,bool full){
    // Estimate the longest active path, allowing sources that end early
    // to decay inside the arrangement. External processors need manual review.
    double duration=full?0:project.duration(),last=0;
    auto bpm=project.bpm;
    if(project.tempoMap)for(auto& point:project.tempoMap->marks)bpm=std::min(bpm,point.bpm);
    std::array<double,maxReturns> sends{};
    bool solo=std::any_of(project.returns.begin(),project.returns.end(),[](auto& r){return r.solo;});
    for(size_t k=0;k<project.returns.size();++k)if(!project.returns[k].mute&&(!solo||project.returns[k].solo))
        sends[k]=rackTail(project.returns[k],bpm);
    for(auto& t:project.tracks){
        if(t.mute||t.end()<=0)continue;
        double time=full?0:t.end()-duration;
        if(!t.frozen&&t.instrument!=Instrument::Poly&&std::any_of(t.clips.begin(),t.clips.end(),[](auto& c){return c.midi&&!c.muted&&!c.sessionOnly;}))
            time+=t.release*.0015;
        auto* current=static_cast<const Bus*>(&t);
        for(int i=0;current&&i<=maxGroups;++i){
            if(current->mute){time=-1000;break;}
            if(i||!t.frozen)time+=rackTail(*current,bpm);
            for(int k=0;k<int(project.returns.size());++k)
                if(!current->sends[k].mute&&current->sendsTo(k)&&!project.returns[k].mute&&(!solo||project.returns[k].solo))
                    last=std::max(last,time+sends[k]);
            current=current->output?project.group(current->output):nullptr;
        }
        if(!solo)last=std::max(last,time);
    }
    return clamp(std::ceil((last+rackTail(project.master,bpm))*10)*.1,0.,30.);
}
struct SpaceProcessor::State {
    int rate;
    shared_ptr<const Impulse> spec;
    std::unique_ptr<PartitionedIR> engine;
    DelayLine tape;
    DualTap left,right;
    float low{-1},high{-1},duck{},prevGain{-1};
    Filter hp,lp;
    double phase{};
    bool cutLow{},cutHigh{};
    State(const Slot& m,int sr):rate(sr),spec(m.impulse){
        if(m.type==Fx::Convolution){
            if(!spec||spec->missing())return;
            auto ir=impulseWave(*spec,sr);
            if(!ir.empty())engine=std::make_unique<PartitionedIR>(ir);
            tape.resize(sr/4+4);
        }else tape.resize(int(sr*8.02)+4);
    }
    void reset(){
        if(engine)engine->reset();
        tape.clear();left={};right={};hp={};lp={};phase=duck=0;
        low=high=prevGain=-1;
    }
    void tune(float lo,float hi){
        if(lo!=low){
            cutLow=lo>10;
            hp.c=Coeff::design(FilterType::HighPass,lo,0,.707f,rate);
            low=lo;
        }
        if(hi!=high){
            cutHigh=hi<22000&&hi<rate*.489f;
            lp.c=Coeff::design(FilterType::LowPass,hi,0,.707f,rate);
            high=hi;
        }
    }
    Frame filter(Frame v){
        if(cutLow)v=hp.next(v);
        if(cutHigh)v=lp.next(v);
        return v;
    }
    void render(const Slot& m,std::span<Frame> x,double bpm,const Frame* side){
        const auto& p=m.p;
        const bool ir=m.type==Fx::Convolution;
        if(ir&&!engine)return;
        tune(p[ir?1:6],p[ir?2:7]);
        const float span=p[ir?3:11]*.01f,amount=p[ir?5:12]*.01f;
        const float rise=1-std::exp(-1000.f/(2*rate)),fall=1-std::exp(-1000.f/(p[ir?6:13]*rate));
        const float targetGain=toGain(p[ir?4:14]);
        if(prevGain<0)prevGain=targetGain;
        const float gainStep=(targetGain-prevGain)/x.size();
        std::array<float,blockMax> gains;
        for(int i=0;i<int(x.size());++i){
            float target=clamp((side?side[i]:x[i]).peak()*4,0.f,1.f);
            duck+=(target-duck)*(target>duck?rise:fall);
            prevGain+=gainStep;
            gains[i]=prevGain*(1-amount*duck);
        }
        prevGain=targetGain;
        float step=1.f/(.016f*rate);
        if(ir){
            float pre=float(double(p[0])*rate*.001);
            left.target(pre);right.target(pre);
            for(auto& y:x)y=width(y,1-p[7]*.01f);
            engine->process(x);
            for(int i=0;i<int(x.size());++i){
                auto original=x[i];
                auto read=[&](float t){
                    return t<1?original+(tape.read(1)-original)*t:tape.interpolated(t);
                };
                Frame wet{left.get(0,step,[&](float t){return read(t).l;}),
                          right.get(0,step,[&](float t){return read(t).r;})};
                tape.push(original);
                x[i]=width(filter(wet),span)*gains[i];
            }
            return;
        }
        float a=float(double(delayMilliseconds(p[0],p[2],bpm))*rate*.001);
        float b=p[15]>=.5f?a:float(double(delayMilliseconds(p[1],p[3],bpm))*rate*.001);
        left.target(a);right.target(b);
        float feedback=p[4]*.01f,cross=p[5]*.01f,drive=toGain(p[8]);
        float mod=std::min(p[10]*rate*.001f,.9f*std::min(a,b));
        double inc=2*pi*p[9]/rate;
        for(int i=0;i<int(x.size());++i){
            float offset=mod?float(std::sin(phase))*mod:0;
            phase+=inc;if(phase>=2*pi)phase-=2*pi;
            auto read=[&](float t){return tape.interpolated(clamp(t,1.f,float(tape.size()-2)));};
            Frame wet=filter({left.get(offset,step,[&](float t){return read(t).l;}),
                              right.get(-offset,step,[&](float t){return read(t).r;})});
            if(p[8]>0)wet={saturate(wet.l*drive)/drive,saturate(wet.r*drive)/drive};
            Frame reroute{std::lerp(wet.l,wet.r,cross),std::lerp(wet.r,wet.l,cross)};
            tape.push(x[i]+reroute*feedback);
            x[i]=width(wet,span)*gains[i];
        }
    }
};
SpaceProcessor::SpaceProcessor(const Slot& m,int rate):s(std::make_unique<State>(m,rate)){}
SpaceProcessor::~SpaceProcessor()=default;
void SpaceProcessor::reset(){s->reset();}
bool SpaceProcessor::matches(const Slot& m,int rate)const{return rate==s->rate&&s->spec==m.impulse;}
void SpaceProcessor::process(const Slot& m,std::span<Frame> data,double bpm,const Frame* side){
    if(!data.empty())s->render(m,data,bpm,side);
}
}
