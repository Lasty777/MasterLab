#include "check.hpp"
#include "audio/parallel.hpp"
#include "storage.hpp"

using namespace ml;
namespace {
constexpr int rate=48000;
Slot group(SplitMode mode,int count=2){
    Slot h(Fx::Parallel);
    auto parts=make_shared<Branches>();parts->mode=mode;parts->count=count;
    h.split=parts;
    split::zones(h,count);
    return h;
}
Slot level(Id parent,int branch,float gain=0){
    Slot u(Fx::Utility);u.p[4]=0;u.p[0]=gain;u.parent=parent;u.branch=branch;return u;
}
Slot linear(Id parent,int branch,int order){
    Slot eq(Fx::Eq);eq.parent=parent;eq.branch=branch;eq.phase=order;
    for(int i=0;i<8;++i)eq.p[i*6+5]=0;
    return eq;
}
vector<Frame> noise(int n){
    uint32_t r=17463;
    auto random=[&](){r=r*1664525u+1013904223;return float(int32_t(r))*.00000000021f;};
    vector<Frame> x(n);
    for(auto& f:x)f={random(),random()};return x;
}
vector<Frame> process(Rack& rack,const Bus& b,int sr,vector<Frame> data,int block=239,bool live=false,int64_t start=0){
    MidiBuffer none;
    for(int i=0;i<int(data.size());i+=block){
        int n=std::min(block,int(data.size())-i);
        CHECK(rack.process(b,{data.data()+i,size_t(n)},{sr,start+i,120,none,!live}));
    }
    return data;
}
void identity(){
    float largest=0;
    for(int sr:{8000,44100,48000,88200,96000,192000}){
        for(int i=0;i<int(SplitMode::Count);++i){
            auto mode=SplitMode(i);auto h=group(mode,4);h.mix=.67f;h.p[0]=64;
            if(mode==SplitMode::Sum)for(int j=0;j<4;++j)h.p[split::part(j)]=toDb(.25f);
            Bus b;b.fx={linear(0,0,1),h,linear(h.id,0,2),linear(h.id,1,1),level(h.id,1),linear(0,0,1)};
            int pre=h.split->bands()?partition+crossoverSize(sr)/2:0;
            int latency=pre+2*1280+4352;
            Rack rack;rack.build(b,sr);
            CHECK(rack.latency==latency);
            auto x=noise(2000+latency);
            auto y=process(rack,b,sr,x);
            for(size_t j=0;j<x.size();++j){
                auto target=j<size_t(latency)?Frame{}:x[j-latency];
                largest=std::max(largest,(y[j]-target).peak());
            }
            rack.reset();
            auto alternate=process(rack,b,sr,x,1024);
            for(size_t j=0;j<x.size();++j)CHECK((y[j]-alternate[j]).peak()<1e-6);
        }
    }
    std::cout<<"48 unity tests at six rates in all eight modes, serial, parallel and dry delays, max error "<<largest<<std::endl;
    CHECK(largest<3e-6f);
}
void testBands(){
    auto h=group(SplitMode::Bands4,4);
    auto settings=make_shared<Branches>(*h.split);settings->cuts={300,1400,6000};h.split=settings;
    double worst=0;
    std::array<double,4> frequencies={60,800,3200,10000};
    for(int i=0;i<4;++i){
        Bus b;b.fx={h};b.fx[0].p[split::part(i,split::Solo)]=1;
        for(int j=0;j<4;++j){
            Rack rack;rack.build(b,rate);
            vector<Frame> x(12000);
            for(int k=0;k<12000;++k)x[k].l=.3f*float(std::sin(2*pi*frequencies[j]*k/rate));
            auto y=process(rack,b,rate,x,503);
            double diff=0;
            for(int n=4000;n<10000;++n)diff+=std::pow(y[n].l-(i==j?x[n-rack.latency].l:0),2);
            worst=std::max(worst,std::sqrt(diff/6000)/.3);
        }
    }
    std::cout<<"Four-band solo, largest residual "<<toDb(float(worst))<<" dB"<<std::endl;
    CHECK(worst<.0005);
}
void automation(){
    auto h=group(SplitMode::Zones);auto id=h.id;
    Bus b;b.fx={h,level(id,0),level(id,1,-12)};
    auto* l=b.lane(Target::Parameter,id,0,true);
    l->set(0,0);l->set(1024./rate,127);
    vector<Frame> x(1025,{1,-1});
    Rack r;r.build(b,rate);auto y=process(r,b,rate,x,511);
    for(int i=0;i<=1024;++i){
        auto t=clamp((127*i/1024.f-48)/31,0.f,1.f);
        CHECK(std::abs(y[i].l-std::lerp(1.f,toGain(-12),t))<.00005f);
    }
    b.lanes.clear();
    auto& macro=b.mapMacro(0,id,split::selector);macro.low=0;macro.high=127;
    l=b.lane(Target::Macro,0,0,true);l->set(0,0);l->set(1024./rate,100);
    Rack mapped;mapped.build(b,rate);auto z=process(mapped,b,rate,x,87);
    for(int i=0;i<=1024;++i)CHECK((z[i]-y[i]).peak()<.0001f);
    b.lanes.clear();b.macros={};b.fx[0].enabled=false;
    Rack disabled;disabled.build(b,rate);
    auto dry=process(disabled,b,rate,x);
    for(int i=0;i<=1024;++i)CHECK((dry[i]-x[i]).peak()==0);
    h=group(SplitMode::Blend);b.fx={h,level(h.id,0),level(h.id,1)};
    b.fx[0].p[split::part(0,split::Flip)]=1;
    Rack null;null.build(b,rate);
    for(auto f:process(null,b,rate,x))CHECK(!f.peak());
    std::cout<<"Sample-exact selector and macro, whole-rack bypass, polarity null OK"<<std::endl;
}
void continuity(){
    auto h=group(SplitMode::Bands3,3);
    auto slow=linear(h.id,1,1);
    auto comp=level(h.id,1);comp.sidechain=10;
    Bus b;b.fx={h,level(h.id,0),slow,comp};Rack one;one.build(b,rate,nullptr,97);
    CHECK(one.latency==2560&&one.path.front().group->lanes[1].nodes[1].sideAlign->size()==2657);
    auto x=noise(5000);
    auto first=process(one,b,rate,x,333,true);
    auto next=make_shared<Branches>(*b.fx[0].split);next->cuts={500,3500,10000};b.fx[0].split=next;
    Rack two;two.build(b,rate,&one,97);
    CHECK(one.path.front().group->memory==two.path.front().group->memory);
    auto second=process(two,b,rate,x,743,true,5000);
    for(int i=0;i<5000;++i)CHECK((second[i]-x[(i+5000-2560)%5000]).peak()<1e-6);
    MidiBuffer empty;ScopeBlock s;s.source=h.id;s.other=comp.id;s.begin(10000,two.latency);
    WorkProfile profile;s.profile=&profile;
    CHECK(two.process(b,{x.data(),500},{rate,10000,120,empty,false,nullptr,{},nullptr,{},0,&s}));
    CHECK(s.gotIn&&s.gotOut&&s.gotOther&&s.lagIn==0&&s.lagOut==2560&&s.lagOther==2560);
    CHECK(profile.count==4);
    std::array<BandLevels,8> meters;int count=0;two.meters(meters,count);
    CHECK(count==1&&meters[0].id==h.id&&meters[0].levels[1]>0);
    std::cout<<"Filter move with uninterrupted memory, nested sidechain PDC, scope, profile and meters OK"<<std::endl;
}
void persistence(){
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    auto h=group(SplitMode::Blend,3);auto spec=make_shared<Branches>(*h.split);
    spec->names[0]="Чистый";spec->cuts[0]=178;h.split=spec;
    Project p;auto& master=p.master;
    master.fx={Fx::Utility,h,Fx::Delay,Fx::Comp,Fx::Limiter};
    auto a=master.fx[2].id,d=master.fx[3].id;
    CHECK(split::assign(master.fx,d,h.id,1));
    CHECK(split::assign(master.fx,a,h.id,0));
    CHECK(master.fx[2].id==a&&master.fx[3].id==d);
    CHECK(!split::assign(master.fx,h.id,h.id,1));
    auto& link=master.mapMacro(1,h.id,split::part(1));link.low=-18;link.high=0;
    auto path=temp.dir/"rack.mlab";saveProject(p,path);
    auto result=loadProject(path,dirs,{});
    auto& after=result.project.master.fx;
    CHECK(after.size()==5&&*after[1].split==*spec&&after[3].parent==h.id&&after[3].branch==1);
    auto preset=temp.dir/"rack.mlp";savePreset(master.fx,preset,master.macros);
    Macros macros;auto fx=loadPreset(preset,dirs,{},&macros);
    CHECK(fx[1].id!=h.id&&fx[2].parent==fx[1].id&&fx[3].parent==fx[1].id);
    CHECK(macros.mappings[0].slot==fx[1].id);
    CHECK(split::assign(fx,fx[2].id,fx[1].id,-1,true)&&fx[1].type==Fx::Delay&&!fx[1].parent);
    fx.erase(fx.begin()+2);split::order(fx);
    CHECK(fx.size()==4&&fx[2].type==Fx::Comp&&!fx[2].parent);
    std::cout<<"Independent child IDs, routing edits, localized labels, project and preset roundtrip OK"<<std::endl;
}
}
int main()try{
    identity();testBands();automation();continuity();persistence();return 0;
}catch(std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
