#include "check.hpp"
#include "audio/mastering.hpp"
#include "storage.hpp"
using namespace ml;
namespace {
void agree(const Project& p,const Paths& paths,const Analysis& scan,const Source& s){
    int64_t i=0;float diff=0;
    auto a=analyze(p,paths,{},{},[&](auto x){for(auto v:x)diff=std::max(diff,(v-s[i++]).peak());});
    CHECK(i==s.count&&diff<.000003f);
    CHECK(std::abs(a.wet.integrated-scan.wet.integrated)<.001f&&std::abs(a.wet.truePeak-scan.wet.truePeak)<.001f);
}
}
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    Project p;p.rate=48000;
    uint32_t seed=73;
    auto noise=[&](){seed=1664525u*seed+1013904223u;return (seed>>8)/8388608.f-1.f;};
    vector<Frame> buf(48000*3);
    for(int i=0;i<int(buf.size());++i){
        double t=double(i)/p.rate;
        float z=float(std::sin(2*pi*t*187))*float(.12+.08*std::cos(2*pi*t*2.35));
        auto side=float(std::sin(t*2*pi*67))*.039f+noise()*.003f;
        buf[i]={z+.004f+side+noise()*.042f,z-.003f-side+noise()*.04f};
    }
    Path input=temp.dir/"Input.wav";
    {Writer w(input,{Format::Float32,48000,false},buf.size());w.write(buf);w.finish();}
    auto audio=Source::read(input,temp.dir);
    p.addTrack("Signal").clips.push_back(Clip::audio(audio));
    p.master.volume=-1.5f;p.master.pan=.08f;p.master.width=.94f;
    p.master.lane(Target::Volume,0,0,true)->points={{0,-1.5f},{2,-.8f}};
    p.master.fx={Fx::Eq,Fx::Limiter};p.master.fx.front().p[7]=3.5f;
    auto keep=p.master.fx.front().id,lim=p.master.fx.back().id;
    auto data=make_shared<Analysis>(scanSource(*audio));
    for(int i=0;i<2;++i){p.references[i].src=audio;p.references[i].analysis=data;p.references[i].file=input;}
    auto study=measureMaster(p,dirs);
    CHECK(study.before&&study.reuseLimiter&&study.keep==1&&study.reference&&study.combined);
    CHECK(study.raw.wet.dc>.0005f&&study.bassSide>0);
    agree(p,dirs,study.original,*study.before);
    for(int i=0;i<int(MasterStyle::Count);++i){
        MasterConfig config;config.preset(MasterStyle(i));
        auto result=makeMaster(study,config,dirs);
        CHECK(!result.over&&!result.limited&&result.maxReduction<=config.budget+.15f);
        CHECK(result.rack.back().type==Fx::Limiter&&result.rack.back().id==lim);
        if(config.style==MasterStyle::Level)CHECK(result.rack.size()==1);
        else CHECK(result.rack.front().type==Fx::Utility);
        std::cout<<masterStyleName(config.style).en<<"  "<<result.report.summary()<<"   GR "<<result.maxReduction<<"\n";
        Project edited=p;applyMaster(edited,study,result);
        CHECK(edited.master.fx[0].id==keep&&edited.master.lanes.size()==1);
        agree(edited,dirs,result.report,*result.after);
        if(config.style==MasterStyle::Natural){
            auto dest=temp.dir/"Mastered.mlab";saveProject(edited,dest);
            auto copy=loadProject(dest,dirs,{});CHECK(copy.warnings.empty());
            auto again=measureMaster(copy.project,dirs);
            CHECK(again.keep==1&&again.refresh);
            agree(edited,dirs,again.original,*again.before);
            auto b=makeMaster(again,config,dirs);applyMaster(copy.project,again,b);
            CHECK(copy.project.master.fx.size()==edited.master.fx.size());
        }
    }
    p.master.lane(Target::Parameter,lim,0,true)->points={{0,1},{1,4}};
    auto custom=measureMaster(p,dirs);CHECK(custom.keep==2&&!custom.reuseLimiter);
    agree(p,dirs,custom.original,*custom.before);
    MasterConfig x;x.preset(MasterStyle::Level);x.target=-5;x.ceiling=-2;x.budget=.3f;
    auto dense=makeMaster(custom,x,dirs);
    CHECK(!dense.over&&dense.limited&&dense.report.wet.truePeak<=x.ceiling+.03f);
    bool interrupted=false;
    try{makeMaster(custom,x,dirs,[](float v){if(v>.2)throw Cancelled();});}catch(const Cancelled&){interrupted=true;}
    CHECK(interrupted&&p.master.fx.size()==2);
    p.master.fx.emplace_back(Fx::Eq);bool stale=false;
    try{applyMaster(p,custom,dense);}catch(const Error&){stale=true;}
    CHECK(stale);
    PCMStore pcm(temp.dir,p.rate);
    for(int i=0;i<5;++i)pcm.append(buf);
    auto longSound=pcm.finish();
    CHECK(longSound->count==int64_t(5*buf.size())&&((*longSound)[4*buf.size()+700]-buf[700]).peak()==0);
    std::cout<<"Mapped preview, target, measured ceilings, protected automation, cache reuse, cancellation and all sample comparisons passed\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
