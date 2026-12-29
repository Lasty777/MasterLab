#include "check.hpp"
#include "storage.hpp"
#include "audio/audition.hpp"

using namespace ml;
namespace {
void pairs(){
    std::array<Frame,257> x{},y{},copy{};
    std::array<float,257*8> packed{};
    for(int i=0;i<257;++i){x[i]={i*.001f,-i*.002f};y[i]={.125f,.025f*i};}
    int checked=0;
    for(int channels=2;channels<=8;++channels)for(int a=0;a<channels/2;++a)for(int b=-1;b<channels/2;++b){
        auto io=AudioPort{channels,a,b};
        if(a==b){CHECK(!io.valid());continue;}
        io.pack(packed,x,y);
        io.extract(copy,packed);
        for(int i=0;i<257;++i){
            CHECK((x[i]-copy[i]).peak()==0);
            for(int j=0;j<channels;++j)if(j/2!=a&&j/2!=b)CHECK(packed[i*channels+j]==0.f);
        }
        if(b>=0){
            AudioPort{channels,b}.extract(copy,packed);
            for(int i=0;i<257;++i)CHECK((y[i]-copy[i]).peak()==0);
        }
        ++checked;
    }
    for(auto invalid:{AudioPort{2,0,1},AudioPort{2,1,-1},AudioPort{4,1,1},AudioPort{8,-1,1},AudioPort{1,0,-1}}){
        bool failed=false;
        try{invalid.pack(packed,x,y);}catch(const Error&){failed=true;}
        CHECK(failed);
    }
    std::cout<<checked<<" I/O pair layouts, exact channel separation\n";
}
Project trackMix(){
    Project p;
    vector<Frame> tone(p.rate),primary(p.rate);
    for(int i=0;i<p.rate;++i){
        float v=.122f*float(std::sin(i*.1));
        tone[i]={v,-v};primary[i]={.02f,.031f};
    }
    auto& t=p.addTrack("PFL");
    t.clips.push_back(Clip::audio(Source::fromPCM(std::move(tone),p.rate)));
    t.mute=true;t.volume=-72;t.sends[0].amount=.7f;
    t.fx={Slot(Fx::Limiter)};t.fx[0].p[3]=3;
    auto& g=p.addGroup("Group");g.fx={Slot(Fx::Limiter)};g.fx[0].p[3]=4;t.output=g.id;
    p.master.fx={Slot(Fx::Limiter)};p.master.fx[0].p[3]=5;
    p.addTrack("Main").clips.push_back(Clip::audio(Source::fromPCM(std::move(primary),p.rate)));
    return p;
}
void pfl(){
    auto p=trackMix();
    Monitor m;m.pfl.push_back(p.tracks[0].id);m.privateClick=true;m.metronome=true;m.gainDb=0;
    auto a=make_shared<MixGraph>(p,m,false);
    auto normal=make_shared<MixGraph>(p,Monitor{},true);
    CHECK(a->latency()==normal->latency()&&a->latency()>=576);
    AudioBlock mix{},reference{};
    float leak=0,delayError=0,click=0;
    for(int k=0;k<12000;k+=257){
        a->render(k,257,mix);normal->render(k,257,reference);
        for(int j=0;j<257;++j){
            int t=k+j-a->latency();
            auto expected=t<0?Frame{}:p.tracks[0].clips[0].src->samples[t];
            delayError=std::max(delayError,(mix.cue[j]-expected).peak());
            click=std::max(click,mix.cueClick[j].peak());
            leak=std::max(leak,(mix.listen[j]-reference.master[j]).peak());
            CHECK((mix.master[j]-reference.master[j]).peak()==0);
        }
    }
    std::cout<<"PFL through muted track and delayed group, master leakage "<<leak<<", timing error "<<delayError<<"\n";
    CHECK(leak<.000001f&&delayError<.000001f&&click>.1f);
    m.pfl.clear();
    auto release=make_shared<MixGraph>(p,m,false,a.get());
    release->render(12336,512,mix);
    CHECK(mix.cue[400].peak()==0&&mix.cue[25].peak()>0);
}
void profiles(){
    RoomSettings settings;
    for(int rate:{8000,44100,48000,96000,192000}){
        AudioBlock b{};
        ListeningRoom processor;
        for(int i=0;i<int(ListenProfile::Count);++i){
            settings.profile=ListenProfile(i);
            for(int frame=0;frame<6144;frame+=512){
                for(int j=0;j<512;++j){
                    b.listen[j]=b.master[j]={.25f,-.2f};b.cue[j]={.13f,.06f};
                }
                processor.apply(b,512,rate,settings,true);
                for(int j=0;j<512;++j){
                    CHECK((b.master[j]-Frame{.25f,-.2f}).peak()==0&&(b.listen[j]-b.master[j]).peak()==0);
                    CHECK(std::isfinite(b.cue[j].l)&&std::isfinite(b.cue[j].r)&&b.cue[j].peak()<=1);
                }
            }
            if(i==int(ListenProfile::Pocket))CHECK(b.cue[316].side()==0);
        }
        processor={};
        settings.profile=ListenProfile::Headphones;
        for(int j=0;j<512;++j)b.listen[j]={.27f,.27f};
        processor.apply(b,512,rate,settings,false);
        for(int j=0;j<512;++j)CHECK((b.listen[j]-Frame{.27f,.27f}).peak()==0);
        for(int j=0;j<512;++j)b.listen[j]={.3f,0};
        processor.apply(b,512,rate,settings,false);
        CHECK(b.listen[511].r>.01f&&std::abs(b.listen[511].mid()-.15f)<.00001f);
    }
    std::cout<<"All monitor profiles at five rates, no effect on printed bus\n";
}
void configuration(){
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    Preferences a,b;
    a.audio.output="Interface";a.audio.cuePair=2;a.audio.mainPair=1;a.audio.inputPair=1;
    a.audio.room.profile=ListenProfile::Voice;a.audio.room.mix=24.f;a.audio.room.cueDb=-13;
    a.save(dirs);b.read(dirs);CHECK(a.audio==b.audio&&!b.audio.separate());
    a.audio.cueOutput="Headphones";a.audio.cuePair=1;
    a.save(dirs);b.read(dirs);CHECK(a.audio==b.audio&&b.audio.separate());
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER,"dummy");
    CHECK(SDL_Init(SDL_INIT_AUDIO));
    {
        auto outputs=devices(false);CHECK(!outputs.empty());
        auto project=trackMix();
        Transport t;
        AudioOptions opt;opt.output=outputs[0].name;opt.cuePair=0;
        t.configure(opt);t.publish(project,{});t.play(0);
        string error;
        for(int j=0;j<500&&error.empty();++j){SDL_Delay(2);error=t.error();}
        CHECK(!error.empty()&&!t.playing());
        opt.cuePair=-1;t.configure(opt);t.publish(project,{});t.play(0);
        for(int j=0;j<250&&t.position()<.02;++j)SDL_Delay(2);
        CHECK(t.playing()&&t.position()>=.02);
        double at=t.position();
        opt.room.profile=ListenProfile::Pocket;t.configure(opt);
        SDL_Delay(70);CHECK(t.playing()&&t.position()>at);
        t.stop();
    }
    SDL_Quit();
    std::cout<<"Preferences, rejection of shared pair, dummy driver and live switch OK\n";
}
}
int main()try{
    pairs();pfl();profiles();configuration();return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
