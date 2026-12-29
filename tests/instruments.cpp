#include "check.hpp"
#include "audio/instruments.hpp"
#include "storage.hpp"
using namespace ml;
constexpr int rate=48000;
static double power(std::span<const Frame> x){
    double sum=0;
    for(auto y:x){
        CHECK(std::isfinite(y.l)&&std::isfinite(y.r)&&y.peak()<128);
        sum+=y.l*y.l+y.r*y.r;
    }
    return sum;
}
static float frequency(std::span<const Frame> x){
    int first=-1,last=-1,cycles=0;
    for(int i=1;i<int(x.size());++i)if(x[i].l>=0&&x[i-1].l<0){
        if(first<0)first=i;
        else{last=i;++cycles;}
    }
    CHECK(cycles>2);
    return rate*float(cycles)/float(last-first);
}
static vector<Frame> renderSynth(const Slot& m,const MidiBuffer& input,int size,int chunk){
    Synth player(rate);
    vector<Frame> signal(size);
    for(int i=0;i<size;i+=chunk){
        int n=std::min(chunk,size-i);
        MidiBuffer notes;
        for(int j=0;j<input.count;++j){
            auto e=input.events[j];if(e.sample>=i&&e.sample<i+n)notes.add(e.sample-i,e.status,e.key,e.value);
        }
        player.play(m,{signal.data()+i,size_t(n)},notes,0,120);
    }
    return signal;
}
static void oscillators(){
    Slot voice(Fx::Poly);
    CHECK(device(voice.type).args.size()==synth::Count);
    for(int i=0;i<int(synth::patches().size());++i){
        synth::load(voice,i);
        MidiBuffer input;
        input.add(0,144,69,117);input.add(100,176,64,127);
        input.add(8000,128,69,0);input.add(19000,176,64,0);
        Synth player(rate);
        vector<Frame> buf(rate*4);
        player.play(voice,buf,input,0,120);
        CHECK(power(buf)>1.e-6&&player.voices()==0);
        CHECK(power(std::span(buf).last(4096))==0);
        CHECK(power(std::span(buf).subspan(12000,5000))>0);
    }
    for(int j=0;j<7;++j)for(int t=0;t<45;++t){
        float x=t/45.f;
        float expected=std::lerp(synth::wave(j,x),synth::wave(j+1,x),.45f);
        CHECK(std::abs(synth::wave(j+.45f,x)-expected)<1e-5f);
    }
    MidiBuffer notes;notes.add(173,144,69,100);notes.add(rate/2,224,127,127);
    notes.add(rate-80,128,69,0);
    auto signal=renderSynth(voice,notes,rate,128);
    auto base=frequency(std::span(signal).subspan(1024,18000));
    auto bent=frequency(std::span(signal).subspan(25000,18000));
    std::cout<<"A4 "<<base<<" Hz, bend "<<bent<<" Hz"<<std::endl;
    CHECK(std::abs(base-440)<.12&&std::abs(bent-493.883)<.12);
    CHECK(power(std::span(signal).first(173))==0);
    voice.p[synth::Mode]=2;voice.p[synth::Glide]=.1f;
    notes.count=0;notes.add(0,144,69,100);notes.add(12000,144,81,120);notes.add(24000,128,81,0);
    notes.add(38000,176,120,0);
    signal=renderSynth(voice,notes,rate,173);
    CHECK(std::abs(frequency(std::span(signal).subspan(13000,10000))-880)<.25);
    CHECK(std::abs(frequency(std::span(signal).subspan(25000,10000))-440)<.25);
    CHECK(power(std::span(signal).last(10000))==0);
    synth::load(voice,6);voice.p[synth::Lfo]=4;voice.p[synth::Rate]=27.1f;voice.p[synth::Motion]=72;
    notes.count=0;notes.add(17033,144,69,119);notes.add(23031,176,1,99);notes.add(27801,160,69,75);
    notes.add(36318,128,69,0);
    auto a=renderSynth(voice,notes,rate,64),b=renderSynth(voice,notes,rate,913);
    for(size_t i=0;i<a.size();++i)CHECK((a[i]-b[i]).peak()<1e-7f);
    voice.p[synth::Voices]=5;
    Synth player(rate);notes.count=0;
    for(int i=0;i<80;++i)notes.add(110*i,144,24+i,100);
    player.play(voice,signal,notes,0,137);CHECK(player.voices()==5);
    notes.count=0;notes.add(0,176,120,0);
    std::fill(signal.begin(),signal.end(),Frame{});
    player.play(voice,signal,notes,0,137);CHECK(!player.voices()&&power(signal)==0);
}
static void timings(){
    Slot m(Fx::Arp);CHECK(device(m.type).args.size()==arp::Count);
    std::array<int,3> keys={74,62,69};
    CHECK(arpOrder(m,keys,5)==vector<int>({62,69,74,62,69}));
    m.p[arp::Pattern]=2;
    CHECK(arpOrder(m,keys,5)==vector<int>({62,69,74,69,62}));
    m.p[arp::Pattern]=4;
    CHECK(arpOrder(m,keys,5)==vector<int>({74,62,69,74,62}));
    m.p[arp::Pattern]=0;m.p[arp::Swing]=40;m.p[arp::Gate]=50;
    Arpeggiator processor(rate);
    MidiBuffer input;
    input.add(43,147,69,100);input.add(43,147,62,80);
    input.add(18013,131,69,0);input.add(18013,131,62,0);
    processor.play(m,input,0,19000,120);
    CHECK(input.count==6);
    int expected[]={43,3643,7243,9643,12043,15643};
    for(int i=0;i<6;++i){
        auto e=input.events[i];CHECK(e.sample==expected[i]&&e.status==(i%2?131:147));
        CHECK(e.key==((i==2||i==3)?69:62));
    }
    processor.reset();m.reset();m.p[arp::Latch]=1;
    input.count=0;input.add(0,144,62,76);input.add(300,128,62,0);
    processor.play(m,input,0,6100,120);
    CHECK(input.count==3&&input.events[2].sample==6000);
    input.count=0;m.p[arp::Latch]=0;
    processor.play(m,input,6100,7000,120);
    CHECK(input.count==1&&input.events[0].status==128&&input.events[0].sample==0);
    input.count=0;input.add(0,144,62,76);input.add(101,176,64,127);input.add(300,128,62,0);
    input.add(6160,176,64,0);processor.play(m,input,13100,7000,120);
    CHECK(input.count==4&&input.events[3].sample==6160&&input.events[3].status==128);
    m.p[arp::Restart]=1;input.count=0;input.add(45,144,71,100);
    processor.play(m,input,24000,6100,120);
    CHECK(input.count==1&&input.events[0].sample==6000);
    auto c=Clip::pattern(0,4,120);c.notes={{0,4,66,100}};
    m.reset();m.p[arp::Chord]=1;m.p[arp::Gate]=50;
    auto baked=bakeArp(c,m,120);
    CHECK(baked.id==c.id&&baked.notes.size()==16);
    for(int i=0;i<16;++i){
        auto& e=baked.notes[i];CHECK(e.key==66+12*(i%2)&&e.beat==i*.25&&e.length==.125);
    }
    m.p[arp::Pattern]=8;m.p[arp::Octaves]=4;
    baked=bakeArp(c,m,120);
    CHECK(baked.notes.size()==80);
}
static void integration(){
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    Project p;p.master.fx.clear();p.bpm=120;p.rate=rate;
    auto& t=p.addTrack("Poly");t.fx={Fx::Arp,Fx::Poly,Fx::Utility};
    // Test the generator independently of the DC blocker's intentional IIR tail.
    t.fx[2].p[4]=0;
    synth::load(t.fx[1],19);t.activate(Instrument::Poly,t.fx[1].id);
    auto& c=t.clips.emplace_back(Clip::pattern(0,4,p.bpm));c.notes={{0,2,69,100}};
    auto rack=p.captureMix("Poly");
    t.activate(Instrument::Keys);CHECK(!t.fx[1].enabled);
    p.recallMix(*rack);CHECK(t.instrument==Instrument::Poly&&t.fx[1].enabled);
    auto file=temp.dir/"Синтезатор.mlab";saveProject(p,file);
    auto loaded=loadProject(file,dirs,{});
    auto& track=loaded.project.tracks[0];
    CHECK(loaded.warnings.empty()&&track.instrument==Instrument::Poly);
    CHECK(track.fx[1].p==t.fx[1].p&&track.fx[0].type==Fx::Arp);
    CHECK(storedDevice(Fx::Plugin)==24&&loadDevice(24)==Fx::Plugin);
    MixGraph graph(p,{},false);AudioBlock data;
    graph.render(0,512,data);CHECK(data.ok&&power(std::span(data.master).first(512))>.1);
    graph.wrap();
    auto last=data.master;
    graph.render(0,512,data);
    for(int i=0;i<512;++i)if((last[i]-data.master[i]).peak()>=1.e-7){
        std::cerr<<"loop "<<i<<" "<<last[i].l<<" "<<data.master[i].l<<std::endl;
        CHECK(false);
    }
    t.fx[0].enabled=false;
    MixGraph bypass(p,{},false,&graph);
    bypass.render(512,512,data);CHECK(data.ok&&power(std::span(data.master).first(512))>.1);
    c.notes.clear();
    MixGraph removed(p,{},false,&bypass);
    MixGraph skipped(p,{},false,&removed);
    skipped.render(1024,512,data);CHECK(power(std::span(data.master).first(512))==0);
    c.notes.push_back({0.,2.,69,100});
    {
        Monitor m;m.armed=t.id;m.audition=true;
        MidiBuffer keys;keys.add(0,144,74,96);keys.add(0,128,74,0);
        MixGraph audition(p,m,false);
        audition.render(0,512,data,&keys);
        for(int i=1;i<12;++i)audition.render(i*512,512,data);
        CHECK(power(std::span(data.master).first(512))==0);
        keys.count=0;keys.add(121,144,69,101);
        audition.render(6144,512,data,&keys);
        CHECK(power(std::span(data.master).first(121))==0&&power(std::span(data.master).first(512))>0);
    }
    t.mapMacro(0,t.fx[1].id,synth::Level);
    t.macros.dials[0].value=0;
    MixGraph quiet(p,{},false);quiet.render(0,512,data);CHECK(power(std::span(data.master).first(512))<.01);
}
static void speed(){
    for(int stacks:{1,4}){
        Slot m(Fx::Poly);m.p[synth::Unison]=float(stacks);
        Synth player(rate);MidiBuffer events;
        for(int i=0;i<12;++i)events.add(0,144,35+i,80);
        double start=now(),energy=0;
        for(int i=0;i<375;++i){
            std::array<Frame,256> data{};
            player.play(m,data,events,0,120);
            events.count=0;energy+=power(data);
        }
        std::cout<<"12 held voices x "<<stacks<<", two seconds in "<<1000*(now()-start)<<" ms"<<std::endl;
        CHECK(energy>1&&player.voices()==12);
    }
}
int main()try{
    enableFloatMode();
    oscillators();timings();integration();speed();
    std::cout<<"Instrument tests passed"<<std::endl;
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
