#include "check.hpp"
#include "audio/graph.hpp"
#include "audio/workers.hpp"
#include "storage.hpp"
#include <numeric>
using namespace ml;

static Project makeSession(int count,int rate=48000,int mode=2){
    Project p;p.master.fx.clear();p.rate=rate;
    for(auto& b:p.returns)b.fx.clear();
    auto& child=p.addGroup("Group");
    auto group=child.id;
    if(mode>0)child.fx={Fx::Comp};
    vector<Frame> buf(rate*3);
    for(size_t i=0;i<buf.size();++i){
        auto x=float(.018*std::sin(2*pi*974.*i/rate));
        buf[i]={x,x*.67f};
    }
    auto src=Source::fromPCM(std::move(buf),rate);
    for(int i=0;i<count;++i){
        auto& t=p.addTrack(fmt("Test %d",i));
        t.volume=-4-2*(i%3);
        t.pan=(i%7-3)*.06f;
        t.clips.push_back(Clip::audio(src));
        if(!mode)continue;
        if(i%4==0)t.output=group;
        t.fx.emplace_back(Fx::Eq).p[1]=float(i%8-2);
        t.fx.emplace_back(Fx::Comp).p[0]=-39;
        if(mode==1)continue;
        if(i%3==0)t.fx.emplace_back(Fx::Saturate).mix=.5f;
        if(i%5==1)t.fx.emplace_back(Fx::Limiter).p[3]=3;
        if(i%4==3)t.sends[0]={.3f,-.2f,true,false};
        if(i%5==3)t.sends[1]={.15f,.4f,false,false};
        if(i%3==0)t.fx[1].sidechain=p.tracks[0].id;
        auto& v=*t.lane(Target::Volume,0,0,true);
        v.set(0,-11);v.set(2,-3);
        if(i%3==2){
            auto& m=t.macros.modulators.emplace_back();
            m.wave=ModWave::Follower;m.source=p.tracks[1].id;
            m.smooth=1;m.connect(1);
        }
    }
    return p;
}
static void compare(const Project& p,Monitor m,bool offline,int lanes){
    m.threads=1;MixGraph a(p,m,offline);
    m.threads=lanes;MixGraph b(p,m,offline);
    CHECK(a.concurrency()==1&&b.concurrency()==lanes);
    CHECK(a.latency()==b.latency());
    AudioBlock x,y;
    ScopeBlock sa,sb;
    WorkProfile pa,pb;
    sa.profile=&pa;sb.profile=&pb;
    int64_t head=0;
    for(int i=0;i<97;++i){
        if(i==32){a.wrap();b.wrap();}
        if(i==44){a.reset();b.reset();head=8000;}
        auto& t=p.tracks[i%p.tracks.size()];
        sa.source=sb.source=(i%3==0)?t.fx.front().id:i%4==0?p.master.id:t.id;
        sa.other=sb.other=p.tracks[(i+7)%p.tracks.size()].id;
        sa.postFader=sb.postFader=i%2==1;
        int n=(i*947+91)%blockMax+1;
        a.render(head,n,x,nullptr,&sa);b.render(head,n,y,nullptr,&sb);
        head+=n;
        CHECK(x.ok&&y.ok&&x.levels.count==y.levels.count);
        CHECK(pa.workers==1&&pb.workers==lanes&&pa.count==pb.count);
        CHECK(x.levels.gain==y.levels.gain&&x.levels.id==y.levels.id);
        CHECK(sa.gotIn==sb.gotIn&&sa.gotOut==sb.gotOut&&sa.gotOther==sb.gotOther);
        CHECK(sa.lagIn==sb.lagIn&&sa.lagOut==sb.lagOut&&sa.lagOther==sb.lagOther);
        CHECK(sa.gotLimiter==sb.gotLimiter&&sa.gotCurve==sb.gotCurve);
        CHECK(sa.gainReduction==sb.gainReduction);
        auto match=[&](auto& first,auto& second){return !std::memcmp(first.data(),second.data(),size_t(n)*sizeof(Frame));};
        CHECK(match(x.master,y.master)&&match(x.before,y.before));
        if(!offline)CHECK(match(x.listen,y.listen)&&match(x.cue,y.cue));
        if(sa.gotIn)CHECK(match(sa.before,sb.before));
        if(sa.gotOut)CHECK(match(sa.after,sb.after));
        if(sa.gotOther)CHECK(match(sa.overlay,sb.overlay));
        auto order=[](const WorkProfile::Mark& a,const WorkProfile::Mark& b){return a.id<b.id;};
        std::sort(pa.items.begin(),pa.items.begin()+pa.count,order);
        std::sort(pb.items.begin(),pb.items.begin()+pb.count,order);
        for(int j=0;j<pa.count;++j)CHECK(pa.items[j].id==pb.items[j].id&&pa.items[j].latency==pb.items[j].latency);
    }
}
static void bench(int tracks,int mode,int n){
    auto p=makeSession(tracks,48000,mode);
    for(int threads:{1,0,2,4,6,8}){
        Monitor m;m.threads=threads;
        MixGraph g(p,m,false);
        AudioBlock out;
        vector<double> times;
        int64_t at=0;
        for(int i=-24;i<300;++i){
            if(at>119000)at=0;
            auto time=now();
            g.render(at,n,out);
            double ms=(now()-time)*1000.;at+=n;
            if(i>=0)times.push_back(ms);
        }
        std::sort(times.begin(),times.end());
        auto median=times[times.size()/2];
        std::cout<<fmt("%2d tracks | %s %4d sample block | set %d actual %d | median %.3f p95 %.3f p99 %.3f ms | %.1f%% time budget\n",
            tracks,mode==0?"dry":mode==1?"mix":"dsp",n,threads,g.concurrency(),median,times[284],times[296],median*4800./n);
    }
}
int main(int argc,char** argv)try{
    enableFloatMode();
    if(argc>1&&string_view(argv[1])=="--bench"){
        if(argc>4)bench(std::atoi(argv[2]),std::atoi(argv[3]),std::atoi(argv[4]));
        else for(auto [tracks,mode,n]:{std::array<int,3>{8,0,512},{4,1,128},{12,1,512},{24,2,512},{32,1,1024}})bench(tracks,mode,n);
        return 0;
    }
    {
        AudioWorkers pool(5,false);
        std::array<int,113> done{};
        for(int i=0;i<700;++i){
            done.fill(0);
            pool.run(113,[&](int n,int thread){CHECK(thread>=0&&thread<5);++done[n];});
            for(auto v:done)CHECK(v==1);
        }
        bool caught=false;
        try{pool.run(30,[](int i,int){if(i==2)throw Error("Test error");});}catch(const Error&){caught=true;}
        CHECK(caught);
        done.fill(0);pool.run(113,[&](int i,int){done[i]=3;});
        for(auto v:done)CHECK(v==3);
    }
    auto p=makeSession(12);
    auto& a=p.tracks[1];auto& b=p.tracks[3];
    a.fx.push_back(Fx::Spectral);
    b.clips.front().speed=.9f;
    p.groups[0].sends[0].amount=.1f;p.returns[1].fx={Fx::Delay};
    p.tracks[7].trackDelay=-3.2;
    p.tracks[6].mute=true;
    p.tracks[9].lane(Target::Trim,0,0,true)->set(0,-6);
    auto pattern=Clip::pattern(0,4,p);
    Note probe;probe.key=69;probe.beat=0;probe.length=1;
    pattern.notes.push_back(probe);
    p.tracks[11].clips={pattern};
    Monitor m;m.pfl={b.id,a.id};m.motionBus=p.tracks[5].id;
    for(int n:{2,4,8})compare(p,m,false,n);
    compare(p,m,true,3);
    p.tracks[2].solo=p.tracks[3].solo=true;
    compare(p,m,false,2);
    p.tracks[2].solo=p.tracks[3].solo=false;
    {
        std::unique_ptr<MixGraph> current;
        AudioBlock buffer;
        for(int i=0;i<55;++i){
            p.tracks[i%12].pan=std::sin(i*.1f);
            m.threads=2+(i/7)%3;
            auto n=std::make_unique<MixGraph>(p,m,false,current.get());
            n->render(i*217,217,buffer);CHECK(buffer.ok);
            current=std::move(n);
        }
    }
    auto light=makeSession(6,48000,0);
    CHECK(MixGraph(light,{},false).concurrency()==1);
    AudioWorkers::preference(1);
    CHECK(MixGraph(p,{},false).concurrency()==1);
    AudioWorkers::preference(0);
    if(AudioWorkers::available()>1)CHECK(MixGraph(p,{},false).concurrency()>1);
    AudioWorkers::background(true);
    CHECK(MixGraph(p,{},true).concurrency()==1);
    AudioWorkers::background(false);
    std::cout<<"1-8 thread deterministic mix, send timing, isolated scopes, profiling, graph replacement and exception propagation OK\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
