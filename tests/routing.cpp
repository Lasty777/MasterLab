#include "check.hpp"
#include "storage.hpp"

using namespace ml;
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    vector<Frame> tone(4800);
    for(int k:{0,51,127,721,2031,3552,4798})tone[k]={.021f,-.013f};
    const auto file=temp.dir/path("Проверка.wav");
    Writer w(file,{Format::Float32,48000,false});w.write(tone);w.finish();
    auto src=Source::read(file,dirs.cache);
    Project p;
    auto masterGroup=p.addGroup("Bus").id;
    auto child=p.addGroup("Sub",masterGroup).id;
    auto delayed=[](float ms){
        Slot a(Fx::Limiter);a.p[3]=ms;return a;
    };
    p.master.fx={delayed(2)};
    p.returns[0].fx={delayed(6)};
    p.returns[1].fx={delayed(1)};
    p.group(masterGroup)->fx={delayed(5)};
    p.group(child)->fx={delayed(3)};
    p.group(child)->sends[1].amount=.1f;
    p.group(masterGroup)->sends[0].amount=.4f;
    for(int i=0;i<3;++i){
        auto& t=p.addTrack(fmt("Input %d",i));
        t.output=i==0?child:i==1?masterGroup:0;
        t.clips.push_back(Clip::audio(src));
        if(i==0){t.sends[0].amount=.5f;t.fx={delayed(4)};}
        if(i==2)t.fx={delayed(10)};
    }
    CHECK(!p.canRoute(masterGroup,child));
    CHECK(!p.canRoute(child,child));
    CHECK(p.canRoute(p.tracks.back().id,child));
    CHECK(p.groupDepth(child)==2);
    CHECK(p.memberOf(p.tracks[0].id,masterGroup));
    auto verify=[&](float gain){
        MixGraph g(p,{},true);
        CHECK(g.latency()==(4+3+5+6+2)*48);
        AudioBlock out;
        for(int i=0;i<int(tone.size())+g.latency();i+=137){
            g.render(i,137,out);
            CHECK(out.ok&&out.levels.count==7);
            for(int j=0;j<137;++j){
                int f=i+j-g.latency();
                const auto expected=(f>=0&&f<int(tone.size()))?tone[f]*gain:Frame{};
                CHECK((out.master[j]-expected).peak()<.000003f);
            }
        }
    };
    verify(4.4f);
    p.group(child)->solo=true;verify(2.f);
    // Fader law and idle centre are independent of bus order.
    for(int law=0;law<int(CrossLaw::Count);++law)for(int j=0;j<=100;++j){
        float x=j*.02f-1;
        CHECK(crossGain(-1,x,CrossLaw(law))==crossGain(1,-x,CrossLaw(law)));
        CHECK(crossGain(0,x,CrossLaw(law))==1);
        auto a=crossGain(-1,x,CrossLaw::Power),b=crossGain(1,x,CrossLaw::Power);
        CHECK(std::abs(a*a+b*b-1)<.000001f);
    }
    p.master.crossfade=1;p.tracks[0].crossGroup=-1;
    verify(0);
    p.tracks[0].sends[0].pre=true;verify(.5f);
    p.tracks[0].sends[0].pre=false;p.tracks[0].crossGroup=0;p.group(child)->crossGroup=1;
    p.master.crossfade=-1;verify(.5f);
    p.group(child)->sends[1].pre=true;verify(.6f);
    p.group(child)->sends[1].pre=false;p.group(child)->crossGroup=0;
    p.returns[0].crossGroup=1;verify(1.1f);
    p.returns[0].crossGroup=0;
    p.tracks[0].crossGroup=-1;p.tracks[1].crossGroup=1;
    p.master.crossfade=0;p.master.crossLaw=CrossLaw::Linear;verify(1.f);
    auto* fader=p.master.lane(Target::Crossfade,0,0,true);
    fader->midiCC=34;
    fader->set(0,-1);fader->set(.053,1);
    auto checkCurve=[&]{
        const auto* l=p.master.lane(Target::Crossfade);
        CHECK(l&&l->points.size()==2&&l->midiCC==34);
        MixGraph g(p,{},true);
        AudioBlock out;
        for(int i=0;i<int(tone.size())+g.latency();i+=93){
            g.render(i,93,out);
            for(int j=0;j<93;++j){
                int f=i+j-g.latency();if(f<0||f>=int(tone.size()))continue;
                auto gain=1.f-l->at(double(f)/p.rate,0);
                CHECK((out.master[j]-tone[f]*gain).peak()<3.e-6f);
            }
        }
    };
    checkCurve();
    p.tracks[2].sends[0].pre=p.tracks[2].sends[1].pre=true;
    auto crossFile=temp.dir/"fader.mlab";saveProject(p,crossFile);
    p=loadProject(crossFile,dirs,Preferences{}).project;
    CHECK(p.tracks[2].sends[0].pre&&p.tracks[2].sends[1].pre&&p.master.crossLaw==CrossLaw::Linear);
    checkCurve();
    auto fadeVersion=p.captureMix("Fader");
    p.master.lanes.clear();p.tracks[0].crossGroup=0;
    p.recallMix(*fadeVersion);checkCurve();
    auto pathFrozen=freezeTrack(p,p.tracks[0].id,dirs,temp.dir);
    auto frozen=Source::read(pathFrozen,dirs.cache);
    for(int j=0;j<int(tone.size());++j)CHECK(((*frozen)[j]-tone[j]).peak()<.000003f);
    p.master.lanes.clear();p.tracks[0].crossGroup=p.tracks[1].crossGroup=0;
    p.tracks[2].sends[0].pre=p.tracks[2].sends[1].pre=false;
    verify(2.f);
    std::cout<<"Crossfader, all seven laws, pre/post taps and exact nested timing OK\n";
    p.group(child)->solo=false;p.group(masterGroup)->mute=true;verify(1.f);
    p.group(masterGroup)->mute=false;p.tracks[1].solo=true;verify(1.4f);
    p.tracks[1].solo=false;
    p.versions[0]=p.captureMix("Routes");
    p.tracks[1].output=0;p.group(child)->sends[1].amount=.85f;
    CHECK(p.recallMix(*p.versions[0])==8);verify(4.4f);
    auto dest=temp.dir/"bus.mlab";
    saveProject(p,dest);
    auto reopened=loadProject(dest,dirs,Preferences{});
    CHECK(reopened.warnings.empty()&&reopened.project.groups.size()==2);
    p=std::move(reopened.project);verify(4.4f);
    RenderOptions opts;opts.format=2;opts.verify=false;
    const auto rendered=exportGroups(p,dirs,temp.dir/"Groups",opts);
    CHECK(rendered.count==2&&rendered.errors.empty());
    auto sub=Source::read(temp.dir/"Groups"/"02 Sub.wav",dirs.cache);
    auto main=Source::read(temp.dir/"Groups"/"01 Bus.wav",dirs.cache);
    for(int i=0;i<int(tone.size());++i){
        CHECK(((*sub)[i]-tone[i]).peak()<.000003f);
        CHECK(((*main)[i]-tone[i]*2.f).peak()<.000003f);
    }
    p.group(masterGroup)->output=child;
    bool caught=false;
    try{p.validateRouting();}catch(const Error&){caught=true;}
    CHECK(caught);p.group(masterGroup)->output=0;
    p.ungroup(child);CHECK(p.tracks[0].output==masterGroup);
    p.ungroup(masterGroup);CHECK(p.tracks[0].output==0&&p.groups.empty());
    p.recallMix(*p.versions[0]);CHECK(!p.tracks[0].output);
    std::cout<<"Nested group routing, parallel sends, delay compensation, solo, recovery OK\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
