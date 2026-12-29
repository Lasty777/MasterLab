#include "check.hpp"
#include "audio/limiting.hpp"
#include "audio/quality.hpp"
#include "storage.hpp"

using namespace ml;
namespace lim=ml::limiting;
namespace {
constexpr int rate=48000;
struct Result {
    vector<Frame> samples;
    Report meter;
    LimiterTrace trace;
    float maximum{},maxLift{},maxSoft{},finalGr{};
};
Result run(const Slot& m,vector<Frame> signal,int sr=rate,int block=383){
    MidiBuffer none;ScopeBlock scope;scope.source=m.id;Result out;
    Processor proc(m,sr);
    int delay=proc.latency();
    CHECK(delay==latencyOf(m,sr));
    signal.resize(signal.size()+delay);
    Meter meter(sr);
    for(int i=0;i<int(signal.size());i+=block){
        int n=std::min(block,int(signal.size())-i);
        BlockContext ctx{sr,i,120.,none,true};ctx.scope=&scope;
        scope.begin(i,0);
        CHECK(proc.process(m,{signal.data()+i,size_t(n)},ctx)&&scope.gotLimiter);
        auto& v=scope.limiting;
        out.maxLift=std::max(out.maxLift,v.lift);out.maxSoft=std::max(out.maxSoft,v.clip);
        out.maximum=std::max(out.maximum,proc.reduction());
        out.finalGr=proc.reduction();
        out.trace.changeL=std::max(out.trace.changeL,v.changeL);
        out.trace.changeR=std::max(out.trace.changeR,v.changeR);
        out.trace.output=std::max(out.trace.output,v.output);
        out.trace.guard=std::max(out.trace.guard,v.guard);
        out.trace.link=v.link;
    }
    for(int i=0;i<delay;++i)CHECK(signal[i].peak()<.000001f||m.oversampling>1);
    signal.erase(signal.begin(),signal.begin()+delay);
    for(auto x:signal)CHECK(std::isfinite(x.l)&&std::isfinite(x.r));
    meter.add(signal);out.meter=meter.finish();
    out.samples=std::move(signal);return out;
}
void identity(){
    Slot m(Fx::Limiter);
    for(int sr:{32000,44100,48000,88200,96000,192000}){
        vector<Frame> signal(sr/4);
        for(int i=0;i<int(signal.size());++i)signal[i]={.08f*std::sin(.191f*i),-.04f*std::cos(.376f*i)};
        signal[0]={-.22f,.13f};signal.back()={.33f,.2f};
        for(int os:{1,2,4,8}){
            m.oversampling=os;
            m.p[lim::MidSide]=os&1;
            auto out=run(m,signal,sr);
            for(size_t i=0;i<signal.size();++i)CHECK((out.samples[i]-signal[i]).peak()<.0000001f);
            CHECK(out.maximum==0&&out.maxLift==0&&out.maxSoft==0);
        }
    }
    std::cout<<"Dry null, compensated preclip OS x1/2/4/8 and six sample rates OK\n";
}
void independence(){
    vector<Frame> signal(rate);
    for(int i=0;i<rate;++i)signal[i]={1.3f,.14f};
    Slot m(Fx::Limiter);m.p[lim::Ceiling]=-3;m.p[lim::TruePeak]=0;
    m.p[lim::PeakLink]=m.p[lim::ReleaseLink]=0;
    auto split=run(m,signal);
    auto a=split.samples[rate/2];auto cap=toGain(-3);
    CHECK(std::abs(a.l-cap)<1.e-6&&std::abs(a.r-.14f)<1.e-6);
    CHECK(split.trace.changeL>5&&split.trace.changeR==0);
    m.p[lim::PeakLink]=m.p[lim::ReleaseLink]=100;
    auto linked=run(m,signal);
    a=linked.samples[rate/2];
    CHECK(std::abs(a.l-cap)<1.e-6&&std::abs(a.r-a.l*.14f/1.3f)<1.e-6);
    m.p[lim::PeakLink]=0;
    auto tail=run(m,signal);
    CHECK(tail.samples[0].r>.12&&tail.samples[rate/2].r<.08);
    m.p[lim::MidSide]=1;m.p[lim::ReleaseLink]=0;
    auto mid=run(m,signal);
    CHECK(mid.trace.guard>4&&mid.meter.samplePeak<=-2.999f);
    // Opposite polarity is side-only. The second stage only engages if the
    // decoded left/right sum really needs additional gain reduction.
    for(auto& x:signal)x.r=-x.l;
    auto side=run(m,signal);CHECK(side.trace.changeL==0&&side.trace.changeR>5);
    for(auto& x:side.samples)CHECK(x.mid()==0);
    std::cout<<"Left/right, peak/tail links, M/S, post-decode guard "<<mid.trace.guard<<" dB OK\n";
}
void dynamics(){
    vector<Frame> signal(rate);
    for(int i=0;i<rate;++i)signal[i]={.07f,.07f};
    signal[2000]={1.84f,-1.84f};
    Slot m(Fx::Limiter);m.p[lim::Release]=130;m.p[lim::Adaptive]=0;m.p[lim::TruePeak]=0;
    auto plain=run(m,signal);
    m.p[lim::Adaptive]=100;
    auto adapted=run(m,signal);
    CHECK(adapted.samples[3000].l>plain.samples[3000].l);
    m.p[lim::Hold]=65;
    auto held=run(m,signal);CHECK(held.samples[4600].l<plain.samples[4600].l);
    m.p[lim::Clip]=55;m.p[lim::Knee]=2;m.oversampling=4;
    auto clipped=run(m,signal);
    CHECK(clipped.maxSoft>1&&clipped.meter.samplePeak<=-.9999);
    auto split=run(m,signal,rate,53);
    for(int i=0;i<rate;++i)CHECK((split.samples[i]-clipped.samples[i]).peak()<.000001f);
    for(auto& x:signal)x={.003f,-.003f};
    m.p[lim::Lift]=7;
    auto low=run(m,signal);
    CHECK(low.maxLift>6.9&&low.samples[rate/2].l>.0065);
    for(auto& x:signal)x={.000001f,0};
    auto floor=run(m,signal);CHECK(floor.maxLift<.00001);
    std::cout<<"Hold, knee, adaptive recovery, quiet lift, sub-noise exclusion and stream slicing OK\n";
}
void torture(){
    uint32_t seed=13501;
    auto random=[&](){seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return float(seed>>8)/8388608-1;};
    float overall=-999,hard=-999;
    for(int rate:{8000,11025,16000,22050,24000,32000,44100,48000,88200,96000,176400,192000}){
        vector<Frame> source(rate/2);
        for(int i=0;i<int(source.size());++i){
            float a=random(),b=random();
            if(i<rate/8){
                a=.91f*float(std::sin(i*pi*.5+pi/4));
                b=.81f*float(std::sin(i*pi*.92+pi/7));
            }else if(i<rate/4){
                a=i%1431?.035f*a:2.5f;b=.05f*b;
            }else if(i>rate*.41){
                a=.93f*float(std::sin(i*pi*.135));b=-a+.08f*b;
            }
            source[i]={a,b};
        }
        for(int i=0;i<lim::presets;++i){
            Slot m(Fx::Limiter);lim::preset(m,i);
            m.p[0]=10;m.p[1]=-2;
            if(i==2||i==5)m.p[3]=1;
            auto y=run(m,source,rate,192);
            CHECK(y.meter.samplePeak<=-1.999f);
            overall=std::max(overall,y.meter.truePeak);
            if(m.p[3]>=4)hard=std::max(hard,y.meter.truePeak);
            if(y.meter.truePeak>-1.999f)std::cout<<"Case "<<rate<<" mode "<<i<<" peak "<<y.meter.truePeak<<'\n';
        }
    }
    std::cout<<"Stress, ceiling -2 dBTP. Worst "<<overall<<" dBTP, long lookahead "<<hard<<" dBTP\n";
    CHECK(overall<=-1.999&&hard<=-1.999);
}
void settings(){
    TestArea temp;
    auto file=temp.dir/"mastering.mlp";
    Slot m(Fx::Limiter);m.p[lim::Input]=2.4f;m.p[lim::Ceiling]=-1.22f;lim::preset(m,6);
    savePreset({m},file);
    auto fx=loadPreset(file,{temp.dir,temp.dir,temp.dir,temp.dir},{});
    CHECK(fx[0].p==m.p&&m.oversampling==2&&fx[0].oversampling==m.oversampling&&m.p[0]==2.4f&&m.p[1]==-1.22f);
    std::cout<<"Limiter preset and fixed input and ceiling OK\n";
}
}
int main()try{
    english=true;enableFloatMode();
    auto begin=now();
    identity();independence();dynamics();settings();torture();
    std::cout<<"Mastering limiter tests "<<now()-begin<<" sec\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
