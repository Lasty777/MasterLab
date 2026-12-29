#include "check.hpp"
#include "note_index.hpp"
#include "storage.hpp"
#include "audio/editing.hpp"
using namespace ml;
constexpr int rate=48000;
static double benchmark(int count){
    Project p;p.master.fx.clear();p.rate=rate;p.bpm=120;
    auto& t=p.addTrack("Timing");t.instrument=Instrument::Sine;
    auto c=Clip::pattern(0,count/16.,p.bpm);
    for(int i=0;i<count;++i)c.notes.push_back({i/16.,.03125,69,60});
    t.clips.push_back(std::move(c));
    auto start=now();
    MixGraph graph(p,{},true);AudioBlock data;
    auto init=now()-start;
    start=now();
    double energy=0;
    for(int i=0;i<1000;++i){
        graph.render(i*256,256,data);
        CHECK(data.ok);
        for(int j=0;j<256;++j)energy+=data.master[j].l*data.master[j].l;
    }
    auto elapsed=now()-start;
    std::cout<<count<<" notes, prepare "<<1000*init<<" ms, render "<<1000*elapsed<<" ms, energy "<<energy<<std::endl;
    CHECK(energy>1&&std::isfinite(energy));
    return energy;
}
// Editing a fader in a dense project should not re-sort or copy unchanged
// notes, MIDI controllers or envelopes. Deliberately keep notes out of order.
static void publishBenchmark(){
    Project p;p.master.fx.clear();p.rate=rate;p.bpm=120;
    for(int j=0;j<8;++j){
        auto& t=p.addTrack("Timing");t.instrument=Instrument::Sine;
        auto& c=t.clips.emplace_back(Clip::pattern(0,2000,p.bpm));
        auto& lane=t.lanes.emplace_back();
        for(int i=0;i<25000;++i){
            c.notes.push_back({((i*97)%25000)/16.,.03125,69,60});
            if(i%2==0){
                c.controllers[1].push_back({i/16.,i%128});
                lane.points.push_back({i/32.,float(i%12)-12});
            }
        }
    }
    auto live=make_shared<MixGraph>(p,Monitor{},false);
    AudioBlock data;History history;
    vector<double> timing;
    for(int i=0;i<32;++i){
        auto start=now();
        p.master.volume=-i*.5f;
        live=make_shared<MixGraph>(p,Monitor{},false,live.get());
        timing.push_back((now()-start)*1000);
        live->render(i*256,256,data);
        CHECK(data.ok);
    }
    std::sort(timing.begin(),timing.end());
    auto start=now();
    for(int i=0;i<16;++i){
        history.push(p,{},"fader");
        p.master.volume=-i*.25f;
    }
    std::cout<<"200k notes, 100k controllers and 100k automation points, publish median "
             <<timing[16]<<" ms p95 "<<timing[30]<<" ms, 16 undo points "<<(now()-start)*1000<<" ms"<<std::endl;
}
int main(int argc,char**)try{
    if(argc>1){enableFloatMode();publishBenchmark();return 0;}
    enableFloatMode();
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    {
        Project p;p.master.fx.clear();p.bpm=120;p.rate=rate;
        auto& t=p.addTrack("Управление");t.instrument=Instrument::Sine;t.midiChannel=6;
        auto& c=t.clips.emplace_back(Clip::pattern(0,4,p.bpm));
        c.notes.push_back({0.,3.75,69,101});
        auto& controls=c.controllers;
        setController(controls,10,.5,127);
        setController(controls,10,0,0);
        setController(controls,pitchBend,1.,12203);
        setController(controls,64,1.25,127);
        setController(controls,programChange,0,33);
        setController(controls,channelPressure,1.,36);
        setController(controls,polyPressure+69,1.5,65);
        setController(controls,7,2.,0);
        auto part=c.section(.75,1.25,120);
        CHECK(part.controllers.at(10).front().beat==0&&part.controllers.at(10).front().value==127);
        CHECK(part.controllers.at(7).front().beat==.5);
        p.signature={7,8};
        CHECK(p.signature.valid()&&p.signature.quarters()==3.5&&p.bar()==1.75&&p.signature.position(4)=="2.2");
        auto file=temp.dir/"control.mid";writeMidi(p,file);
        auto mid=readMidi(file,120);CHECK(mid.signature==p.signature);
        CHECK(mid.tracks.size()==1&&mid.tracks[0].midiChannel==6);
        CHECK(mid.tracks.front().name.starts_with(t.name));
        auto check=[&](const Clip& copy){
            CHECK(copy.controllers.size()==controls.size());
            for(auto& [key,pts]:controls){
                auto& q=copy.controllers.at(key);CHECK(q.size()==pts.size());
                for(size_t j=0;j<q.size();++j){
                    CHECK(std::abs(q[j].beat-pts[j].beat)<1e-8);
                    CHECK(q[j].value==pts[j].value);
                }
            }
        };
        check(mid.tracks.front().clips.front());
        file=temp.dir/"control.mlab";saveProject(p,file);
        auto re=loadProject(file,dirs,{});CHECK(re.project.signature==p.signature);
        CHECK(re.warnings.empty()&&re.project.tracks.front().midiChannel==6);
        check(re.project.tracks.front().clips.front());
        MidiBuffer out;
        appendControls(out,controls,0,rate*2,rate/2-83,128,rate,120,false,6);
        CHECK(out.count==2);
        auto event=controllerEvent(pitchBend,12203,83,6);
        int matched=0;
        for(int i=0;i<out.count;++i){
            auto e=out.events[i];
            if(e.status==event.status&&e.value==event.value&&e.key==event.key&&e.sample==83)++matched;
        }
        CHECK(matched==1);
        out.count=0;appendControls(out,controls,0,rate*2,rate-20,256,rate,120,true);
        CHECK(out.count==7);
        out.count=0;appendControls(out,controls,0,rate*2,rate*2-32,256,rate,120,false);
        CHECK(out.count==2);
        for(int i=0;i<out.count;++i)CHECK(out.events[i].sample==31);
        MixGraph graph(p,{},true);AudioBlock block;
        graph.render(0,1024,block);
        CHECK(block.levels.left>.11f&&block.levels.right==0);
        graph.reset();graph.render(rate/3,1024,block);
        CHECK(block.levels.right>.11f&&block.levels.left==0);
        graph.reset();graph.render(rate+1,1024,block);
        CHECK(block.levels.right==0&&block.levels.left==0);
        std::cout<<"MIDI controls, native project and SMF round trip, split, chase and resets OK"<<std::endl;
    }
    {
        Project p;p.master.fx.clear();
        auto& t=p.addTrack("Held note");
        auto c=Clip::pattern(0,48,120);
        for(int i=550;i>=0;--i)c.notes.push_back({i/16.,.005,36,45,1,true});
        c.notes.push_back({0.,40,64,119});
        t.clips.push_back(c);
        MixGraph graph(p,{},true);AudioBlock block;
        graph.render(rate*15,1024,block);
        CHECK(block.levels.left>.08);
        graph.reset();graph.render(rate*21,1024,block);
        CHECK(block.levels.left==0);
    }
    {
        Project p;p.master.fx.clear();
        auto& t=p.addTrack("Shared timelines");
        auto& c=t.clips.emplace_back(Clip::pattern(0,100,120));
        t.instrument=Instrument::Sine;
        for(int i=128;i>=0;--i)c.notes.push_back({i*.25,.2,69,100});
        c.notes.push_back({0.,5.,69,100});
        setController(c.controllers,1,1,88);
        auto& lane=t.lanes.emplace_back();
        lane.set(0,0);lane.set(1,-8);
        Project snap=p;
        auto& previous=snap.tracks[0].clips[0];
        NoteIndex index(c.notes);
        CHECK(previous.notes.shares(c.notes));
        CHECK(previous.controllers[1].shares(c.controllers[1]));
        CHECK(snap.tracks[0].lanes[0].points.shares(lane.points));
        CHECK(index.ordered.front().beat==0&&c.notes.front().beat==32);
        int hits=0;
        index.visit(3.21,3.24,[&](auto& n){CHECK(n.beat==0&&n.length==5);++hits;});
        CHECK(hits==1);
        auto prior=make_shared<MixGraph>(p,Monitor{},false);
        Edit edit;History history;
        history.push(p,edit,"edit");
        c.notes.erase(c.notes.begin()+8);c.notes.edit().front().key=50;
        setController(c.controllers,1,1,32);
        lane.set(0,-12);
        CHECK(c.notes.size()+1==previous.notes.size()&&previous.notes.front().key==69);
        CHECK(previous.controllers[1].front().value==88&&c.controllers[1].front().value==32);
        CHECK(snap.tracks[0].lanes[0].points[0].value==0);
        auto later=make_shared<MixGraph>(p,Monitor{},false,prior.get());
        CHECK(history.undo(p,edit)=="edit");
        CHECK(p.tracks[0].clips[0].notes.shares(previous.notes));
        CHECK(p.tracks[0].clips[0].controllers[1].front().value==88);
        CHECK(history.redo(p,edit)=="edit");
        CHECK(p.tracks[0].clips[0].notes.front().key==50);
        auto offline=make_shared<MixGraph>(snap,Monitor{},true);
        AudioBlock a,b;
        prior->render(0,256,a);offline->render(0,256,b);
        for(int i=0;i<256;++i)CHECK(a.master[i].l==b.master[i].l);
        std::cout<<"Audio, history and controller snapshots stay independent"<<std::endl;
    }
    auto a=benchmark(1000);
    auto b=benchmark(100000);
    CHECK(std::abs(a-b)<.00001);
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
