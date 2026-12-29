#include "check.hpp"
#include "storage.hpp"
#include "audio/audition.hpp"
#include "audio/calibration.hpp"
#include "driver/wire.hpp"
#include "driver/pcm.hpp"
#include <iostream>

using namespace ml;
namespace {
void pcm(){
    using namespace ml::card;
    for(int endian:{0,16})for(int kind:{0,1,2,3,4,8,9,10,11}){
        auto codec=Codec::from(kind+endian);
        CHECK(codec.bytes>0&&codec.bytes<=8);
        float values[]={-1,8,-.81f,8,-.00127f,8,0,8,.1543f,8,1,8,2,8,NAN,8};
        uint8_t bytes[67];
        std::fill_n(bytes,67,0x55);
        codec.write(bytes+1,values,2,8);
        CHECK(bytes[0]==0x55&&bytes[1+8*codec.bytes]==0x55);
        float data[24]={};
        codec.read(data+1,3,bytes+1,8);
        for(int i=0;i<8;++i){
            auto v=values[2*i];
            CHECK(std::abs(data[3*i+1]-(std::isfinite(v)?clamp(v,-1.f,1.f):0.f))<.000031);
            CHECK(!data[3*i]&&!data[3*i+2]);
        }
        if(kind==1){
            auto* p=bytes+1;
            CHECK(p[endian?2:0]==128&&p[1]==0&&p[endian?0:2]==0);
        }
    }
    CHECK(Codec::from(32).bytes==0);
    card::Ring ring;
    ring.read=ring.write=UINT32_MAX-4;
    vector<float> storage(card::slotCount*3),in(612),out(612);
    for(int i=0;i<612;++i)in[i]=.01f*i;
    CHECK(ring.push(in.data(),204,3,storage.data())==204);
    CHECK(ring.available()==204&&ring.pull(out.data(),208,3,storage.data())==204&&out==in);
    card::Report r{48000,8,8,256,64,1024,-1};
    CHECK(chooseBlock(0,r)==256&&chooseBlock(36,r)==64&&chooseBlock(385,r)==512&&chooseBlock(2048,r)==1024);
    r.granularity=32;CHECK(chooseBlock(370,r)==384);
    r.granularity=0;CHECK(chooseBlock(512,r)==256);
    std::cout<<"18 PCM layouts, alignment, clamping, ring wrap, fixed and variable hardware periods OK\n";
}
template<class Fn> bool fails(Fn&& f){try{f();}catch(const std::exception&){return true;}return false;}
AudioOptions device(string name){
    auto d=card::query(name);
    CHECK(d.name==name&&d.outputs==8&&d.rate==48000&&d.block==128&&d.inputNames[0]=="QA In 1");
    AudioOptions opt;opt.asio=d;
    opt.mainPair=3;opt.cuePair=1;opt.inputPair=3;opt.periods=4;
    return opt;
}
void bridge(){
    auto opt=device("QA interface");
    auto d=card::query("QA Пульт",true);
    CHECK(d.outputs==8&&d.inputNames[3]=="QA In 4"&&d.outputNames[2]=="Канал 3");
    CHECK(fails([&]{card::query("missing");}));
    opt.asio.name="dsd";
    CHECK(fails([&]{card::Stream s(opt,48000);}));
    opt.asio.name="fixed";
    opt.nativeBuffer=false;opt.block=512;
    {card::Stream s(opt,48000);CHECK(s.period()==128);}
    opt.asio.name="loop";
    card::Input input(48000,8,0xff);
    card::Stream s(opt,48000,&input);
    CHECK(s.period()==512&&s.inputDelay()+s.outputDelay()==512);
    card::Stream preview(opt,48000,nullptr,true);
    CHECK(fails([&]{card::Stream other(opt,48000);}));
    std::array<Frame,1024> main,cue,audition;
    for(int i=0;i<1024;++i){
        main[i]={float(i)*.0004f,-.5f};
        cue[i]={-.1f,.075f};
        audition[i]={.125f,.15f};
    }
    for(int i=0;i<5;++i){s.put(main,cue);preview.put(audition);}
    CHECK(s.queued()==5120&&preview.queued()==5120);
    preview.start();s.start();
    vector<float> samples(8*4096);
    int got=0;
    auto until=now()+4;
    while(got<4096&&now()<until){
        got+=input.read(samples.data()+got*8,std::min(4096-got,173),false);
        if(got<4096)s.wait(2);
    }
    CHECK(got==4096&&!input.overflow());
    int both=0;
    for(int i=0;i<got;++i){
        auto* p=samples.data()+8*i;
        CHECK(p[0]==0&&p[1]==0&&p[4]==0&&p[5]==0);
        if(p[7]&&p[2]>.01f){
            CHECK(p[7]==-.5f&&std::abs(p[2]-.025f)<.00001f&&std::abs(p[3]-.225f)<.00001f);
            ++both;
        }
    }
    CHECK(both>=2048);
    preview.stop();s.stop();
    CHECK(s.queued()==0);
    s.put(main);s.flush();s.start();
    while(s.queued()&&now()<until)s.wait(2);
    s.stop();
    CHECK(s.queued()==0);
    std::cout<<"Eight-channel capture, ASIO double buffers, clocked preview and cue isolation: "<<both<<" simultaneous samples OK\n";
}
void routing(const Path& folder,int rate,bool multi){
    auto opt=device("Loop");opt.nativeBuffer=false;opt.block=512;opt.periods=6;
    auto id=std::to_string(rate);
    Project p;p.master.fx.clear();p.rate=rate;
    auto& t=p.addTrack("Signal");
    vector<Frame> values(rate);
    for(int i=0;i<rate;++i)values[i]={.093f*std::sin(.019f*i),-.22f*std::cos(.013f*i)};
    auto ref=Source::fromPCM(values,rate);
    t.clips.emplace_back(Clip::audio(ref,0.));
    Transport transport;Recorder recorder;Monitor m;m.gainDb=0;
    auto& run=m.recording;
    run.active=true;run.feed=make_shared<RecordFeed>();
    auto path=folder/(id+"-main.wav");
    auto other=folder/(id+"-cue.wav");
    if(multi){
        InputTake a{},b{};
        a.route.channel=6;a.route.stereo=true;a.file=path;
        b.route.channel=2;b.route.stereo=true;b.file=other;
        run.inputs={a,b};
    }
    recorder.start(path,rate,opt,{},run);
    transport.configure(opt);transport.publish(p,m);transport.play(0,true);
    auto limit=now()+4;
    while(transport.playing()&&now()<limit&&transport.timeline()<.21)SDL_Delay(1);
    auto error=transport.error();
    if(!error.empty())throw Error(error);
    CHECK(transport.playing()&&transport.timeline()>=.21&&recorder.active());
    CHECK(transport.deviceRate()==48000&&transport.deviceBuffer()==512);
    CHECK(run.feed->go&&run.feed->graphLatency==(rate==48000?512:494));
    transport.stop();
    auto file=recorder.finish();
    CHECK(file==path&&!recorder.failed());
    auto src=Source::read(file,folder);
    CHECK(src->rate==rate&&src->count>.16*rate);
    float max=0;
    for(int i=900;i<std::min<int64_t>(src->count-256,rate*.14);++i)
        max=std::max(max,((*src)[i]-values[i]).peak());
    std::cout<<"Clocked transport + recording at "<<rate<<" Hz, compensated loopback error "<<max<<", "<<src->count<<" frames\n";
    CHECK(max<(rate==48000?.00001f:.0001f));
    if(multi){
        auto side=Source::read(other,folder);
        CHECK(side->count==src->count&&side->peak==0);
    }
    transport.releaseDevices();
}
void measurement(){
    for(int rate:{32000,44100,48000,96000,192000}){
        IOProbe test(rate);
        vector<float> input(test.send.size());
        for(int lag:{-109,0,234,rate*44/100}){
            std::fill(input.begin(),input.end(),.00031f);
            for(int i=0;i<int(input.size());++i){
                int j=i-lag;
                if(j>=0&&j<int(input.size()))input[i]-=.24f*test.send[j];
                input[i]+=.00002f*std::sin(.123*i);
            }
            auto check=test.detect(input,127.65);
            CHECK(check.correlation>.995f&&check.inverted&&check.spread<.01);
            CHECK(std::abs(check.correction*rate/1000.+lag)<.01);
            CHECK(std::abs(check.measuredMs()*rate/1000.-127.65-lag)<.01);
        }
        if(rate!=48000)continue;
        input.assign(input.size(),0);
        CHECK(fails([&]{test.detect(input);}));
        input=test.send;input[400]=1;
        CHECK(fails([&]{test.detect(input);}));
        input=test.send;
        for(int i=0;i<int(input.size())-1000;++i)input[i+1000]+=test.send[i]*.95f;
        CHECK(fails([&]{test.detect(input);}));
        input=test.send;
        std::rotate(input.begin()+test.start[1]-1000,input.begin()+test.start[1]-300,input.begin()+test.start[1]+test.length+400);
        CHECK(fails([&]{test.detect(input);}));
        std::fill(input.begin(),input.end(),.003f);
        CHECK(fails([&]{test.detect(input);}));
    }
    auto opt=device("Loop");opt.nativeBuffer=false;opt.block=512;opt.periods=6;opt.recordOffset=-57.144;
    auto aligned=measureIO(opt,44100,true,true);
    CHECK(std::abs(aligned.correction)<.015&&std::abs(aligned.measuredMs()-512./48)<.015);
    opt.compensateIO=false;
    auto raw=measureIO(opt,48000,false,false);
    CHECK(raw.applied==0&&std::abs(raw.correction+512./48)<.001);
    CHECK(fails([&]{measureIO(opt,48000,false,true,[](float f){if(f>.04)throw Cancelled();});}));
    std::cout<<"Loopback calibration "<<raw.measuredMs()<<" ms, signed offset "<<raw.correction
             <<" ms, compensated 44.1 kHz residual "<<-aligned.correction<<" ms. Reject silence, echoes, clipping, drift OK\n";
}
void browser(const Path& folder){
    auto config=device("QA Стерео");
    config.recordOffset=-2.5125;config.periods=3;config.inputPair=1;config.nativeBuffer=true;config.compensateIO=true;
#ifdef _WIN64
    Preferences a,b;
    a.audio=config;
    Paths dirs{path(SDL_GetBasePath()),folder,{},folder};
    a.save(dirs);b.read(dirs);
    CHECK(b.audio==config&&b.audio.asio.outputNames[6]=="QA Out 7");
    config.periods=1;config.nativeBuffer=false;config.compensateIO=false;
    a.audio=config;a.save(dirs);b.read(dirs);CHECK(b.audio==config);
    a.audio={};a.save(dirs);
    Preferences standard;standard.read(dirs);CHECK(!standard.audio.asio&&standard.audio.periods==3);
#endif
    vector<Frame> values(32000);
    for(size_t i=0;i<values.size();++i)values[i]={.12f*std::sin(.015f*i),0};
    auto src=Source::fromPCM(std::move(values),32000);
    config.periods=4;
    Audition preview;
    preview.play(src,config,.33f,0,true);
    auto limit=now()+4;
    while(preview.active()&&preview.position()<.08&&now()<limit){
        preview.update(.23f,true,1.3f);SDL_Delay(2);
    }
    CHECK(preview.active()&&preview.position()>=.08);
    card::Stream playback(config,48000);
    std::array<Frame,1024> blank{};
    playback.put(blank);playback.start();
    preview.stop();CHECK(!preview.active());
    playback.put(blank);SDL_Delay(4);playback.stop();
    std::cout<<"Concurrent browser preview, project timing and native settings OK\n";
}
void faults(){
    auto opt=device("QA");
    for(auto name:{"reset","rate","unavailable","disconnect"}){
        opt.asio.name=name;
        card::Stream stream(opt,48000);
        std::array<Frame,1024> data{};
        stream.put(data);stream.start();
        bool fault=fails([&]{
            auto until=now()+4;
            while(now()<until){if(stream.queued()<1024)stream.put(data);stream.wait(3);}
        });
        CHECK(fault);
    }
    std::cout<<"ASIO reset, rate change, failed start and unexpected helper exit handled OK\n";
}
}
int main()try{
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER,"dummy");
    CHECK(SDL_Init(SDL_INIT_AUDIO));
    TestArea temp;
    pcm();bridge();routing(temp.dir,48000,true);routing(temp.dir,44100,false);browser(temp.dir);faults();measurement();
    SDL_Quit();return 0;
}catch(std::exception& e){std::cerr<<e.what()<<'\n';SDL_Quit();return 1;}
