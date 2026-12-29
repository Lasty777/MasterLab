#include "check.hpp"
#include "storage.hpp"
#include "audio/quality.hpp"
#include "audio/dsp.hpp"

using namespace ml;
constexpr int rate=48000;
static vector<Frame> process(const Slot& m,vector<Frame> x){
    MidiBuffer notes;
    Processor p(m,rate);
    int i=0;
    while(i<int(x.size())){
        int n=std::min(int(x.size())-i,1+(i*19+527)%blockMax);
        CHECK(p.process(m,{x.data()+i,size_t(n)},{rate,i,120.,notes,true}));
        i+=n;
    }
    return x;
}
static double band(const Frame* wave,int n,int f,int start,bool right=false){
    std::complex<double> sum{};
    for(int i=0;i<n;++i)sum+=std::polar(1.,-2*pi*f*(i-start)/rate)*double(right?wave[i].r:wave[i].l);
    return std::abs(sum);
}
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    for(int phase:{1,2,3}){
        Slot m(Fx::Eq);m.phase=phase;
        int lag=latencyOf(m,rate);
        CHECK(lag==linearLength(m)/2+partition);
        vector<Frame> impulse(lag*2+9);
        impulse[0]={.75f,.5f};
        auto flat=process(m,impulse);
        for(int i=0;i<int(flat.size());++i)CHECK((flat[i]-(i==lag?impulse[0]:Frame{})).peak()<.00001f);
        impulse[0]={1,0};
        auto* p=m.p.data()+3*eqStride;
        p[0]=998;p[1]=7;p[2]=1.3f;p[3]=0;p[4]=1;p[5]=1;
        auto y=process(m,impulse);
        for(int i=0;i<=lag;++i)CHECK((y[lag+i]-y[lag-i]).peak()<.000001f);
        double l=band(y.data(),int(y.size()),998,lag);
        double r=band(y.data(),int(y.size()),998,lag,true);
        std::cout<<"FIR "<<linearLength(m)<<" delay "<<lag<<" sum "<<toDb(float(l+r))<<" dB, difference "<<l-r<<std::endl;
        CHECK(std::abs(l+r-toGain(7))<.001&&std::abs(l-r-1)<.00001);
        p[4]=4;
        auto right=process(m,impulse);
        for(int i=0;i<int(right.size());++i)CHECK((right[i]-(i==lag?impulse[0]:Frame{})).peak()<.00001f);
        Slot graph(Fx::Graphic);graph.phase=phase;graph.p[10]=-8;
        auto g=process(graph,impulse);
        CHECK(std::abs(toDb(float(band(g.data(),int(g.size()),1000,lag)))+8)<.03f);
    }
    {
        Bus b;b.fx={Fx::Eq};auto& m=b.fx[0];m.phase=1;
        Rack first;first.build(b,rate);
        MidiBuffer notes;
        std::array<Frame,512> data;
        for(int i=0;i<5;++i){
            data.fill({1,1});
            CHECK(first.process(b,data,{rate,512*i,120,notes,true}));
        }
        m.p[eqStride+1]=6;
        Rack second;second.build(b,rate,&first);
        CHECK(second.nodes[0].proc==first.nodes[0].proc&&first.nodes[0].kernel!=second.nodes[0].kernel);
        CHECK(second.process(b,data,{rate,0,120,notes,true}));
        for(auto v:data)CHECK(std::abs(v.l-1)<.005);
        auto lane=b.lane(Target::Parameter,m.id,7,true);
        lane->set(.0,0);lane->set(1,6);
        first.build(b,rate,&second);
        CHECK(first.latency==0&&phaseAutomated(m,b));
    }
    for(Fx fx:{Fx::Saturate,Fx::Clipper,Fx::Exciter}){
        Slot m(fx);
        if(fx==Fx::Exciter){m.p[0]=2000;m.p[1]=15;m.p[2]=90;}
        else m.p[0]=14;
        m.mix=1;
        double ref=0;
        for(int os:{1,2,4,8}){
            m.oversampling=os;
            int lag=latencyOf(m,rate);
            vector<Frame> input(rate+2048);
            for(int i=0;i<int(input.size());++i)input[i]={float(.93*std::sin(2*pi*11000*i/rate)),0};
            auto signal=process(m,input);
            auto* wave=signal.data()+1024+lag;
            double spur=band(wave,rate,15000,0)*2/rate;
            double peak=band(wave,rate,11000,0)*2/rate;
            if(os==1)ref=spur;
            std::cout<<m.name()<<" x"<<os<<" delay "<<lag<<" 11k "<<peak<<" alias "<<toDb(float(spur))<<" dB"<<std::endl;
            CHECK(peak>.25&&peak<2);
            if(os==8)CHECK(spur<.01*ref);
            if(os>1)CHECK(spur<.18*ref);
            m.mix=.5f;vector<Frame> impulse(512);impulse[0]={.0001f,.0001f};
            auto y=process(m,impulse);
            auto mx=std::max_element(y.begin(),y.end(),[](auto a,auto b){return a.peak()<b.peak();});
            CHECK(mx-y.begin()==lag);
            m.mix=1;
        }
    }
    {
        for(int i=0;i<int(Fx::Count);++i)CHECK(loadDevice(storedDevice(Fx(i)))==Fx(i));
        CHECK(loadDevice(24)==Fx::Plugin);
        Slot m(Fx::FourBand);
        vector<Frame> impulse(12000);
        impulse[0]={1,.32f};
        for(int j=0;j<4;++j)m.p[bandOffset(j)+1]=1;
        auto y=process(m,impulse);
        for(int f:{24,50,120,350,770,900,1100,3600,5100,7400,14000,19400}){
            double gain=band(y.data(),int(y.size()),f,0);
            CHECK(std::abs(gain-1)<.00001);
        }
        m.mix=.55f;
        auto mix=process(m,impulse);
        float err=0;
        for(int j=0;j<int(mix.size());++j)err=std::max(err,(y[j]-mix[j]).peak());
        CHECK(err<1e-6);
        m.mix=1;
        vector<Frame> sum(impulse.size());
        for(int i=0;i<4;++i){
            auto& solo=m.p[bandOffset(i)+10];solo=1;
            auto split=process(m,impulse);
            for(size_t j=0;j<sum.size();++j)sum[j]+=split[j];
            if(i==0){
                CHECK(band(split.data(),int(split.size()),40,0)>.97);
                CHECK(band(split.data(),int(split.size()),1200,0)<.0002);
            }
            solo=0;
        }
        for(size_t i=0;i<sum.size();++i)CHECK((sum[i]-y[i]).peak()<.00001);
        m.p[3]=1;
        auto delta=process(m,impulse);
        for(auto v:delta)CHECK(v.peak()<.000001);
        for(int i=0;i<4;++i){
            m.p[bandOffset(i)+1]=4;
            m.p[bandOffset(i)+8]=float(i);
        }
        delta=process(m,impulse);
        for(auto v:delta)CHECK(std::isfinite(v.l)&&std::isfinite(v.r));
        m.p[3]=0;m.p[bandOffset(2)+9]=2;
        auto mid=process(m,impulse);
        CHECK(band(mid.data(),int(mid.size()),2400,0)<.15f);
        Slot rotate(Fx::Rotate);rotate.p[3]=3;
        auto phase=process(rotate,impulse);
        for(int f:{10,140,1000,5720,19100})CHECK(std::abs(band(phase.data(),int(phase.size()),f,0)-1)<1e-5);
        CHECK(phase[0].r==impulse[0].r);
        CHECK(std::abs(phase[0].l-1)>.01);
        std::cout<<"LR4 solo reconstruction, wet/dry, delta, all-pass rotation OK"<<std::endl;
    }
    for(Fx mode:{Fx::Dynamic,Fx::DeEss,Fx::FourBand}){
        Slot m(mode);
        constexpr int len=512;
        if(mode==Fx::Dynamic){m.p[0]=8100;m.p[2]=-35;m.p[3]=-10;}
        if(mode==Fx::DeEss){m.p[0]=3500;m.p[1]=-35;m.p[2]=10;}
        Processor normal(m,rate),muted(m,rate);
        MidiBuffer notes;
        std::array<Frame,len> a,b,key{},silent{};
        for(int k=0;k<52;++k){
            for(int i=0;i<len;++i){
                float v=float(std::sin(2*pi*8100*(i+k*len)/rate));
                a[i]=b[i]={v*.08f,v*.075f};
                key[i]={v,v};
            }
            normal.process(m,a,{rate,k*len,120,notes,true,key.data()});
            muted.process(m,b,{rate,k*len,120,notes,true,silent.data()});
        }
        std::cout<<"Detector "<<m.name()<<" GR on "<<normal.reduction()<<" GR off "<<muted.reduction()<<std::endl;
        CHECK(normal.reduction()>=7&&muted.reduction()<.01f);
    }
    for(auto fmt:{Format::Wav16,Format::Wav24,Format::Flac16,Format::Flac24}){
        double power[2]{},top[2]{};
        for(int shape=0;shape<2;++shape){
            auto file=temp.dir/path("silence-"+std::to_string(shape)+extension(fmt));
            Writer w(file,{fmt,rate,true,bool(shape)});
            vector<Frame> samples(rate);
            w.write({samples.data(),923});w.write({samples.data()+923,rate-923});w.finish();
            auto out=Source::read(file,temp.dir);
            for(int i=0;i<rate;i+=16){
                double group=0;
                for(int j=0;j<16;++j){
                    float l=out->samples[i+j].l;
                    group+=l;top[shape]+=l*l;
                }
                power[shape]+=group*group;
            }
        }
        std::cout<<"Shaped low band "<<10*std::log10(power[1]/power[0])<<" dB"<<std::endl;
        CHECK(power[0]>0&&power[1]<.2*power[0]&&top[1]>top[0]&&top[1]<top[0]*2.2);
    }
    {
        Chain chain={Fx::Graphic,Fx::Saturate};chain[0].phase=3;chain[1].oversampling=4;
        auto file=temp.dir/path("quality.mlp");savePreset(chain,file);
        auto fx=loadPreset(file,dirs,{});
        CHECK(fx[0].phase==3&&fx[1].oversampling==4);
    }
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
