#include "check.hpp"
#include "storage.hpp"
#include "control/session.hpp"
#include "audio/rider.hpp"

using namespace ml;
using namespace ml::ctl;
template<class Fn> bool rejected(Fn&& f){
    try{f();}catch(const std::exception&){return true;}return false;
}
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    for(int sr:{32000,44100,48000,88200,96000}){
        Project p;p.rate=sr;p.master.fx.clear();
        vector<Frame> audio(sr*6),guide(sr*6),flat(sr*6);
        for(int i=0;i<sr*6;++i){
            double t=double(i)/sr;
            float x=float(std::sin(2*pi*913*t));
            float level=t<1.6?.031f:t<2.5?.24f:t<3.6?.0001f:t<4.8?.058f:.16f;
            audio[i]=Frame{x,x}*level;
            guide[i]=Frame{x,x}*(t>1&&t<2?.13f:t>3&&t<5?.047f:0.f);
            flat[i]=Frame{x,x}*.085f;
        }
        auto file=temp.dir/"Probe.wav";
        Writer w(file,{Format::Float32,sr,false});w.write(audio);w.finish();
        auto g=p.addGroup("Bus").id;
        auto& fx=p.group(g)->fx.emplace_back(Fx::Limiter);fx.p[3]=3;
        Id id=p.addTrack("Detect").id;
        auto* t=p.track(id);t->clips.push_back(Clip::audio(Source::read(file,dirs.cache)));t->output=g;
        t->volume=-2;
        auto* volume=t->lane(Target::Volume,0,0,true);volume->set(0,-2);volume->set(3,-2);volume->set(6,-2);
        volume->midiCC=22;
        auto scan=ride::analyze(p,id,0,0,0,dirs);
        CHECK(scan.bins.size()==300&&scan.length==6);
        ride::Options settings;
        settings.preset(1);settings.automatic=false;settings.target=-23;
        auto result=ride::design(scan,settings);
        CHECK(result.ready()&&result.correction.points.size()>=8);
        CHECK(result.spreadOut<result.spreadIn*.43f);
        CHECK(result.cut>=-settings.down&&result.boost<=settings.up);
        auto& trim=result.correction;
        CHECK(trim.at(.6,0)>5&&trim.at(2,0)<-4);
        CHECK(std::abs(trim.at(3.2,0))<.5f&&result.activeSeconds<5.2);
        CHECK(result.correction.points.size()<scan.bins.size()/2);
        std::cout<<sr<<" Hz P90-P10 "<<result.spreadIn<<" -> "<<result.spreadOut<<" dB, "<<result.correction.points.size()<<" points\n";
        auto& tr=*p.track(id);
        ride::apply(tr,scan,result);
        CHECK(tr.volume==-2&&tr.lane(Target::Volume)->midiCC==22&&tr.lane(Target::Volume)->points.size()==3);
        auto verify=[&](Project& m){
            MixGraph graph(m,{},true);
            AudioBlock block;
            for(int i=0;i<sr*6+graph.latency();i+=457){
                graph.render(i,457,block);
                for(int j=0;j<457;++j){
                    int f=i+j-graph.latency();
                    if(f<0||f>=sr*6)continue;
                    float gain=toGain(-2)*toGain(trim.at(double(f)/sr,0));
                    CHECK((block.master[j]-audio[f]*gain).peak()<.000008f);
                }
            }
        };
        verify(p);
        auto repeat=ride::analyze(p,id,0,0,6,dirs);
        for(size_t i=0;i<repeat.bins.size();++i)CHECK(std::abs(scan.bins[i].power-repeat.bins[i].power)<1.e-6f);
        auto project=temp.dir/"rider.mlab";
        saveProject(p,project);
        auto reopened=loadProject(project,dirs,{}).project;
        CHECK(reopened.tracks[0].lane(Target::Trim)->points.size()==trim.points.size());verify(reopened);
        auto prev=*tr.lane(Target::Trim);
        auto sub=ride::analyze(p,id,0,1.25,4.1,dirs);
        auto model=ride::design(sub,{});
        ride::apply(tr,sub,model);
        for(double at=0;at<6;at+=.001)if(at<1.25||at>=4.1)
            CHECK(std::abs(tr.lane(Target::Trim)->at(at,0)-prev.at(at,0))<.00005f);
        if(sr!=48000)continue;
        auto key=p.addTrack("guide").id;
        p.track(key)->clips.push_back(Clip::audio(Source::fromPCM(std::move(guide),sr)));
        auto target=p.addTrack("level").id;
        p.track(target)->clips.push_back(Clip::audio(Source::fromPCM(std::move(flat),sr)));
        auto& d=p.track(key)->fx.emplace_back(Fx::Limiter);d.p[3]=6;
        CHECK(rejected([&]{ride::analyze(p,id,id,0,0,dirs);}));
        CHECK(rejected([&]{ride::analyze(p,id,g,0,0,dirs);}));
        auto withGuide=ride::analyze(p,target,key,0,0,dirs);
        ride::Options opts;opts.preset(5);
        auto duck=ride::design(withGuide,opts);
        CHECK(duck.ready()&&duck.correction.at(1.43,0)<-8);
        CHECK(std::abs(duck.correction.at(.3,0))<.05f);
        CHECK(duck.correction.at(2.15,0)<-7&&duck.correction.at(2.92,0)>-1);
        CHECK(duck.correction.at(4,0)<-8);
        opts.preset(4);
        auto follow=ride::design(withGuide,opts);
        CHECK(follow.ready()&&follow.correction.at(1.48,0)>follow.correction.at(4,0)+2.5);
        CHECK(ride::design(scan,opts).noGuide);
        Context env;env.paths=dirs;env.folder=fs::canonical(temp.dir);env.access=Access::Edit;env.version="qa";env.track=id;
        auto apply=parse(R"({"action":"apply","version":"qa","ops":[
          {"op":"gain.ride","bus":"selected_track","speed":290,"amount":90,"target":-21,"protect":20}
        ]})");
        auto written=run(p,env,apply);
        CHECK(written.project&&written.data.at("changes")[0].at("points").get<int>()>6);
        auto test=apply;
        test["ops"][0]["guide"]=uid(key);
        CHECK(rejected([&]{run(p,env,test);}));
        test["ops"][0]["mode"]="duck";test["ops"][0]["bus"]=uid(target);
        auto change=run(p,env,test);
        CHECK(change.project&&change.project->track(target)->lane(Target::Trim)->at(1.62,0)<-6);
        auto silence=ride::analyze(p,key,0,.2,.6,dirs);
        CHECK(ride::design(silence,{}).silent);
        CHECK(rejected([&]{ride::analyze(p,key,0,0,0,dirs,[](float f){if(f>.2f)throw Cancelled{};});}));
        // Sample-peak margin also blocks positive interpolation on either
        // side of a single transient.
        auto safety=scan;
        safety.bins[30].peak=.96f;
        auto safe=ride::design(safety,settings);
        CHECK(safe.correction.at(.6,0)<.1f&&safe.correction.at(.62,0)<.1f);
    }
    std::cout<<"Trim render, repeat pass, boundaries, ducking, follow and scripting OK\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
