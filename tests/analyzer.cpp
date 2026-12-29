#include "check.hpp"
#include "audio/analyzer.hpp"
#include "audio/transport.hpp"
using namespace ml;
namespace {
constexpr int rate=48000;
float wave(int frame,float hz){return float(std::sin(2*pi*hz*frame/rate));}
Slot gain(float dB){
    Slot m(Fx::Utility);m.p[0]=dB;m.p[4]=0;return m;
}
}
int main()try{
    Analyzer a;
    ScopeBlock t;std::array<Frame,blockMax> master{};
    for(int n:{1024,2048,4096,8192,16384,32768,65536})for(int win=0;win<4;++win){
        a.configure(rate,n,win);
        t.source=1;t.other=2;t.lagIn=0;t.lagOut=161;t.lagOther=63;
        for(int p=0;p<n+1024;p+=1024){
            for(int i=0;i<1024;++i){
                float x=.5f*wave(p+i,1500),y=.25f*wave(p+i-161,1500),z=.3f*wave(p+i-63,3000);
                t.before[i]={x,x};t.after[i]={y,-y};t.overlay[i]={z,0};
            }
            a.push(t,master);
        }
        a.compute(Analyzer::Stereo);
        CHECK(a.filled()==n&&a.aligned());
        CHECK(std::abs(a.level(Analyzer::Pre,1500)-toDb(.5f))<.002f);
        CHECK(std::abs(a.peak(Analyzer::Post).level-toDb(.25f))<.004f);
        CHECK(std::abs(a.peak(Analyzer::Other).hz-3000)<.1f);
        CHECK(std::abs(a.level(Analyzer::Other,3000)-toDb(.3f*std::sqrt(.5f)))<.003f);
        auto s=a.stereo(1200,1900);CHECK(s.correlation<-.9999f&&s.sideShare>.9999f);
        a.compute(Analyzer::Mid);CHECK(a.level(Analyzer::Post,1500)<-119);
        a.compute(Analyzer::Side);CHECK(a.level(Analyzer::Pre,1500)<-119);
        a.compute(Analyzer::Left);CHECK(std::abs(a.level(Analyzer::Other,3000)-toDb(.3f))<.002f);
        a.compute(Analyzer::Right);CHECK(a.level(Analyzer::Other,3000)<-119);
    }
    t.lagOut=rate*10;
    CHECK(a.push(t,master)&&!a.aligned());
    a.configure(rate,16384,Analyzer::Hann);t.source=t.other=0;
    for(int p=0;p<16384;p+=1024){
        t.begin(p,0);
        for(int i=0;i<1024;++i)master[i]={.125f*wave(p+i,437.7f),.125f*wave(p+i,437.7f)};
        a.push(t,master);
    }
    a.compute(0);auto key=a.peak(Analyzer::Post);
    std::cout<<"Off-bin "<<key.hz<<" Hz, "<<key.level<<" dBFS\n";
    CHECK(std::abs(key.hz-437.7f)<.1f&&std::abs(key.level-toDb(.125f))<.4f);
    auto local=a.resonances(Analyzer::Post);
    CHECK(!local.empty()&&std::abs(local.front().hz-437.7f)<.1f&&local.front().prominence>=8);
    CHECK(a.resonances(Analyzer::Post,0).empty()&&a.resonances(Analyzer::Post,1).size()==1);
    CHECK(a.stereo(300,600).correlation>.999f&&a.stereo(300,600).sideShare<.0001f);
    {
        a.clear();
        CHECK(a.resonances(Analyzer::Post).empty());
        for(int p=0;p<16384;p+=1024){
            t.begin(p,0);
            for(int i=0;i<1024;++i){
                float x=.45f*wave(p+i,1750)+.125f*wave(p+i,80)+.23f*wave(p+i,7211);
                master[i]={x,x};
            }
            a.push(t,master);
        }
        a.compute(0);local=a.resonances(Analyzer::Post,3);
        CHECK(local.size()==3);
        for(float hz:{80,1750,7211})CHECK(std::any_of(local.begin(),local.end(),[&](auto& s){return std::abs(s.hz-hz)<.5f&&s.q>=.7f&&s.q<=12;}));
        CHECK(a.resonances(Analyzer::Post,3,2000,11000).front().hz>7200);
        BandMonitor headphone;
        vector<Frame> sine(24000);
        for(int i=0;i<24000;++i)sine[i]={.2f*wave(i,1500),.2f*wave(i,9000)};
        auto original=sine;
        headphone.apply(sine,rate,0,3);
        for(int i=0;i<24000;++i)CHECK((sine[i]-original[i]).peak()==0);
        headphone.apply(sine,rate,1500,3);
        double l=0,r=0;
        for(int i=12000;i<24000;++i){l+=sine[i].l*sine[i].l;r+=sine[i].r*sine[i].r;}
        CHECK(l>239&&l<241&&r<.008);
        for(int i=0;i<12000;i+=64)headphone.apply({sine.data()+i,64},rate,i%128?22000:20,i%256?14:.4f);
        for(int i=0;i<12000;++i)CHECK(sine[i].peak()<=1&&std::isfinite(sine[i].l)&&std::isfinite(sine[i].r));
        sine=original;headphone.apply(sine,rate,0,3);
        for(int i=360;i<24000;++i)CHECK((sine[i]-original[i]).peak()==0);
        std::cout<<"Monitor rejection "<<toDb(float(std::sqrt(r/l)))<<" dB and bypass ramp OK\n";
    }
    Project p;p.rate=rate;p.master.fx={gain(-3)};
    auto group=p.addGroup("Group").id;
    p.groups[0].fx={gain(-2)};
    p.returns[0].fx={gain(-1)};
    auto make=[&](float f){
        vector<Frame> buf(rate);
        for(int i=0;i<rate;++i)buf[i]={wave(i,f)*.24f,wave(i,f)*.24f};
        auto& ch=p.addTrack("Test");
        ch.clips.push_back(Clip::audio(Source::fromPCM(std::move(buf),rate)));
        return ch.id;
    };
    Id one=make(750),two=make(1500);
    auto& x=*p.track(one);x.fx={gain(-1.5f),Fx::Eq,gain(-6)};x.fx[1].phase=1;
    auto eq=x.fx[1].id;auto target=x.fx[2].id;
    x.volume=-10;x.output=group;x.sends[0].amount=.5f;
    AudioBlock out,clean;
    MixGraph graph(p,{},true),plain(p,{},true);
    int head=0;
    WorkProfile times;t.profile=&times;
    auto measure=[&](Id source,Id other){
        t.source=source;t.other=other;
        a.configure(rate,4096,Analyzer::BlackmanHarris);
        for(int i=0;i<8;++i){
            graph.render(head,1024,out,nullptr,&t);plain.render(head,1024,clean);
            CHECK(t.gotIn&&t.gotOut&&t.gotOther);
            CHECK(!times.truncated&&times.count>7&&times.elapsed>0);
            CHECK(times.latency==graph.latency()&&std::abs(times.budget-1024000./rate)<1e-4);
            std::set<Id> seen;
            for(int j=0;j<times.count;++j){
                auto m=times.items[j];
                CHECK(seen.insert(m.id).second);
                CHECK(m.ms>=0&&m.ms<=times.elapsed+.001f);
                if(m.id==eq||m.id==one)CHECK(m.latency==1280);
            }
            CHECK(seen.contains(eq)&&seen.contains(one)&&seen.contains(target)&&seen.contains(p.master.id));
            if(source==eq)CHECK(t.lagOut-t.lagIn>1024);
            for(int j=0;j<1024;++j)CHECK((out.master[j]-clean.master[j]).peak()==0);
            a.push(t,out.master);head+=1024;
        }
        a.compute(0);
        return a.level(Analyzer::Post,750)-a.level(Analyzer::Pre,750);
    };
    CHECK(std::abs(measure(target,two)+6)<.02f);
    CHECK(std::abs(a.peak(Analyzer::Other).hz-1500)<.1f&&a.level(Analyzer::Post,1500)<-105);
    CHECK(std::abs(measure(one,two)+7.5f)<.02f);
    CHECK(std::abs(measure(eq,two))<.02f);
    CHECK(std::abs(measure(group,one)+2)<.02f);
    CHECK(std::abs(measure(p.returns[0].id,one)+1)<.02f);
    CHECK(std::abs(measure(p.master.id,two)+3)<.02f);
    p.track(one)->mute=true;
    MixGraph muted(p,{},true);
    t.source=target;t.other=two;muted.render(0,512,out,nullptr,&t);
    CHECK(!t.gotIn&&!t.gotOut&&t.gotOther);
    for(int i=0;i<512;++i)CHECK(t.before[i].peak()==0&&t.after[i].peak()==0);
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER,"dummy");
    CHECK(SDL_Init(SDL_INIT_AUDIO));
    p.track(one)->mute=false;
    {
        Transport tr;tr.publish(p,{});tr.inspect(target,two);tr.profile(true);tr.play(0);
        VisualBlock block;
        auto get=[&](Id check){
            double until=now()+4;
            while(now()<until){
                while(tr.pop(block))if(block.source==check&&block.gotOut)return;
                SDL_Delay(1);
            }
            throw Error("Scope timeout");
        };
        get(target);CHECK(block.other==two&&block.gotOther);
        CHECK(block.times.count>7&&block.times.elapsed>0&&block.times.budget>0);
        tr.profile(false);tr.inspect(one);get(one);CHECK(!block.other&&!block.times.count);
        tr.stop();
    }
    std::cout<<"All 28 FFT settings, stereo, pre/post, overlay and analysis queue passed\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
