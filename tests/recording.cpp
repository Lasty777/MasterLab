#include "check.hpp"
#include "storage.hpp"
#include <thread>
using namespace ml;
static constexpr int sr=48000;
static void checkFeed(){
    RecordFeed pipe(11);
    std::array<Frame,8> block{};
    for(int i=0;i<8;++i)block[i]={float(i),float(i+1)};
    CHECK(pipe.push(block)==8);
    std::array<Frame,6> out{};
    CHECK(pipe.pop(out)==6&&out[5].l==5);
    CHECK(pipe.push(block)==8);
    CHECK(pipe.pop(out)==6&&out[0].l==6&&out[2].l==0&&out[5].l==3);
    CHECK(pipe.pop(out,true)==4&&out[0].l==10&&pipe.available()==0);
    CHECK(pipe.push(block)==8&&pipe.push(block)==3&&pipe.overflow);
    CHECK(inputStage(block,RecordChannels::Left,.5f)==3.5f&&block[6].r==3);
    block[0]={-.25f,.75f};
    inputStage(block,RecordChannels::Mono,2);
    CHECK(block[0].l==.5f&&block[0].r==.5f);
    RecordFeed concurrent(4099);
    std::thread producer([&]{
        std::array<Frame,123> a{};
        for(int i=0;i<3000;++i){
            for(int j=0;j<123;++j)a[j].r=float(i*123+j);
            for(size_t n=0;n<123;)n+=concurrent.push({a.data()+n,123-n});
        }
    });
    int total=0,bad=0;
    while(total<123*3000){
        auto n=concurrent.pop(block);
        for(size_t i=0;i<n;++i)if(block[i].r!=total++)++bad;
    }
    producer.join();
    CHECK(!bad&&total==123*3000);
}
static void checkTakes(Paths& paths){
    Project p;p.bpm=120;p.rate=sr;
    auto& t=p.addTrack("Takes");
    auto file=paths.data/"raw.wav";
    vector<Frame> buf(sr*4);
    for(int i=0;i<int(buf.size());++i)buf[i]={float(i)/buf.size(),0};
    Writer wr(file,{Format::Float32,sr,false});
    wr.write(buf);wr.finish();
    auto src=Source::read(file,paths.cache);
    auto dry=Clip::audio(src,1.);dry.duration=2.375;
    auto older=Clip::audio(src,0.);
    t.clips.push_back(older);
    t.lanes.push_back({});t.lanes.front().set(1.3,-4);
    auto added=placeRecording(t,dry,{1.,2.,.5,0,t.id,true},120,sr,true);
    CHECK(added.passes==3&&added.selected&&!added.truncated);
    CHECK(t.takes.size()==4&&t.clips.size()==3&&t.takes[3].start==1.);
    CHECK(t.takes[2].duration==.375&&t.find(added.selected)->offset==1.);
    CHECK(t.lanes.front().points.size()==1);
    auto promoted=promoteTake(t,t.takes.front(),1.1,1.45,120,.01);
    auto* c=t.find(promoted);
    CHECK(c&&t.clips.size()==5&&std::abs(c->start-1.09)<.00001);
    CHECK(std::abs(c->offset-.09)<.00001&&std::abs(c->end()-1.46)<.00001);
    CHECK(std::abs(c->fadeIn-.01f)<1e-5&&std::abs(c->fadeOut-.01f)<1e-5);
    CHECK(t.takes[0].offset==0&&t.lanes[0].points[0].value==-4);
    auto& midi=p.addTrack("Midi");
    auto notes=Clip::pattern(3,6,120);
    notes.notes={{0,3.8,60,101},{4.25,.25,60,54}};
    setController(notes.controllers,pitchBend,1.5,8000);
    auto written=placeRecording(midi,notes,{3,4,0,0,midi.id,true},120,sr,true);
    CHECK(written.passes==3&&midi.takes.size()==3&&midi.takes[1].notes.front().beat==0);
    CHECK(midi.takes[1].controllers[pitchBend][0].value==8000);
    Preferences prefs;
    prefs.record={RecordSource::Audio,RecordChannels::Right,RecordSpan::Loop,2,-3,true,true};
    prefs.save(paths);Preferences settings;settings.read(paths);
    CHECK(settings.record.source==RecordSource::Audio&&settings.record.bars==2&&settings.record.replace&&!settings.record.monitor);
    CHECK(settings.record.range==RecordSpan::Loop&&settings.record.gain==-3&&settings.record.channels==RecordChannels::Right);
    collectProject(p,paths.data/"Project"/"takes.mlab");
    auto again=loadProject(paths.data/"Project"/"takes.mlab",paths,prefs);
    CHECK(again.warnings.empty()&&again.project.tracks[0].takes.size()==4&&again.project.tracks[1].takes.size()==3);
    CHECK(again.project.tracks[0].takes[1].src&&again.project.tracks[0].takes[1].offset==1.);
    CHECK(again.project.tracks[1].takes.back().notes.front().velocity==54);
    CHECK(again.project.tracks[0].find(promoted)->src==again.project.tracks[0].takes[0].src);
    std::cout<<"Audio and MIDI comp, two 10 ms fades, partial take, lane preservation and collected project OK\n";
}
static void checkMonitor(){
    Project p;p.master.fx.clear();p.rate=sr;
    auto& t=p.addTrack("input");t.volume=-6;
    Monitor m;m.gainDb=0;m.recording.inputTrack=t.id;m.recording.feed=make_shared<RecordFeed>();
    vector<Frame> in(512,Frame{.1f,.2f});
    AudioBlock block;
    m.recording.feed->push(in);
    MixGraph offline(p,m,true);
    offline.render(0,512,block);
    CHECK(block.levels.input==0&&m.recording.feed->available()==512);
    MixGraph live(p,m,false);
    live.render(0,512,block);
    CHECK(m.recording.feed->available()==0&&std::abs(block.master[500].r-.2f*toGain(-6))<1e-5);
    m.recording={};m.recording.lead=2;
    MixGraph count(p,m,false);
    count.render(-2*sr,512,block);
    float peak=0;for(int j=0;j<512;++j){CHECK(block.master[j].peak()==0);peak=std::max(peak,block.listen[j].peak());}
    CHECK(peak>.1);
    count.render(0,512,block);
    for(int j=0;j<512;++j)CHECK(block.listen[j].peak()==0);
}
static void checkPrint(Paths& paths,bool cycle){
    Project p;p.rate=sr;p.master.fx={Fx::Limiter};p.master.volume=-3.f;
    auto& t=p.addTrack("print");
    vector<Frame> buf(sr*2);
    for(int i=0;i<int(buf.size());++i)buf[i]={float(i%997)*.0001f,-.21f};
    auto src=Source::fromPCM(std::move(buf),sr);
    t.clips.push_back(Clip::audio(src,0));
    Transport tr;Recorder rec;
    Monitor m;m.mute=true;m.metronome=true;m.mode=Monitor::Mode::Diff;
    m.recording={.015,.145,.05,0,0,cycle,true,make_shared<RecordFeed>()};
    auto& run=m.recording;
    auto file=paths.data/(cycle?"cycle.wav":"punch.wav");
    rec.start(file,sr,{}, {},run);tr.configure({});tr.publish(p,m);
    CHECK(tr.latency()>0);
    tr.play(run.start-run.lead,true);
    double limit=now()+4;
    while(now()<limit&&tr.playing()&&tr.timeline()<(cycle?.47:.19))SDL_Delay(1);
    CHECK(tr.playing()&&tr.timeline()>(cycle?.45:.17));
    if(cycle)CHECK(tr.position()>=run.start&&tr.position()<run.end);
    tr.stop();CHECK(rec.finish()==file);
    auto print=Source::read(file,paths.cache);
    CHECK(print->count>0);
    auto n=run.length(sr);
    CHECK(cycle?print->count>=3*n:print->count==n);
    float diff=0;
    for(int j=0;j<print->count;++j){
        auto expected=(*src)[frames(run.start,sr)+j%n]*toGain(-3);
        diff=std::max(diff,((*print)[j]-expected).peak());
    }
    std::cout<<(cycle?"Loop":"Punch")<<" master "<<print->count<<" frames, max difference "<<diff<<" at "<<tr.latency()<<" samples of PDC\n";
    CHECK(diff<.00001f);
}
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    checkFeed();checkTakes(dirs);checkMonitor();
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER,"dummy");
    CHECK(SDL_Init(SDL_INIT_AUDIO));
    checkPrint(dirs,false);checkPrint(dirs,true);
    SDL_Quit();return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
