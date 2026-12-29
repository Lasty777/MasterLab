#include "check.hpp"
#include "audio/alignment.hpp"
#include "audio/time_shift.hpp"
#include "storage.hpp"
using namespace ml;
namespace {
uint32_t seed=47;
float noise(){seed=seed*1664525u+1013904223u;return (seed>>8)/8388608.f-1.f;}
float chirp(double t){
    // Calibration sweep with independently moving partials.
    return float((.23*std::sin((113+8522*t)*2*pi*t)+.18*std::sin((821+3504*t)*2*pi*t)+.07*std::sin(230*t))*std::min(1.,std::abs(t)*15));
}
vector<Frame> render(Project p,int n,int block=512){
    MixGraph graph(p,{},true);AudioBlock data;
    vector<Frame> out(n);
    auto lag=graph.latency();
    for(int i=0;i<n+lag;i+=block){
        int count=std::min(n+lag-i,block);graph.render(i,count,data);CHECK(data.ok);
        for(int j=0;j<count;++j)if(i+j>=lag)out[i+j-lag]=data.master[j];
    }
    return out;
}
void exact(int rate,int shift,bool group){
    Project p;p.master.fx.clear();p.rate=rate;
    const int origin=rate/4+19;
    vector<Frame> pcm(rate);pcm[origin]={.22f,-.2f};
    auto src=Source::fromPCM(std::move(pcm),rate);
    auto id=p.addTrack("Offset").id;
    auto& t=*p.track(id);t.clips.push_back(Clip::audio(src));
    t.trackDelay=shift*1000./rate;
    if(group){
        t.output=p.addGroup("Bus").id;t.fx={Fx::Eq};t.fx[0].phase=1;
        p.groups.front().fx={Fx::Eq};p.groups[0].fx[0].phase=1;
        t.sends[0].amount=1;t.sends[0].pre=true;p.returns[0].fx.clear();
    }
    auto& steady=p.addTrack("Zero");steady.clips.push_back(Clip::audio(src));
    auto samples=render(p,rate+std::max(0,shift),339);
    for(int i=0;i<int(samples.size());++i){
        auto expected=(*src)[i]+(*src)[i-shift]*(group?2.f:1.f);
        CHECK((samples[i]-expected).peak()<3.e-6f);
    }
    CHECK(frames(p.duration(),rate)==rate+std::max(0,shift));
}
}
int main()try{
    enableFloatMode();
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    for(int rate:{8000,44100,48000,96000,192000}){
        for(int shift:{-rate/4,-7,0,13,rate/4}){
            exact(rate,shift,true);exact(rate,shift,false);
        }
    }
    std::cout<<"Whole-sample offsets, both signs, nested FIR, sends and duration passed"<<std::endl;
    double worst=0;
    for(int rate:{44100,48000,96000,192000})for(double shift:{-563.37,-2.5,0.,28.,43.25,441.82,1199.}){
        Project p;p.master.fx.clear();p.rate=rate;
        vector<Frame> left(rate),right(rate);
        for(int i=0;i<rate;++i){
            auto a=chirp(double(i)/rate),b=chirp((i-shift)/rate);
            left[i]={a,a};right[i]={-.62f*b+.004f*noise(),-.62f*b+.004f*noise()};
        }
        Id a=p.addTrack("A").id,b=p.addTrack("B").id;
        auto& ref=*p.track(a);auto& track=*p.track(b);
        ref.clips.push_back(Clip::audio(Source::fromPCM(std::move(left),rate)));
        track.clips.push_back(Clip::audio(Source::fromPCM(std::move(right),rate)));
        ref.fx={Fx::Eq};ref.fx[0].phase=1;ref.trackDelay=3.5;
        track.trackDelay=2;track.fx={Fx::Utility};track.fx[0].p[4]=0;track.output=p.addGroup("Group").id;
        auto pair=phaseSignals(p,a,b,dirs,{.05,.86});
        auto result=measurePhase(pair,{PhaseChannel::Auto,100,true});
        std::cout<<rate<<" Hz actual "<<shift<<" found "<<result.lag<<", correlation "<<result.coefficient<<", runner up "<<result.runnerUp<<std::endl;
        CHECK(std::abs(result.lag-shift)<.025&&result.invert&&result.coefficient<-.985f&&result.confident);
        CHECK(std::abs(result.delayMs-3.5+shift*1000/rate)<.001);
        worst=std::max(worst,std::abs(result.lag-shift));
        track.trackDelay=result.delayMs;track.invert=result.invert;
        auto corrected=render(p,rate);
        double energy=0,err=0;
        for(int i=rate/8;i<rate*4/5;++i){
            double expect=1.62*chirp(i/double(rate)-.0035);
            energy+=expect*expect;
            err+=std::pow(corrected[i].l-expect,2);
        }
        std::cout<<"mix rms error "<<std::sqrt(err/energy)<<std::endl;
        CHECK(std::sqrt(err/energy)<.02);
        if(rate==48000&&shift==-563.37){
            auto preview=previewPhase(pair,result.delayMs,result.invert);
            CHECK(preview.before->count==pair.length&&preview.after->count==pair.length);
            double aa=0,bb=0;
            for(int i=0;i<preview.before->count;++i){
                aa+=std::pow((*preview.before)[i].l,2);
                bb+=std::pow((*preview.after)[i].l,2);
            }
            CHECK(bb>1.5*aa&&preview.after->peak<.86);
            auto frozen=freezeTrack(p,b,dirs,temp.dir);
            track.frozen=Source::read(frozen,temp.dir);track.frozenFile=frozen;
            auto after=render(p,rate,127);
            for(int i=0;i<rate;++i)CHECK((after[i]-corrected[i]).peak()<.00001f);
            auto copy=p.captureMix("Phase");track.trackDelay=0;track.invert=false;
            p.recallMix(*copy);CHECK(track.trackDelay==result.delayMs&&track.invert);
            p.versions[0]=copy;
            auto file=temp.dir/"phase.mlab";saveProject(p,file);
            auto saved=loadProject(file,dirs,{});
            CHECK(saved.project.track(b)->trackDelay==result.delayMs);
            bool cancelled=false;
            try{measurePhase(pair,{},[](float){throw Cancelled{};});}catch(const Cancelled&){cancelled=true;}
            CHECK(cancelled);
        }
    }
    std::cout<<"Worst delay error "<<worst<<" sample"<<std::endl;
    {
        PhaseSignals p;p.rate=48000;p.padding=12400;p.length=12000;
        auto src=[&](int mode){
            vector<Frame> data(2*p.padding+p.length);
            for(int i=0;i<int(data.size());++i){
                float x=mode==1?.4f*std::sin(2*pi*i/120.):mode==0?0:noise();
                data[i]={x,-x};
            }
            return Source::fromPCM(std::move(data),p.rate);
        };
        p.a=p.b=src(1);
        auto r=measurePhase(p,{PhaseChannel::Side,25,true});
        CHECK(!r.confident&&r.runnerUp>.99);
        p.a=src(2);p.b=src(3);
        CHECK(!measurePhase(p,{}).confident);
        p.b=src(0);bool rejected=false;
        try{measurePhase(p,{});}catch(const Error&){rejected=true;}
        CHECK(rejected);
    }
    std::cout<<"Periodicity, unrelated recordings, silence, polarity and freeze passed"<<std::endl;
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
