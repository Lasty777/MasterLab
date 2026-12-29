#include "check.hpp"
#include "audio/expression.hpp"
#include "audio/editing.hpp"
#include "audio/midi_sender.hpp"
#include "storage.hpp"
using namespace ml;
using namespace ml::mpe;
namespace {
constexpr int rate=48000;
void near(double a,double b,double delta=.000025){
    if(std::abs(a-b)>delta)std::cerr<<"Expected "<<b<<" got "<<a<<std::endl;
    CHECK(std::abs(a-b)<=delta);
}
Gesture contour(){
    Gesture g;
    g.lines[Pitch]={{0,-.52f,.47f},{.4,1.66f,-.34f},{1,-.38f}};
    g.lines[Slide]={{.1,4,.78f},{.84,97,-.8f},{1,15}};
    g.lines[Pressure]={{0,12},{.21,96,-.3f},{.7,30}};
    return g;
}
Project fixture(){
    Project p;p.master.fx.clear();p.rate=rate;p.bpm=120;
    auto& t=p.addTrack("MPE");t.instrument=Instrument::Sine;
    t.midiOut={0,0,0,false,true};t.mpeMode=true;
    auto& c=t.clips.emplace_back(Clip::pattern(0,4,p));
    Note a{0,2,69,67},b{0,2,69,101};
    a.release=49;b.release=72;
    mpe::replace(a,contour());
    Gesture constant;constant.lines[Pitch].push_back({0,12});
    mpe::replace(b,constant);
    c.notes.push_back(a);c.notes.push_back(b);
    return p;
}
void curves(const Paths& dirs){
    CHECK(encode(Pitch,-48)==0&&encode(Pitch,0)==8192&&encode(Pitch,48)==16383);
    for(int k=0;k<16384;++k)CHECK(encode(Pitch,decode(Pitch,k))==k);
    auto p=fixture();
    auto& t=p.tracks[0];auto& c=t.clips[0];auto a=c.notes[0];
    auto original=a.gesture;
    auto crop1=c.section(.16,.904,p);
    CHECK(crop1.notes.size()==2);
    auto crop2=crop1.section(.16,.753,p);
    for(int k=0;k<Count;++k)for(int j=0;j<=1000;++j){
        auto x=j/1000.;
        near(crop2.notes[0].gesture->at(k,x),original->at(k,std::lerp(.16,.753,x)));
    }
    auto copy=p;
    Gesture change=*original;
    change.set(Pitch,{0.,-.25f,.7f});
    mpe::replace(copy.tracks[0].clips[0].notes.edit()[0],change);
    CHECK(original->at(Pitch,0)==-.52f);
    auto path=dirs.data/"Note.mlab";
    saveProject(p,path);auto restored=loadProject(path,dirs,{}).project;
    CHECK(restored.tracks[0].mpeMode&&restored.tracks[0].midiOut.mpe);
    auto& loaded=restored.tracks[0].clips[0];
    CHECK(loaded.notes[0].gesture&&*loaded.notes[0].gesture==*original);
    CHECK(loaded.notes[1].release==72&&loaded.notes[0].release==49);
    std::cout<<"Two cuts preserve all gesture curves; COW, levels and project roundtrip OK"<<std::endl;
    auto mid=dirs.data/"Note.mid";writeMidi(p,mid);
    auto smf=readMidi(mid,0);
    CHECK(smf.tracks.size()==1&&smf.tracks[0].mpeMode);
    auto& phrase=smf.tracks.front().clips.front();
    CHECK(phrase.notes.size()==2&&phrase.controllers.empty());
    CHECK(phrase.notes[0].gesture&&phrase.notes[1].gesture&&phrase.notes[0].release==49&&phrase.notes[1].release==72);
    double maxErr[3]={};
    for(int i=0;i<1000;++i){
        double x=i*.001;
        for(int k=0;k<Count;++k)maxErr[k]=std::max(maxErr[k],double(std::abs(phrase.notes[0].gesture->at(k,x)-original->at(k,x))));
    }
    std::cout<<"SMF same-key polyphony, max deviations (pitch in semitones, slide and pressure) "<<maxErr[0]<<", "<<maxErr[1]<<", "<<maxErr[2]<<std::endl;
    CHECK(maxErr[0]<.03&&maxErr[1]<2.5&&maxErr[2]<2.5);
    near(phrase.notes[1].gesture->at(Pitch,.703),12,.005);
    auto plain=fixture();
    auto& ordinary=plain.tracks[0];ordinary.mpeMode=false;ordinary.midiOut={};
    ordinary.midiChannel=9;auto& line=ordinary.clips[0];line.notes.edit().resize(1);
    line.notes.edit()[0].gesture.reset();setController(line.controllers,74,0,77);
    writeMidi(plain,mid);smf=readMidi(mid,0);
    CHECK(smf.tracks.size()==1&&!smf.tracks.front().mpeMode);
    CHECK(smf.tracks.front().instrument==Instrument::Drums&&smf.tracks.front().clips[0].controllers.count(74));
}
void planTest(){
    auto p=fixture();auto& t=p.tracks[0];auto& c=t.clips[0];
    for(int i=2;i<16;++i)c.notes.push_back({0,2,69,99});
    c.notes.push_back({2,1,69,103});
    Plan plan;plan.build(t,p);CHECK(plan.active&&plan.overflow==1);
    std::set<int> used;
    for(int i=0;i<15;++i)CHECK(used.insert(plan.channel(c.notes[i].id)).second);
    CHECK(!used.contains(0)&&plan.channel(c.notes[15].id)==0&&plan.channel(c.notes[16].id)!=0);
    t.clips.push_back(Clip::pattern(0,4,p));
    t.clips.back().sessionOnly=true;
    t.clips.back().notes.push_back({0,1,69,93});
    plan.build(t,p);CHECK(plan.overflow==1&&plan.channel(t.clips.back().notes[0].id)==1);
    std::cout<<"Member channel allocation, session isolation and overflow OK"<<std::endl;
}
vector<Frame> samples(Project& p,int block){
    vector<Frame> out;MixGraph g(p,{},true);AudioBlock b;g.reset();
    for(int at=0;at<rate;at+=block){
        int n=std::min(block,rate-at);g.render(at,n,b);CHECK(b.ok);
        out.insert(out.end(),b.master.begin(),b.master.begin()+n);
    }
    return out;
}
void checkSound(){
    auto p=fixture();
    auto& t=p.tracks[0];auto& notes=t.clips[0].notes;
    notes.edit()[0].gesture.reset();t.attack=.1f;
    auto entire=samples(p,1024),small=samples(p,173);
    Project low=p,high=p;
    low.tracks[0].clips[0].notes.edit()[1].muted=true;
    high.tracks[0].clips[0].notes.edit()[0].muted=true;
    auto base=samples(low,512),bent=samples(high,512);
    auto frequency=[&](auto& src){
        int crossings=0;
        for(int j=2401;j<45601;++j)if(src[j].l>=0&&src[j-1].l<0)++crossings;
        return crossings/.9;
    };
    near(frequency(base),440,1.3);near(frequency(bent),880,1.3);
    double maxErr=0;
    for(int j=0;j<rate;++j){
        CHECK((entire[j]-small[j]).peak()<1.e-6f);
        maxErr=std::max(maxErr,double((entire[j]-(base[j]+bent[j])).peak()));
    }
    CHECK(maxErr<1.e-6);
    std::cout<<"Two voices at 440 Hz / 880 Hz, independently bent unison, residual "<<maxErr<<std::endl;
    mpe::replace(notes.edit()[0],contour());
    entire=samples(p,1024);small=samples(p,109);
    for(int j=0;j<rate;++j)CHECK((entire[j]-small[j]).peak()<1.e-6f);
    vector<Frame> tone(rate);
    for(int i=0;i<rate;++i){auto s=float(.45*std::sin(i*440*2*pi/rate));tone[i]={s,s};}
    auto pcm=Source::fromPCM(std::move(tone),rate);
    high.tracks[0].instrument=Instrument::Sample;high.tracks[0].sampler=pcm;
    high.tracks[0].sample.root=69;high.tracks[0].sample.mode=SampleMode::Loop;
    auto sampled=samples(high,256);
    near(frequency(sampled),880,2.4);
    t.fx.emplace_back(Fx::Poly);auto poly=samples(p,256);
    notes.edit()[0].gesture.reset();notes.edit()[1].gesture.reset();
    auto flat=samples(p,256);
    double diff=0;for(int j=0;j<rate;++j)diff+=(poly[j]-flat[j]).peak();
    CHECK(std::isfinite(diff)&&diff>10);
    std::cout<<"Moving curves are block-independent, sampler frequency "<<frequency(sampled)<<" and Poly difference "<<diff<<std::endl;
}
void output(){
    auto p=fixture();
    auto& t=p.tracks[0];
    Monitor m;m.hardware=true;
    auto test=[&](bool mpeOut){
        t.midiOut.mpe=mpeOut;t.midiOut.channel=mpeOut?0:8;
        MixGraph g(p,m,false);AudioBlock b;g.reset();
        MidiSequencer seq;MidiWires wire;MidiPackets packets;
        auto get=[&](int at){
            g.render(at,512,b);g.routeMidi(wire,at,512);
            seq.process(packets,wire,0,SyncMode::Off);
        };
        get(0);
        int on=0,pressure=0,slide=0,pitch=0;
        for(int i=0;i<packets.count;++i){
            auto e=packets.data[i];int channel=e.status&15,status=e.status&240;
            CHECK(mpeOut?(channel==1||channel==2):channel==8);
            on+=status==144;pitch+=status==224;pressure+=status==208;slide+=status==176&&e.key==74;
            if(mpeOut&&status==144)CHECK(pitch==2&&pressure==2&&slide==2);
        }
        CHECK(on==2&&(mpeOut||packets.count==2));
        if(!mpeOut)return;
        g.reset();get(rate/2);
        int releaseCount=0;bool chased=false;
        for(int i=0;i<packets.count;++i){
            auto e=packets.data[i];if(!e.status)++releaseCount;
            if(e.status==225&&e.sample==0){
                near(decode(Pitch,(e.value<<7)|e.key),t.clips[0].notes[0].gesture->at(Pitch,.5),.004);chased=true;
            }
        }
        CHECK(chased&&releaseCount==16);
    };
    test(true);test(false);
    std::cout<<"Expression on separate channels, chase at seek, release per channel and plain MIDI mode OK"<<std::endl;
}
}
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    curves(dirs);planTest();checkSound();output();return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
