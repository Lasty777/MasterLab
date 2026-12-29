#include "check.hpp"
#include "storage.hpp"
#include "audio/quality.hpp"
using namespace ml;
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    Project p;
    auto& t=p.addTrack("A");
    t.clips.push_back(Clip::audio(Source::fromPCM(vector<Frame>(48000,{.5f,-.5f}),48000,{})));
    Writer w(temp.dir/"signal.wav",{Format::Float32,48000,false});
    w.write({t.clips[0].src->samples,48000});w.finish();t.clips[0].file=temp.dir/"signal.wav";
    auto& b=p.master;
    b.fx={Fx::Utility,Fx::Utility,Fx::Eq};b.fx[2].enabled=false;
    b.fx[0].p[4]=b.fx[1].p[4]=0;
    auto a=b.fx[0].id,id=b.fx[1].id;
    auto& x=b.mapMacro(0,a,0);
    CHECK(x.valid(b.fx[0])&&std::abs(x.at(b.fx[0],b.macroAt(0,0)))<.02);
    x.low=-12;x.high=0;
    auto& y=b.mapMacro(0,id,0);
    CHECK(std::abs(y.at(b.fx[1],b.macroAt(0,0)))<.02);
    y.low=6;y.high=-6;
    auto& bank=b.macros;
    auto& dial=bank.dials[0];dial.value=0;dial.name="Morph";
    bank.store(0,"A");dial.value=100;bank.store(1,"B");
    bank.morph(0,1,.5);CHECK(dial.value==50);b.applyMacros();
    CHECK(std::abs(b.fx[0].p[0]+6)<.01&&b.fx[1].p[0]==0);
    bank.recall(0);CHECK(dial.value==0);
    dial.protect=true;bank.randomize(41,100);bank.recall(1);CHECK(dial.value==0);
    dial.protect=false;bank.recall(1);CHECK(dial.value==100);
    auto render=[&]{
        MixGraph graph(p,{},true);AudioBlock block;graph.render(0,256,block);
        return toDb(block.master[50].l/.5f);
    };
    CHECK(std::abs(render()+6)<.01f);
    b.macros.mappings[1].on=false;
    b.fx[1].p[0]=0;
    auto* l=b.lane(Target::Macro,0,0,true);
    l->set(0,0);l->set(1,100);l->midiCC=22;l->midiChannel=3;
    // render() reads sample 50. Continuous automation must not round to the dial step.
    const float rampDb=-12.f+12.f*50.f/48000;
    CHECK(std::abs(render()-rampDb)<.0002f);
    CHECK(std::abs(b.macroAt(0,.5)-50)<.01);
    auto* direct=b.lane(Target::Parameter,a,0,true);
    direct->set(0,3);CHECK(std::abs(render()-3)<.01f);
    direct->enabled=false;CHECK(std::abs(render()-rampDb)<.0002f);
    auto& wet=b.mapMacro(1,a,-1);
    CHECK(wet.at(b.fx[0],50)==50);
    b.macros.dials[1].value=0;
    CHECK(std::abs(render())<.01);
    auto eq=b.fx[2].id;b.fx[2].phase=1;
    auto& tone=b.mapMacro(15,eq,0);tone.low=100;tone.high=10000;
    CHECK(std::abs(tone.at(b.fx[2],50)-1000)<=1);
    tone.curve=-54;CHECK(tone.at(b.fx[2],50)>1000);
    CHECK(!phaseAutomated(b.fx[2],b));
    b.lane(Target::Macro,0,15,true)->set(0,50);
    CHECK(phaseAutomated(b.fx[2],b));
    tone.start=15;tone.end=80;
    CHECK(tone.at(b.fx[2],0)==tone.at(b.fx[2],15)&&tone.at(b.fx[2],80)==tone.at(b.fx[2],100));
    auto pos=tone.position(b.fx[2],tone.at(b.fx[2],40.f));
    CHECK(pos&&std::abs(*pos-40.f)<.1f);
    {
        Bus k;k.fx={Fx::Utility,Fx::Utility};
        k.mapMacro(1,k.fx[0].id,0);
        for(float point:{0.f,20.f,50.f,80.f,100.f}){
            k.macros.dials[1].value=point;
            for(float value:{0.f,100.f}){
                k.macros.mappings.resize(1);k.fx[1].mix=value*.01f;
                auto& map=k.mapMacro(1,k.fx[1].id,-1);
                CHECK(map.at(k.fx[1],point)==value);
                CHECK(std::abs(map.at(k.fx[1],0)-map.at(k.fx[1],100))>=99);
                auto halfway=map.position(k.fx[1],50);
                CHECK(halfway&&std::abs(map.at(k.fx[1],*halfway)-50)<.1f);
            }
        }
    }
    auto dest=temp.dir/"Macro.mlab";
    saveProject(p,dest);
    auto q=loadProject(dest,dirs,{});
    CHECK(q.warnings.empty()&&q.project.master.macros.count(0)==2);
    auto& m=q.project.master.macros;
    CHECK(m.dials[0].name=="Morph"&&m.states[0].name=="A"&&m.states[1].values[0]==100);
    CHECK(m.mappings[3].start==15&&m.mappings[3].end==80);
    CHECK(m.mappings[3].curve==-54&&m.mappings[1].low==6&&m.mappings[1].high==-6&&!m.mappings[1].on);
    CHECK(q.project.master.lane(Target::Macro,0,0)->midiCC==22&&q.project.master.macroAt(0,.25)==25.f);
    auto preset=temp.dir/"rack.mlp";
    savePreset(b.fx,preset,bank);Macros recalled;
    auto fx=loadPreset(preset,dirs,{},&recalled);
    CHECK(fx[0].id!=a&&recalled.find(fx[0].id,0)&&recalled.find(fx[2].id,0)&&recalled.states[1].values[0]==100);
    b.fx.erase(b.fx.begin());b.pruneMacros();CHECK(b.macros.count(1)==0&&b.macros.count(0)==1);
    std::cout<<"Macro mapping, ranges, inversion, knob protection, variations, automation priority, project and preset OK\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
