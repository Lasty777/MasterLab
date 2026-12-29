#include "check.hpp"
#include "audio/motion.hpp"
#include "audio/graph.hpp"
#include "audio/quality.hpp"
#include "audio/duplicate.hpp"
#include "audio/mastering.hpp"
#include "storage.hpp"

using namespace ml;
namespace {
constexpr int rate=48000;
const int length=rate;
vector<Frame> render(const Project& p,int step,bool offline=true,Id meter=0){
    Monitor monitor;monitor.motionBus=meter;
    MixGraph graph(p,monitor,offline);
    AudioBlock out;
    vector<Frame> result;
    result.reserve(length);
    for(int at=0;at<length+graph.latency();at+=step){
        int count=std::min(step,length+graph.latency()-at);
        graph.render(at,count,out);
        CHECK(out.ok);
        if(meter)CHECK(out.levels.motion.count&&out.levels.motion.values[0].output>=0&&out.levels.motion.values[0].output<=1);
        for(int i=0;i<count;++i)if(at+i>=graph.latency())result.push_back(out.master[i]);
    }
    CHECK(int(result.size())==length);
    return result;
}
void equal(const vector<Frame>& a,const vector<Frame>& b,float tolerance=1.e-6f){
    CHECK(a.size()==b.size());
    for(size_t i=0;i<a.size();++i)if((a[i]-b[i]).peak()>tolerance){
        std::cerr<<"Sample "<<i<<" "<<a[i].l<<" / "<<b[i].l<<"\n";
        CHECK(false);
    }
}
Slot delayed(int ms){Slot m(Fx::Limiter);m.p[3]=float(ms);return m;}
}
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    Project p;p.master.fx.clear();p.bpm=120;p.rate=rate;
    const auto file=temp.dir/"Input.wav";
    vector<Frame> flat(length,{.08f,.08f});
    Writer w(file,{Format::Float32,rate,false});w.write(flat);w.finish();
    auto src=Source::read(file,dirs.cache);
    auto& t=p.addTrack("Signal");
    t.clips.push_back(Clip::audio(src));
    auto& d=t.macros.modulators.emplace_back();
    d.smooth=0;d.beats=1;d.connect(1);
    auto first=render(p,1024);
    equal(first,render(p,17,false,t.id));
    CHECK(std::abs(first[0].r-.028f)<.00001f);
    CHECK(std::abs(first[12000].l-.028f)<.00001f);
    CHECK(std::abs(first[24000].r-.028f)<.00001f);
    for(int mode=0;mode<int(ModWave::Follower);++mode){
        d.wave=ModWave(mode);d.phase=73;d.restart=.75f;d.skew=-18;d.steps=mode%2?7.f:0.f;
        d.frequency=7.1f;d.sync=mode%2;d.smooth=3;d.constrain();
        equal(render(p,1024),render(p,113));
    }
    d.wave=ModWave::Hold;d.smooth=0;d.steps=0;d.restart=0;d.sync=true;d.skew=d.phase=0;
    auto random=render(p,99);
    d.seed+=111;CHECK((random[100]-render(p,237)[100]).peak()>1.e-5f);
    d.seed-=111;
    {
        MixGraph g(p,{},true);AudioBlock block;
        for(int j:{35000,25000,42000,0}){
            g.reset();g.render(j,137,block);CHECK((block.master[0]-random[j]).peak()<1.e-6f);
        }
    }
    d.wave=ModWave::Rise;
    d.links.clear();d.connect(firstMacroTarget);
    t.fx={delayed(7),Fx::Utility,Fx::Eq};t.fx[1].p[4]=0;t.fx.back().enabled=false;
    auto& map=t.mapMacro(0,t.fx[1].id,0);map.low=-12;map.high=0;
    auto ramp=render(p,1024);
    equal(ramp,render(p,29));
    for(int j:{0,25,12000,23999,24000,30000})
        CHECK(std::abs(toDb(ramp[j].l/.08f)-(-12+12*(j%24000)/24000.f))<.003f);
    auto* a=t.lane(Target::Parameter,t.fx[1].id,0,true);a->set(0,-2);
    CHECK(std::abs(toDb(render(p,129)[100].l/.08f)+2)<.003f);
    a->enabled=false;
    t.mapMacro(0,t.fx[2].id,7);t.fx[2].phase=1;
    CHECK(phaseAutomated(t.fx[2],t));
    d.enabled=false;CHECK(!phaseAutomated(t.fx[2],t));d.enabled=true;
    {
        auto check=p;
        auto& copy=check.tracks[0];
        copy.fx.clear();copy.lanes.clear();copy.macros.mappings.clear();
        copy.macros.modulators[0].links={{0,-6,0,true,true}};
        copy.lane(Target::Volume,0,0,true)->set(0,-6);
        for(int j:{0,6000,12000,18000})
            CHECK(std::abs(toDb(render(check,433)[j].l/.08f)-(-12+6*j/24000.f))<.003f);
        copy.macros.modulators[0].links[0].relative=false;
        CHECK(std::abs(toDb(render(check,433)[0].l/.08f)+6)<.003f);
        copy.macros.modulators[0].links={{3,0,1,false,true}};
        copy.sends[0].amount=0;copy.volume=0;copy.lanes.clear();
        check.returns[0].fx={delayed(6)};check.returns[0].volume=0;
        auto& group=check.addGroup("Bus");group.fx={delayed(4)};
        copy.output=group.id;
        auto before=render(check,313);
        auto printed=check;
        auto transfer=printModulation(check,copy.id,3,dirs);
        CHECK(transfer.target==Target::SendA&&transfer.points.size()<20);
        applyModulation(printed.tracks[0],std::move(transfer));
        CHECK(!printed.tracks[0].macros.drives(3));
        equal(before,render(printed,185),.00003f);
        auto send=render(check,89);
        equal(send,render(check,1024));
        for(int j:{0,6000,12000,18000,26000})
            CHECK(std::abs(send[j].l-.08f*(1+(j%24000)/24000.f))<.00001);
    }
    d.wave=ModWave::Shape;d.curve.points={{0,.05f,-.5f},{.4,.9f,.3f,true},{.6,.33f},{1,.1f}};
    d.name="Кривая 4";d.steps=0;d.smooth=13;d.skew=6;d.seed=4505;
    d.connect(1);d.links.back().enabled=false;
    saveProject(p,temp.dir/"Motion.mlab");
    auto restored=loadProject(temp.dir/"Motion.mlab",dirs,{});
    CHECK(restored.warnings.empty());
    const auto& mod=restored.project.tracks[0].macros.modulators[0];
    CHECK(mod.id==d.id&&mod.name==d.name&&mod.seed==4505&&mod.smooth==13);
    CHECK(mod.curve.points.size()==4&&mod.curve.points[1].hold&&mod.links.size()==2&&!mod.links.back().enabled);
    equal(render(p,141),render(restored.project,1024));
    auto preset=temp.dir/"Bank.mlp";
    savePreset(t.fx,preset,t.macros);
    Macros bank;auto slots=loadPreset(preset,dirs,{},&bank);
    CHECK(bank.modulators[0].id!=d.id&&bank.modulators[0].name==d.name&&slots.size()==3);
    auto copy=duplicateTrack(t,dirs,p.rate);
    CHECK(copy.macros.modulators[0].id!=d.id&&copy.macros.mappings[0].slot==copy.fx[1].id);
    {
        Project mix;mix.master.fx={delayed(3)};mix.rate=rate;
        vector<Frame> pulses(length);
        for(int j=733;j<9999;++j)pulses[j]={.5f,-.5f};
        auto& trigger=mix.addTrack("Key");trigger.mute=true;
        trigger.clips.push_back(Clip::audio(Source::fromPCM(std::move(pulses),rate,{})));
        auto key=trigger.id;
        auto& in=mix.addTrack("Bed");in.clips.push_back(Clip::audio(src));in.fx={delayed(4)};
        auto& group=mix.addGroup("Sub");in.output=group.id;
        group.fx={delayed(9)};
        auto& e=group.macros.modulators.emplace_back();e.wave=ModWave::Follower;
        e.smooth=e.attack=e.release=0;e.source=key;e.floor=-40;e.ceiling=-8;
        e.connect(0);
        auto duck=render(mix,16);
        equal(duck,render(mix,933));
        for(int i=0;i<length;++i)CHECK(std::abs(duck[i].l-.08f*toGain(i>=733&&i<9999?-9.f:0.f))<.000004);
        Project edit=mix;
        auto lane=printModulation(mix,group.id,0,dirs);
        CHECK(lane.points.size()<=8);
        applyModulation(edit.groups[0],lane);
        equal(duck,render(edit,1024));
        e.detector=2;equal(render(mix,173),flat);e.detector=3;equal(render(mix,200),duck);
        e.detector=1;e.attack=3;e.release=215;e.smooth=10;e.highpass=300;e.lowpass=4400;
        equal(render(mix,171),render(mix,798));
        edit=mix;edit.groups[0].lane(Target::Volume,0,0,true)->set(0,-1);
        auto scan=render(edit,815);
        auto recorded=printModulation(edit,group.id,0,dirs);
        CHECK(recorded.points.size()<2000);
        applyModulation(edit.groups[0],recorded);
        auto replay=render(edit,449);
        float maxError=0;
        for(int i=0;i<length;++i)maxError=std::max(maxError,std::abs(toDb(scan[i].l)-toDb(replay[i].l)));
        CHECK(maxError<.0061f);
        std::cout<<"Envelope recording: "<<recorded.points.size()<<" points for "<<length<<" samples, peak error "<<maxError<<" dB\n";
        e.highpass=0;e.lowpass=20000;e.detector=0;
        mix.master.macros.modulators=group.macros.modulators;group.macros.modulators.clear();
        auto study=measureMaster(mix,dirs);
        CHECK(study.full);
        auto original=render(mix,577);
        for(int j:{0,4400,32000})CHECK(std::abs(study.before->samples[j].l-original[j].l)<1.e-5f);
        MasterConfig config;config.preset(MasterStyle::Level);config.target=-26;
        auto result=makeMaster(study,config,dirs);
        applyMaster(mix,study,result);
        auto after=render(mix,512);
        for(int j:{0,4400,32000})CHECK(std::abs(result.after->samples[j].l-after[j].l)<1.e-5f);
    }
    std::cout<<"Motion waveforms, seeks, ramps, send/group PDC, envelope detector, master replay, project/preset OK\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
