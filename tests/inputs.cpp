#include "check.hpp"
#include "storage.hpp"
#include "audio/take_writer.hpp"
#include <fstream>
using namespace ml;
constexpr int rate=48000;
static void captureFiles(const Paths& paths){
    vector<Frame> values(rate*3+911);
    for(int i=0;i<int(values.size());++i)values[i]={.14f*(i%7),-.026f*(i%13)};
    for(bool mono:{false,true}){
        auto path=paths.data/(mono?"mono.wav":"stereo.wav");
        TakeWriter live(path,rate,mono);
        live.write({values.data(),2*rate});
        auto prefix=Source::read(path,paths.cache);
        CHECK(prefix->count==rate*2&&prefix->channels==(mono?1:2));
        live.write({values.data()+2*rate,values.size()-2*rate});live.finish();
        auto src=Source::read(path,paths.cache);
        CHECK(src->count==int64_t(values.size())&&src->channels==(mono?1:2));
        for(int i=0;i<src->count;++i){
            auto x=values[i];if(mono)x.r=x.l;
            CHECK(((*src)[i]-x).peak()==0);
        }
        bool refused=false;
        try{TakeWriter exists(path,rate,false);}catch(const Error&){refused=true;}
        CHECK(refused&&fs::file_size(path)==80+values.size()*(mono?4:8));
        // Decoder interop with a tiny real RF64 file and simulated >4GiB fields.
        auto bytes=TakeWriter::header(rate,mono?1:2,src->count,true);
        std::fstream f(path,std::ios::in|std::ios::out|std::ios::binary);
        f.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());f.close();
        auto rf=Source::read(path,paths.cache);
        CHECK(rf->count==src->count&&((*rf)[281]-(*src)[281]).peak()==0);
    }
    auto h=TakeWriter::header(rate,2,900000003);
    CHECK(!std::memcmp(h.data(),"RF64",4)&&!std::memcmp(&h[12],"ds64",4));
    auto q=[&](int i){uint64_t n=0;for(int j=0;j<8;++j)n|=uint64_t(h[i+j])<<(j*8);return n;};
    CHECK(q(20)==900000003ull*8+72&&q(28)==900000003ull*8&&q(36)==900000003);
    auto empty=paths.data/"empty.wav";
    {TakeWriter canceled(empty,rate,false);}
    CHECK(!fs::exists(empty));
    std::cout<<"Float32 mono and stereo, checkpoint, overwrite protection, RF64 header and decoding OK"<<std::endl;
}
static void routeInputs(const Paths& dirs){
    Project p;p.master.fx.clear();p.rate=rate;
    ListenInputs listen{};
    for(int i=0;i<8;++i){
        p.inputs[i].armed=true;p.inputs[i].gain=-i;
        listen[i]=i%2==0;
    }
    auto& t=p.addTrack("Existing");
    p.inputs[0].track=p.inputs[1].track=t.id;
    auto id=t.id;
    bool duplicate=false;
    try{planInputs(p,listen,512,false);}catch(const Error&){duplicate=true;}
    CHECK(duplicate);
    p.inputs[1].track=0;
    auto plan=planInputs(p,listen,512,false);
    CHECK(plan.size()==8&&plan[0].route.track==id&&!plan[0].create);
    attachInputs(p,plan);CHECK(p.tracks.size()==8);
    auto file=dirs.data/"input-layout.mlab";saveProject(p,file);
    auto restored=loadProject(file,dirs,{});
    CHECK(restored.project.inputs==p.inputs);
    vector<float> input(8*511);
    for(int i=0;i<511;++i)for(int j=0;j<8;++j)input[8*i+j]=float(i+j*1000)/10000;
    vector<Frame> chunk(511),expected(511);
    for(int i=0;i<8;++i){
        auto& route=plan[i];CHECK(bool(route.monitor)==listen[i]);
        route.validate(8);auto level=route.extract(input,8,chunk);auto gain=toGain(-i);
        CHECK(level==input[8*510+i]*gain);
        for(int j=0;j<511;++j){
            CHECK(chunk[j].l==input[8*j+i]*gain&&chunk[j].l==chunk[j].r);
            if(listen[i])expected[j]+=chunk[j];
        }
        if(route.monitor)route.monitor->push(chunk);
    }
    auto stereo=plan[2];stereo.route.stereo=true;
    stereo.extract(input,8,chunk);
    for(int j=0;j<511;++j)CHECK(chunk[j].r==input[8*j+3]*toGain(-2));
    bool unavailable=false;
    try{stereo.validate(3);}catch(const Error&){unavailable=true;}
    CHECK(unavailable);
    for(auto& track:p.tracks)track.clips.emplace_back(Clip::audio(Source::fromPCM(vector<Frame>(48000,Frame{.1f,.2f}),rate)));
    Monitor mon;mon.recording.inputs=plan;mon.recording.replaceTrack=id;
    mon.recording.active=true;mon.recording.start=0;mon.recording.end=.5;
    AudioBlock buf;
    MixGraph offline(p,mon,true);
    offline.render(0,511,buf);
    CHECK(std::abs(buf.master[0].l-.8)<1e-6&&plan[0].monitor->available()==511);
    MixGraph live(p,mon,false);
    live.render(0,511,buf);
    for(int i=0;i<511;++i)CHECK((buf.master[i]-expected[i]).peak()<1e-6);
    live.render(rate/2,511,buf);
    CHECK(std::abs(buf.master[0].l-.8)<1e-6);
    std::cout<<"Eight-channel sample routing, stereo pair, independent monitor, punch and persistence OK"<<std::endl;
}
static void dummyRecord(const Paths& paths){
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER,"dummy");
    CHECK(SDL_Init(SDL_INIT_AUDIO));
    CHECK(string(SDL_GetCurrentAudioDriver())=="dummy");
    Project p;
    // SDL's dummy capture reports one physical input. Fan it out to two writers.
    p.inputs[1].channel=0;p.inputs[1].gain=-6;
    RecordRun run;run.inputs=planInputs(p,{true,false},512,false);
    for(size_t i=0;i<run.inputs.size();++i)run.inputs[i].file=paths.data/("track"+std::to_string(i)+".wav");
    run.feed=make_shared<RecordFeed>();run.active=true;run.lead=.01;
    Recorder rec;
    rec.start(run.inputs[0].file,rate,{}, {},run);
    run.feed->go.store(true,std::memory_order_release);
    double timeout=now()+3;
    while(rec.seconds()<.18&&!rec.failed()&&now()<timeout)SDL_Delay(2);
    CHECK(rec.seconds()>=.18&&!rec.failed());
    auto first=rec.finish();CHECK(first==run.inputs[0].file);
    auto a=Source::read(first,paths.cache),b=Source::read(run.inputs[1].file,paths.cache);
    CHECK(a->count==b->count&&a->channels==1&&b->channels==1);
    CHECK(run.inputs[0].monitor->available()>0);
    std::array<int,2> counts{};RecordPeak peak;
    while(rec.pop(peak))++counts.at(peak.lane);
    CHECK(counts[0]==counts[1]&&counts[0]>=15);
    std::cout<<"Dummy input captured "<<a->count<<" synchronized frames per track in two separate files"<<std::endl;
    SDL_Quit();
}
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    captureFiles(dirs);routeInputs(dirs);dummyRecord(dirs);return 0;
}catch(std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
