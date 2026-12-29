#include "check.hpp"
#include "storage.hpp"
#include "audio/editing.hpp"
#include "audio/arrangement.hpp"
#include "audio/midi_sender.hpp"
#include "audio/session.hpp"
using namespace ml;
namespace {
void near(double a,double b,double tol=1e-8){
    if(std::abs(a-b)>tol||!std::isfinite(a-b))throw Error(fmt("%.12g differs from %.12g by more than %.6g",a,b,tol));
}
Timebase example(){
    return Timebase::build({{0,120,{4,4},true},{8,180,{7,8}},{12,90,{0,0},true},
                            {15,60,{3,4}},{16,120},{19,132,{6,8},true},{29,90}});
}
void geometry(){
    auto t=example();
    near(t.seconds(8),3.2);near(t.tempoAt(1.6),150);
    near(t.tempoAt(t.seconds(8)),180);near(t.tempoAt(t.seconds(12)),90);
    CHECK(t.location(0)=="1.1"&&t.location(3.2)=="3.1");
    CHECK(t.location(t.seconds(11))=="3.7"&&t.location(t.seconds(11.5))=="4.1");
    CHECK(t.location(t.seconds(15))=="5.1"&&t.location(t.seconds(19))=="7.1");
    near(t.atBar(2),3.2);near(t.atBar(5),t.seconds(18));near(t.atBar(8),t.seconds(25));
    near(t.nextBar(t.seconds(12)),t.seconds(15));
    near(t.nextBar(t.seconds(18.5)),t.seconds(19));
    near(t.snapTime(t.seconds(12.37),4),t.seconds(12.25));
    near(t.snapTime(t.seconds(12.37),4,true),t.seconds(12.5));
    auto segment=t.window(1.25,15.2);
    for(double q=0;q<15.2;q+=.005)near(segment.seconds(q),t.spanTime(1.25,q));
    for(auto time:{t,Timebase::build({{0,30,{3,16},true},{5000,320,{0,0},true},{10000,30}})}){
        for(int i=-100;i<=110000;++i){
            double q=i*.1;
            near(time.quarter(time.seconds(q)),q);
            near(time.seconds(time.quarter(q)),q);
        }
    }
    for(vector<TempoPoint> bad:vector<vector<TempoPoint>>{{},{{1,120}},{{0,120},{0,130}},{{0,120},{1,12}},{{0,120,{1,3}}},{{0,120},{2,90},{1,95}}}){
        bool failed=false;try{Timebase::build(bad);}catch(const Error&){failed=true;}CHECK(failed);
    }
}
void musical(const Paths& dirs){
    auto timing=example();
    Project p;p.master.fx.clear();p.rate=48000;
    auto& track=p.addTrack("Control");track.midiOut={2,0,0,true};
    auto c=Clip::pattern(.5,32,p);c.scene=0;
    for(double q:{0.,1.5,6.875,7.,8.,11.,13.75,18.,20.,23.5,29.})
        c.notes.push_back({q,.125,57,90});
    setController(c.controllers,1,7.625,77);track.clips.push_back(c);
    p.loopStart=2;p.loopEnd=10;p.markers.push_back({5,"Marker"});
    p.master.lanes.emplace_back().points.push_back({7.5,-3});
    conformTempo(p,timing,{true,true,true,true},dirs,{});
    auto& moved=p.tracks[0].clips[0];
    near(p.quarter(moved.start),1);near(p.quarter(moved.end()),33);
    near(p.quarter(p.markers.front().time),10);near(p.quarter(p.master.lanes[0].points[0].t),15);
    near(p.quarter(p.loopStart),4);near(p.quarter(p.loopEnd),20);
    auto mid=dirs.data/"clock.mid";writeMidi(p,mid);
    auto imported=readMidi(mid,0);
    CHECK(imported.tempoMap&&imported.explicitTempo&&imported.tracks.size()==1);
    auto& read=imported.tracks[0].clips[0];CHECK(read.notes.size()==c.notes.size());
    for(size_t i=0;i<read.notes.size();++i)near(read.notes[i].beat,c.notes[i].beat+1);
    double error=0;
    for(double q=0;q<40;q+=.01){
        error=std::max(error,std::abs(timing.seconds(q)-imported.seconds(q)));
        CHECK(timing.barAt(q).meter==imported.barAt(q).meter);
    }
    CHECK(error<.000115);
    std::cout<<"MIDI tempo export max deviation "<<error*1000<<" ms ("<<imported.tempoPoints().size()<<" markers)\n";
    Monitor m;m.hardware=true;
    MixGraph graph(p,m,false);
    MidiSequencer seq;MidiPackets packet;MidiWires block;AudioBlock buffer;
    int64_t last=frames(p.seconds(32),p.rate);
    int on=0,off=0,tick=0,control=0;
    for(int64_t at=0;at<last;){
        int n=int(std::min<int64_t>(1+(at*57+39)%512,last-at));
        graph.render(at,n,buffer);graph.routeMidi(block,at,n);
        seq.process(packet,block,2,SyncMode::Position);
        for(int i=0;i<packet.count;++i){
            auto& e=packet.data[i];int64_t sample=at+e.sample;
            if(e.status==0xf8){
                CHECK(sample==frames(timing.seconds(tick/24.),p.rate));++tick;
            }else if(e.status==144){
                CHECK(on<int(c.notes.size()));
                near(double(sample),double(frames(timing.seconds(1+c.notes[on++].beat),p.rate)),1);
            }else if(e.status==128){
                CHECK(off<int(c.notes.size()));
                near(double(sample),double(frames(timing.seconds(1+c.notes[off++].beat+.125),p.rate)),1);
            }else if(e.status==176&&e.key==1){
                near(double(sample),double(frames(timing.seconds(8.625),p.rate)),1);++control;
            }
        }
        at+=n;
    }
    CHECK(tick==32*24&&on==int(c.notes.size())&&off==on&&control==1);
    std::cout<<tick<<" MIDI clocks locked to the sample, notes and CC OK\n";
    auto cut=moved.section(p.seconds(8),p.seconds(12),p);
    near(cut.notes[0].beat,0);near(cut.controllers.at(1)[0].beat,.625);
    cut.moveTo(p.seconds(17),p);near(p.quarter(cut.end()),21);
    Edit edit;edit.track=p.tracks.front().id;edit.clip=moved.id;
    auto copy=selectedMaterial(p,edit);pasteMaterial(p,edit,copy,p.seconds(35),0);
    near(p.quarter(p.tracks.front().clips.back().end()),67);
    conformTempo(p,Timebase(120),{true,true,true,true},dirs,{});
    near(p.tracks[0].clips.front().start,.5);near(p.markers.front().time,5);
    near(p.master.lanes[0].points[0].t,7.5);near(p.loopEnd,10);
}
void loops(){
    auto t=example();
    RecordRun run;run.start=.5;run.end=2.5;run.loop=true;
    auto c=Clip::pattern(run.start,t.spanBeats(run.start,6),t);
    for(double dt:{.25,2.25,4.25}){
        c.notes.push_back({t.spanBeats(run.start,dt),t.spanBeats(run.start+dt,.22),58,93});
        setController(c.controllers,2,t.spanBeats(run.start,dt+.08),32);
    }
    Track tr;
    auto done=placeRecording(tr,c,run,t,48000,true);
    CHECK(done.passes==3);
    for(auto& take:tr.takes){
        CHECK(take.notes.size()==1);
        near(t.advance(take.start,take.notes[0].beat),.75);
        near(t.advance(take.start,take.notes[0].beat+take.notes[0].length),.97);
        near(t.advance(take.start,take.controllers.at(2).back().beat),.83);
    }
    Project p;static_cast<Timebase&>(p)=t;
    auto& track=p.addTrack("Follow");
    auto step=Clip::pattern(0,4,t);step.scene=0;step.follow={FollowKind::Stop,3};
    track.clips.push_back(step);
    SessionPlan plan;vector<Launch> live;
    CHECK(plan.start(p,0,track.id,false,t.seconds(3),0,live)==1);
    CHECK(!plan.advance(p,0,t.seconds(15)-1.e-5,live));
    CHECK(plan.advance(p,0,t.seconds(15)+1.e-5,live));near(live.back().start,t.seconds(15));
}
void audio(const Paths& dirs){
    constexpr int sr=48000;
    vector<Frame> tone(sr*3);
    for(int i=0;i<int(tone.size());++i){
        double t=double(i)/sr;
        float x=float(std::sin(t*430*2*pi)*(.06+.55*std::exp(-std::pow((t-1)*32,2))));
        tone[i]={x,x*.7f};
    }
    auto file=dirs.data/path("Импульс.wav");
    Writer w(file,{Format::Float32,sr,false});w.write(tone);w.finish();
    auto source=Source::read(file,dirs.cache);
    auto c=Clip::audio(source,1.5);
    auto map=makeWarp(c,120);map.insert(1);map.move(0,2.25);
    c=applyWarp(c,map,120,dirs,dirs.data);
    Project p;p.rate=sr;p.addTrack("Audio").clips.push_back(c);
    auto leader=warpLeader(p,c);
    near(leader.spanTime(c.start,2.25),1);near(leader.spanTime(c.start,6),3);
    auto t=example();
    conformTempo(p,t,{},dirs,dirs.data);
    auto& result=p.tracks[0].clips[0];
    near(p.quarter(result.start),3);near(p.quarter(result.end()),9,.0001);
    CHECK(result.warp&&result.warp->rendered);
    double sum=0,weight=0;
    for(int i=0;i<result.src->count;++i){
        double peak=(*result.src)[i].peak();
        double v=std::max(0.,peak-.12);
        sum+=v*i/sr;weight+=v;
    }
    CHECK(weight>.1);near(sum/weight,p.spanTime(result.start,2.25),.04);
    auto trimmed=makeWarp(result.section(t.seconds(5.25),result.end(),t),t);
    near(trimmed.offset,1,.00004);near(trimmed.beats,3.75,.00008);
    auto proj=dirs.data/"clock.mlab";saveProject(p,proj);
    auto restored=loadProject(proj,dirs,{});
    CHECK(restored.warnings.empty()&&restored.project.sameTiming(p));
    auto& media=restored.project.tracks[0].clips[0];
    CHECK(media.warp&&media.warp->rendered&&media.warp->localTime().sameTiming(result.warp->localTime()));
    auto other=t.rebased(156,t.signature);
    bool interrupted=false;try{
        conformTempo(p,other,{},dirs,dirs.data,[](float n){if(n>.1)throw Cancelled();});
    }catch(const Cancelled&){interrupted=true;}
    CHECK(interrupted&&p.sameTiming(t));
    conformTempo(p,Timebase(120),{},dirs,dirs.data);
    near(p.tracks.front().clips.front().duration,3,.00004);
}
}
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    geometry();musical(dirs);loops();audio(dirs);
    std::cout<<"Timebase, ramps, meters, MIDI, scene repeats, loop takes and warped audio OK\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
