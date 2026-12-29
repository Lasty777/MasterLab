#include "check.hpp"
#include "storage.hpp"
#include "audio/midi_sender.hpp"
using namespace ml;
namespace {
void grid(){
    int clocks=0;
    for(int sr:{8000,44100,48000,88200,96000,192000})for(double bpm:{30.,99.87,120.,217.6,320.}){
        MidiSequencer seq;MidiPackets packet;
        MidiWires b;b.rate=sr;b.beat=60/bpm;b.sync=true;
        const double step=b.beat*sr/24;
        auto count=std::llround(step*288);
        int tick=0,starts=0;
        for(int64_t at=-731;at<count;){
            b.at=at;b.size=int(std::min<int64_t>(1+std::abs(57*at+231)%1024,count-at));
            seq.process(packet,b,0,SyncMode::Position);
            for(int i=0;i<packet.count;++i){
                auto& e=packet.data[i];
                CHECK(e.sample>=0&&e.sample<b.size);
                if(e.status==0xfa){++starts;CHECK(at+e.sample==0);}
                else{
                    CHECK(e.status==0xf8);
                    CHECK(at+e.sample==std::llround(step*tick));
                    ++tick;
                }
            }
            at+=b.size;
        }
        CHECK(tick==288&&starts==1);clocks+=tick;
        b.at=std::llround(step*300);b.size=1024;
        seq.process(packet,b,0,SyncMode::Position);
        CHECK(packet.count>=4&&packet.data[0].status==0xfc&&packet.data[1].status==0xf2&&packet.data[1].key==50);
        CHECK(packet.data[2].status==0xfb&&packet.data[3].status==0xf8);
        b.sync=false;
        seq.process(packet,b,0,SyncMode::Position);
        CHECK(packet.count==1&&packet.data[0].status==0xfc);
    }
    std::cout<<clocks<<" MIDI clock pulses exactly on the target sample across six rates and five tempos, SPP and loop restart OK"<<std::endl;
}
void packets(){
    MidiBuffer a{},b{};
    a.add(0,0x93,60,67);a.add(37,0x83,60,0);a.add(41,0xa0,58,101);
    a.add(62,0x91,119,76);a.add(78,0xb0,16,56);
    b.add(5,0xd4,75,0);b.add(6,0xc0,64,0);b.add(6,0x9f,62,54);b.add(6,0x8f,62,0);
    MidiWires wires;wires.size=128;wires.rate=48000;wires.beat=.5;
    wires.outputs[1][10]={1,1,&a,12};wires.outputs[1][13]={2,1,&b,-12};
    MidiSequencer seq;MidiPackets packet;
    seq.process(packet,wires,1,SyncMode::Off);
    CHECK(packet.count==8);
    auto* p=packet.data.data();
    CHECK(p[0].status==0x9a&&p[0].key==72);
    CHECK(p[1].status==0xdd&&p[1].key==75);
    CHECK(p[2].status==0xcd&&p[2].key==64);
    CHECK(p[3].status==0x9d&&p[3].key==50);
    CHECK(p[4].status==0x8d&&p[4].key==50);
    CHECK(p[5].sample==37&&p[5].status==0x8a&&p[5].key==72);
    CHECK(p[6].status==0xaa&&p[6].key==70);
    CHECK(p[7].status==0xba&&p[7].key==16);
    wires.at=128;wires.outputs[1][10]={};wires.outputs[1][13].revision=2;
    seq.process(packet,wires,1,SyncMode::Off);
    CHECK(packet.count==6&&!p[0].status&&p[0].key==10&&!p[1].status&&p[1].key==13);
    std::cout<<"Per-port note ordering, transpose, channel, pressure, program, CC and release on edit OK"<<std::endl;
}
Project sample(){
    Project p;p.master.fx.clear();p.rate=48000;p.bpm=120;
    auto& t=p.addTrack("Hardware");t.instrument=Instrument::Sine;
    t.midiOut={2,12,-2,true};
    auto c=Clip::pattern(0,4,p.bpm);c.notes.push_back({0.,1.5,71,101});
    setController(c.controllers,programChange,0,43);
    setController(c.controllers,pitchBend,0,9216);
    setController(c.controllers,64,0,127);
    t.clips.push_back(std::move(c));return p;
}
void graph(const Paths& dirs){
    auto p=sample();auto device=p.tracks[0].midiOut;
    auto file=dirs.data/"device.mlab";saveProject(p,file);
    Preferences prefs;prefs.midiOutputs[2]={"Mock",SyncMode::Clock,-13.5f};
    prefs.save(dirs);
    Preferences settings;settings.read(dirs);CHECK(settings.midiOutputs==prefs.midiOutputs);
    auto restored=loadProject(file,dirs,{});CHECK(restored.project.tracks[0].midiOut==device);
    Monitor m;m.hardware=true;
    AudioBlock buf;MidiWires b;
    MixGraph offline(p,m,true),real(p,m,false);
    for(auto g:{&real,&offline}){
        g->reset();g->render(0,500,buf);g->routeMidi(b,0,500);
        CHECK(b.sync==(g==&real));
        for(auto f:std::span(buf.master.data(),500))CHECK(f.peak()==0.f);
        if(g==&real){
            auto& lane=b.outputs[2][12];
            CHECK(lane.events&&lane.events->count==4);
        }else CHECK(!b.outputs[2][12].track);
    }
    p.tracks[0].midiOut.hardwareOnly=false;
    MixGraph local(p,m,false);
    local.render(0,500,buf);
    float peak=0;for(auto f:std::span(buf.master.data(),500))peak=std::max(peak,f.peak());
    CHECK(peak>.0001f);
    p.tracks[0].mute=true;
    MixGraph muted(p,m,false,&real);muted.render(500,500,buf);muted.routeMidi(b,500,500);
    CHECK(!b.outputs[2][12].track);
    p.tracks[0].mute=false;
    MixGraph back(p,m,false,&muted);back.render(1000,500,buf);back.routeMidi(b,1000,500);
    CHECK(b.outputs[2][12].events&&b.outputs[2][12].events->count==4);
    p.tracks[0].fx.emplace_back(Fx::Arp);
    MixGraph arp(p,m,false);arp.reset();
    int hits=0;
    for(int i=0;i<36000;i+=500){
        arp.render(i,500,buf);arp.routeMidi(b,i,500);
        auto& events=*b.outputs[2][12].events;
        for(int k=0;k<events.count;++k)if((events.events[k].status&240)==144)++hits;
    }
    CHECK(hits>1);
    std::cout<<"Project, routing, external-only, layered playback, mute, re-chase, arp taps and offline exclusion OK"<<std::endl;
}
struct Receiver {
    std::mutex guard;
    vector<MidiEvent> log;
    MidiSendMessage driver(){
        return [this](const MidiEvent& e){
            std::lock_guard lock(guard);log.push_back(e);return true;
        };
    }
    int count(int status,int key=-1,int value=-1){
        std::lock_guard lock(guard);
        return int(std::count_if(log.begin(),log.end(),[&](auto e){
            return e.status==status&&(key<0||e.key==key)&&(value<0||e.value==value);
        }));
    }
    template<class Predicate>void wait(Predicate p){
        double timeout=now()+4;
        while(!p()&&now()<timeout)SDL_Delay(1);
        CHECK(p());
    }
};
void sender(){
    Receiver r;
    MidiOutputs hub;
    MidiDestinations config;config[0]={"Dummy",SyncMode::Start,0};
    hub.configure(config,{true},[&](string_view){return r.driver();});
    MidiWires b;b.beat=.5;b.size=240;b.rate=48000;b.sync=true;
    MidiBuffer a{};a.add(0,0x90,40,85);
    b.outputs[0][7]={1,1,&a,0};
    hub.schedule(b,0);
    SDL_Delay(10);CHECK(!r.count(0x97)); // No transmission before audio start
    hub.anchor(now());r.wait([&]{return r.count(0x97)==1;});
    hub.schedule(b,10);hub.stop();r.wait([&]{return r.count(0x87)==1&&r.count(0xfc)==1;});
    auto bad=config;bad[1]=bad[0];bool refused=false;
    try{hub.configure(bad,{true,true},[&](string_view){return r.driver();});}catch(const Error&){refused=true;}
    CHECK(refused&&hub.status(0).open&&!hub.status(1).open);
    hub.schedule(b,0);hub.anchor(now());r.wait([&]{return r.count(0x97)==2;});
    hub.configure({},{});
    CHECK(r.count(0xfc)==2&&r.count(0x87)==2&&!r.count(0));
    std::cout<<"Preroll, cancelling future packets, endpoint ownership, release and transport stop OK"<<std::endl;
}
void transport(){
    Receiver r;
    Transport player;MidiDestinations config;config[2]={"Dummy",SyncMode::Position,1};
    player.outputs(config,{false,false,true},[&](string_view){return r.driver();});
    auto p=sample();Monitor m;m.hardware=true;
    player.publish(p,m);player.play(0);
    r.wait([&]{return r.count(0xf8)>=6;});
    CHECK(r.count(0xfa)==1&&r.count(0x9c,69,101)==1&&r.count(0xcc,43)==1);
    CHECK(r.count(0xbc,64,127)==1&&r.count(0xec,0,72)==1);
    player.stop();
    r.wait([&]{return r.count(0xfc)==1&&r.count(0xbc,123)==1;});
    CHECK(r.count(0x8c,69)==1&&r.count(0xbc,64,0)==1&&r.count(0xec,0,64)==1);
    player.play(.25);
    r.wait([&]{return r.count(0xfb)&&r.count(0xf2,2)&&r.count(0x9c,69)==2;});
    player.stop();
    r.wait([&]{return r.count(0x8c,69)==2;});
    m.hardware=false;player.publish(p,m);player.play(0);
    SDL_Delay(125);player.stop();
    CHECK(r.count(0x9c)==2&&r.count(0xfa)==1);
    std::cout<<"Full transport through dummy audio and MIDI receiver, Start, SPP, Continue, release, pedal, wheel and silent previews OK"<<std::endl;
}
}
int main()try{
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER,"dummy");
    CHECK(SDL_Init(SDL_INIT_AUDIO));
    CHECK(SDL_GetCurrentAudioDriver()&&string(SDL_GetCurrentAudioDriver())=="dummy");
    TestArea temp;
    grid();packets();graph({path(SDL_GetBasePath()),temp.dir,{},temp.dir});sender();transport();
    SDL_Quit();return 0;
}catch(std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
