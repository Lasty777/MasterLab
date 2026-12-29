#include "check.hpp"
#include "storage.hpp"
#include "audio/clip_envelopes.hpp"
#include "audio/graph.hpp"
#include "audio/midi_sender.hpp"
#include "audio/editing.hpp"
using namespace ml;
namespace {
constexpr int sr=48000;
void near(double a,double b,double tol=1e-5){
    if(std::abs(a-b)>tol)throw Error(fmt("%.8g != %.8g",a,b));
}
Frame frame(const Project& p,double at){
    MixGraph graph(p,{},true);AudioBlock block;
    graph.render(frames(at,sr),150,block);
    CHECK(block.ok);return block.master[0];
}
void audio(const Paths& dirs){
    Project p;p.master.fx.clear();p.rate=sr;
    auto& t=p.addTrack("A");
    vector<Frame> buf(2*sr);
    for(int i=0;i<2*sr;++i)buf[i]={float(i)/sr*.25f,.125f};
    auto src=Source::fromPCM(std::move(buf),sr);
    auto& c=t.clips.emplace_back(Clip::audio(src,1.));
    ClipEnvelopes env;
    env.lanes[0].curve.points={{0,-6.0206f},{1,0}};
    env.lanes[1].period=1;
    env.lanes[1].curve.points={{0,-1,0,true},{.5,1,0,true},{1,-1}};
    env.assign(c);
    CHECK(c.envelopes&&c.envelopes->count()==2);
    auto first=frame(p,1.125),second=frame(p,1.375),third=frame(p,1.625);
    near(first.l,.125*.25*toGain(-6.0206f*.9375f));near(first.r,0);
    near(second.l,0);near(second.r,.125*toGain(-6.0206f*.8125f));
    near(third.l,.625*.25*toGain(-6.0206f*.6875f));
    auto original=p;t.split(c.id,1.3,p);
    CHECK(t.clips.size()==2);
    near(frame(p,1.375).r,second.r);
    near(frame(p,1.625).l,third.l);
    CHECK(original.tracks[0].clips[0].envelopes->lanes[0].period==0);
    auto& source=original.tracks[0].clips[0];
    auto printed=printClipEnvelopes(source,original,sr,dirs,dirs.data);
    CHECK(printed.src!=source.src&&!printed.envelopes&&printed.id==source.id);
    near((*printed.src)[sr/8].l,first.l);
    near((*printed.src)[sr*3/8].r,second.r);
    env={};
    env.lanes[2].curve.points={{0,0}};
    env.lanes[3].curve.points={{0,-6.0206f}};
    env.assign(source);
    auto mono=frame(original,2);
    near(mono.l,.09375);near(mono.r,mono.l);
    env.lanes[2].curve.points={{0,1.5f}};
    env.lanes[4].curve.points={{0,-6.0206f}};
    env.assign(source);
    auto wide=frame(original,2);
    near(wide.l,.140625);near(wide.r,.046875);
    env={};env.lanes[5].curve.points={{0,-1}};
    env.assign(source);near(frame(original,1.25).l,.4375);
    source.reverse=true;near(frame(original,1.25).l,.25*.25,1.e-5);
    source.reverse=false;
    static_cast<Timebase&>(original)=Timebase::build({{0,80,{4,4},true},{8,200}});
    env={};env.lanes[0].curve.points={{0,-40,.65f},{1,0}};
    env.assign(source);
    double q=original.spanBeats(1,1),len=original.spanBeats(1,2);
    near(frame(original,2).l,.25f*toGain(env.lanes[0].curve.rawAt(q/len)));
    std::cout<<"Audio gain, pan, M/S, offset, split, reverse, curved tempo and audio print OK\n";
}
void midi(const Paths& dirs){
    Project p;p.master.fx.clear();p.rate=sr;
    auto& t=p.addTrack("Test");t.midiOut={0,0,0,true};
    auto& c=t.clips.emplace_back(Clip::pattern(0,1,p));c.scene=0;
    c.notes.push_back({.25,.25,57,80});
    c.notes.edit()[0].release=39;
    ClipEnvelopes env;
    env.lanes[0].curve.points={{0,50}};
    env.lanes[1].period=2;
    env.lanes[1].curve.points={{0,2,0,true},{.5,-1,0,true}};
    env.lanes[3].curve.points={{0,50}};
    env.lanes[5].curve.points={{0,43}};
    env.assign(c);
    auto n=clipNote(c,c.notes[0],1);
    CHECK(n.key==59&&n.velocity==40&&n.release==43);
    near(n.length,.125);
    CHECK(clipNote(c,c.notes[0],1,1,1).key==56);
    auto printed=printClipEnvelopes(c,p,sr,dirs,{});
    CHECK(!printed.envelopes&&printed.notes[0]==n&&c.notes[0].key==57);
    auto file=dirs.data/"notes.mid";
    writeMidi(p,file);auto mid=readMidi(file,0);
    auto& read=mid.tracks[0].clips[0].notes[0];
    CHECK(read.release==43&&read.velocity==40&&read.key==59);near(read.length,.125);
    c.notes.edit()[0].deviation=-30;
    auto project=dirs.data/"clip.mlab";saveProject(p,project);
    auto restored=loadProject(project,dirs,{});
    auto& after=restored.project.tracks[0].clips[0];
    CHECK(after.envelopes&&after.envelopes->count(true)==4);
    CHECK(after.notes[0].release==39&&after.notes[0].deviation==-30);
    int varied=0;
    for(int i=0;i<128;++i){
        auto a=clipNote(c,c.notes[0],1,i,i),b=clipNote(after,after.notes[0],1,i,i);
        CHECK(a==b&&a.velocity>=25&&a.velocity<=40);
        varied+=a.velocity!=40;
    }
    CHECK(varied>75);
    Monitor monitor;monitor.hardware=true;monitor.session.push_back({t.id,c.id,0});
    MixGraph graph(p,monitor,false);AudioBlock block;MidiWires out;
    int on=0,off=0;
    for(int at=0;at<2*sr;at+=377){
        graph.render(at,377,block);
        graph.routeMidi(out,at,377);
        auto* wire=out.outputs[0][0].events;
        if(!wire)continue;
        for(int i=0;i<wire->count;++i){
            auto& e=wire->events[i];
            if(e.status==144){
                CHECK(e.key==(on%2?56:59)&&e.value==clipNote(c,c.notes[0],1,on,on).velocity);
                CHECK(at+e.sample==24000*on+6000);++on;
            }
            if(e.status==128){
                CHECK(e.key==(off%2?56:59)&&e.value==43);
                CHECK(at+e.sample==24000*off+9000);++off;
            }
        }
    }
    CHECK(on==4&&off==on);
    env.lanes[1].restart=true;
    env.lanes[2].curve.points={{0,0}};env.assign(c);
    auto skip=clipNote(c,c.notes[0],1,1,1);
    CHECK(skip.key==59&&!noteTriggered(skip,1));
    std::cout<<"Unlinked loops, MIDI note length, key, probability, velocity, random spread and note off OK\n";
}
}
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    audio(dirs);midi(dirs);
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
