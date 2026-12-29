#include "check.hpp"
#include "audio/spectral.hpp"
#include "storage.hpp"
#include <iostream>

using namespace ml;
namespace sp=ml::spectral;
namespace {
constexpr int rate=48000;
struct Result {
    vector<Frame> samples;
    SpectralTrace trace;
    float peak{};
};
Result process(const Slot& m,vector<Frame> input,const vector<Frame>& key={},int block=373,int sr=rate){
    Processor dsp(m,sr);
    CHECK(dsp.latency()==sp::size(m));
    ScopeBlock scope;scope.source=m.id;
    MidiBuffer notes;
    float peak=0;
    for(int i=0;i<int(input.size());){
        int n=std::min(block,int(input.size())-i);
        scope.begin(i,0);
        BlockContext ctx{sr,i,120.,notes,true,key.empty()?nullptr:key.data()+i};
        ctx.scope=&scope;
        CHECK(dsp.process(m,{input.data()+i,size_t(n)},ctx)&&scope.gotCurve);
        peak=std::max(peak,dsp.reduction());i+=n;
    }
    dsp.reset();
    vector<Frame> rest(2000);
    for(int i=0;i<2000;i+=500)CHECK(dsp.process(m,{rest.data()+i,500},{sr,i,120.,notes,true}));
    for(auto x:rest)CHECK(x.peak()<1.e-7);
    return {std::move(input),scope.curve,peak};
}
float point(int i,double f){
    return float(std::sin(2*pi*f*i/rate));
}
double amplitude(const vector<Frame>& signal,double f,bool right=false,int n=12000){
    double re=0,im=0;
    for(int i=int(signal.size())-n;i<int(signal.size());++i){
        double y=right?signal[i].r:signal[i].l;
        re+=y*std::cos(2*pi*f*i/rate);im+=y*point(i,f);
    }
    return 2*std::hypot(re,im)/n;
}
void identity(){
    float peak=0;
    for(auto n:sp::sizes){
        Slot m(Fx::Spectral);m.resolution=n;m.p[sp::Depth]=0;m.mix=.68f;
        vector<Frame> data(rate+n);
        data[0]={1,-.9f};
        for(int i=1;i<rate;++i)data[i]={.12f*point(i,23989.17)+.18f*point(i,32.13)+.04f,.09f*point(i,9700.1)};
        data[rate-1]={-.7f,.44f};
        auto out=process(m,data,{},513,44100);
        for(int i=0;i<int(data.size());++i){
            auto diff=out.samples[i]-(i<n?Frame{}:data[i-n]);
            peak=std::max(peak,diff.peak());
        }
        CHECK(peak<.000002f);
        CHECK(out.peak==0&&!out.trace.external);
    }
    std::cout<<"Six FFT sizes, fractional mix, DC and window boundaries. Peak unity error "<<peak<<'\n';
}
void tone(){
    vector<Frame> data(rate),key(rate);
    for(int i=0;i<rate;++i){
        auto x=.23f*point(i,1500)+.16f*point(i,8250);
        data[i]={x,x};key[i]={.2f*point(i,1500),.2f*point(i,1500)};
    }
    Slot m(Fx::Spectral);
    m.p[sp::Attack]=1;m.p[sp::Release]=50;m.p[sp::Threshold]=-49;
    m.p[sp::Range]=9;m.p[sp::Precision]=90;m.p[sp::Depth]=100;
    m.p[sp::Low]=900;m.p[sp::High]=2600;
    m.p[sp::Mode]=sp::Unmask;
    auto off=process(m,data);
    CHECK(std::abs(amplitude(off.samples,1500)-.23)<1.e-6&&off.peak==0);
    m.p[sp::Low]=30;m.p[sp::High]=20000;
    auto duck=process(m,data,key);
    auto a=amplitude(duck.samples,1500),z=amplitude(duck.samples,8250);
    std::cout<<"Sidechain attenuation "<<toDb(float(a/.23))<<" dB, adjacent unaffected "<<toDb(float(z/.16))<<" dB\n";
    CHECK(std::abs(toDb(float(a/.23))+9)<.02&&std::abs(z-.16)<1.e-5);
    CHECK(duck.trace.external&&std::abs(duck.trace.frequency-1500)<47&&duck.trace.peak<-8.9f);
    CHECK(duck.peak>8.9&&duck.peak<=9.01);
    auto split=process(m,data,key,92);
    for(int i=0;i<rate;++i)CHECK((split.samples[i]-duck.samples[i]).peak()<1.e-6f);
    m.p[sp::Low]=900;m.p[sp::High]=2600;
    for(int mode=0;mode<sp::Count;++mode){
        m.p[sp::Mode]=float(mode);m.p[sp::Threshold]=mode==sp::Clean?0.f:-49.f;
        auto y=process(m,data,mode==sp::Unmask?key:vector<Frame>{});
        auto g=amplitude(y.samples,1500)/.23;
        std::cout<<sp::title(mode)<<": "<<toDb(float(g))<<" dB\n";
        CHECK(mode==sp::Lift?g>1.3:g<.82);
        CHECK(std::abs(amplitude(y.samples,8250)-.16)<.00001);
    }
}
void stereo(){
    vector<Frame> data(rate);
    for(int i=0;i<rate;++i){
        auto x=.17f*point(i,1500),side=.08f*point(i,3000);
        data[i]={x+side,x-side};
    }
    Slot m(Fx::Spectral);
    m.p[sp::Threshold]=-60;m.p[sp::Mode]=sp::Compress;m.p[sp::Range]=8;
    for(int c=1;c<=4;++c){
        m.p[sp::Channel]=float(c);
        auto y=process(m,data);
        auto mid=amplitude(y.samples,1500),side=amplitude(y.samples,3000),right=amplitude(y.samples,1500,true);
        if(c==1)CHECK(mid<.09&&std::abs(side-.08)<1.e-5);
        if(c==2)CHECK(side<.045&&std::abs(mid-.17)<1.e-5);
        if(c==3)CHECK(mid<.09&&std::abs(right-.17)<1.e-5);
        if(c==4)CHECK(right<.09&&std::abs(mid-.17)<1.e-5);
    }
    m.p[sp::Channel]=0;m.p[sp::Threshold]=-28;
    for(auto& x:data)x.r=x.l*.01f;
    m.p[sp::Link]=0;
    auto dual=process(m,data);
    m.p[sp::Link]=100;
    auto linked=process(m,data);
    CHECK(amplitude(linked.samples,1500,true)<.0008&&amplitude(dual.samples,1500,true)>.00165);
    std::cout<<"Mid, Side, Left, Right, dual mono and stereo link OK\n";
}
void comparison(){
    Project p;p.master.fx.clear();p.rate=rate;
    auto& t=p.addTrack("Compare");
    t.fx.emplace_back(Fx::Spectral);t.fx[0].resolution=1024;t.fx[0].p[sp::Depth]=0;
    t.fx.emplace_back(Fx::Utility);t.fx[1].p[0]=-6.0206f;t.fx[1].p[4]=0;
    p.master.fx.emplace_back(Fx::Spectral);p.master.fx[0].resolution=2048;p.master.fx[0].p[sp::Depth]=0;
    p.master.fx.emplace_back(Fx::Utility);p.master.fx[1].p[0]=-6.0206f;p.master.fx[1].p[4]=0;
    auto& m=t.fx[1];
    vector<Frame> test(rate);
    for(int i=0;i<rate;++i)test[i]={.2f*point(i,1000),.17f*point(i,2400)};
    t.clips.emplace_back(Clip::audio(Source::fromPCM(test,rate),0.));
    Monitor mon;mon.gainDb=0;
    ScopeBlock scope;scope.source=m.id;AudioBlock buf;
    MixGraph graph(p,mon,false);
    CHECK(graph.latency()==3072);
    int pos=0;
    for(auto mode:{AuditionMode::Input,AuditionMode::Output,AuditionMode::Difference,AuditionMode::Mix}){
        scope.audition=mode;
        auto gain=mode==AuditionMode::Mix?.25f:mode==AuditionMode::Input?1.f:mode==AuditionMode::Output?.5f:-.5f;
        for(int chunk=0;chunk<25;++chunk){
            graph.render(pos,241,buf,nullptr,&scope);
            CHECK(buf.ok);
            if(chunk>16)for(int i=0;i<241;++i){
                auto x=test[i+pos-3072];
                CHECK((buf.master[i]-x*.25f).peak()<.000003f);
                CHECK((buf.listen[i]-x*gain).peak()<.000003f);
            }
            pos+=241;
        }
    }
    // A selected effect with its own latency must null even if the master
    // also has lookahead. Switching targets must clear previous history.
    scope.source=t.fx[0].id;scope.audition=AuditionMode::Difference;
    for(int chunk=0;chunk<25;++chunk){
        graph.render(pos,241,buf,nullptr,&scope);
        if(chunk>16)for(int i=0;i<241;++i)CHECK(buf.listen[i].peak()<.000003f);
        pos+=241;
    }
    mon.recording.active=true;
    MixGraph recording(p,mon,false);
    for(int pos=0;pos<8000;pos+=300){
        recording.render(pos,300,buf,nullptr,&scope);
        for(int i=0;i<300;++i)CHECK((buf.listen[i]-buf.master[i]).peak()<.000003f);
    }
    std::cout<<"Dry, wet, delta, two-stage PDC and unchanged print/recording OK\n";
}
void timeline(){
    TestArea temp;
    Project p;p.master.fx.clear();p.rate=rate;
    auto& t=p.addTrack("Spectral");t.fx.emplace_back(Fx::Spectral);
    auto& m=t.fx.back();m.resolution=4096;m.p[sp::Depth]=0;
    vector<Frame> test(rate);
    test[123]={.68f,.12f};test[1025]={-.08f,.23f};
    t.clips.emplace_back(Clip::audio(Source::fromPCM(test,rate),0.));
    Monitor mon;mon.gainDb=0;
    MixGraph graph(p,mon,false);
    CHECK(graph.latency()==4096);
    ScopeBlock scope;scope.source=m.id;AudioBlock buf;
    for(int i=0;i<12000;i+=239){
        graph.render(i,239,buf,nullptr,&scope);
        CHECK(buf.ok&&scope.gotCurve&&scope.lagOut-scope.lagIn==4096);
        for(int j=0;j<239;++j){
            int index=i+j-4096;
            auto expected=index<0?Frame{}:test[index];
            CHECK((buf.master[j]-expected).peak()<.000003f);
        }
    }
    m.resolution=8192;
    MixGraph changed(p,mon,false,&graph);
    CHECK(changed.latency()==8192);
    auto file=temp.dir/"spectral.mlp";
    savePreset(t.fx,file);
    auto saved=loadPreset(file,{temp.dir,temp.dir,temp.dir,temp.dir},{});
    CHECK(saved[0].resolution==8192&&saved[0].p==m.p&&saved[0].type==Fx::Spectral);
    for(int j=0;j<sp::presets;++j){
        sp::preset(m,j);
        const auto& spec=device(m.type);
        for(size_t i=0;i<spec.args.size();++i)CHECK(spec.args[i].safe(m.p[i])==m.p[i]);
    }
    std::cout<<"Preset round trip, graph timing, impulse alignment and state change OK\n";
}
}
int main()try{
    english=true;enableFloatMode();
    auto begin=now();
    identity();tone();stereo();timeline();comparison();
    std::cout<<"Spectral processing suite in "<<now()-begin<<" sec\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
