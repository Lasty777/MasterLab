#include "check.hpp"
#include "storage.hpp"
#include "audio/sampler.hpp"
using namespace ml;
constexpr int rate=48000;
static vector<Frame> render(Project p){
    AudioBlock buf;
    MixGraph graph(p,{},true);
    CHECK(graph.latency()==0);
    vector<Frame> signal;
    for(int i=0;i<rate;i+=379){
        int n=std::min(rate-i,379);
        graph.render(i,n,buf);CHECK(buf.ok);
        signal.insert(signal.end(),buf.master.begin(),buf.master.begin()+n);
    }
    return signal;
}
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    vector<Frame> pcm(rate);
    for(int i=0;i<rate;++i)pcm[i]={float(std::sin(i*.105)*.55),float((i%1500)/5000.)};
    auto file=temp.dir/path("Исходник.wav");
    Writer w(file,{Format::Float32,rate,false});w.write(pcm);w.finish();
    auto src=Source::read(file,temp.dir);
    auto clip=Clip::audio(src,0);clip.fadeIn=clip.fadeOut=0;
    auto points=slicePoints(clip,{},16,0);
    CHECK(points.size()==16&&points[0]==0&&points[8]==.5);
    vector<double> hits{.002,.025,.5,.5,.82,.86,.992};
    auto marks=slicePoints(clip,hits,0,.05);
    CHECK(marks.size()==4&&marks[1]==.5&&marks[2]==.82);
    Project p;p.master.fx.clear();p.rate=rate;p.tracks.push_back(sliceToPads(clip,p.bpm,points));
    auto verify=[&](const Project& p,bool reverse){
        auto y=render(p);
        float err=0;
        for(int i=0;i<rate;++i)err=std::max(err,(y[i]-pcm[reverse?rate-1-i:i]).peak());
        std::cout<<"Reconstruction error "<<err<<std::endl;
        CHECK(err<1e-5);
    };
    verify(p,false);
    clip.reverse=true;p.tracks.front()=sliceToPads(clip,p.bpm,marks);
    verify(p,true);
    auto dest=temp.dir/"collected"/"pads.mlab";
    collectProject(p,dest);
    auto loaded=loadProject(dest,dirs,{});CHECK(loaded.warnings.empty());
    auto& pads=loaded.project.tracks.front().pads;
    CHECK(pads.size()==4&&pads.at(36).src==pads.at(39).src&&pads.at(39).zone.reverse);
    verify(loaded.project,true);
    CHECK(std::distance(fs::directory_iterator(dest.parent_path()/"Media"),fs::directory_iterator{})==1);
    {
        auto simple=Source::fromPCM({{0,0},{.1f,0},{.2f,0},{.3f,0},{.4f,0},{.5f,0},{.6f,0},{.7f,0}},rate);
        Sampler player(rate);
        Track t;t.instrument=Instrument::Sample;t.sampler=simple;t.attack=.01f;
        auto& z=t.sample;z.gain=0;z.mode=SampleMode::Loop;z.loopStart=.25;z.loopEnd=.75;z.crossfade=0;
        MidiBuffer notes;notes.add(0,144,60,127);
        std::array<Frame,32> data{};
        player.render(t,data.data(),32,notes);
        for(int i=0;i<32;++i)CHECK(data[i].l==simple->samples[i<6?i:2+(i-6)%4].l);
        z.mode=SampleMode::PingPong;player.reset();data={};
        player.render(t,data.data(),32,notes);
        for(int i=0;i<32;++i)CHECK(data[i].l==simple->samples[i<6?i:2+std::abs((i-5)%6-3)].l);
        z.mode=SampleMode::Gate;z.reverse=true;player.reset();data={};
        player.render(t,data.data(),32,notes);
        for(int i=0;i<32;++i)CHECK(data[i].l==(*simple)[7-i].l);
    }
    {
        Track t;t.instrument=Instrument::Pads;
        auto steady=Source::fromPCM(vector<Frame>(rate,{.4f,.4f}),rate);
        auto& a=t.pads[36];a.src=steady;a.zone.choke=1;a.zone.pan=-100;
        auto& b=t.pads[38];b.src=steady;b.zone.choke=1;b.zone.pan=100;
        Sampler sampler(rate);
        MidiBuffer notes;notes.add(0,144,36,127);notes.add(7,128,36,0);notes.add(214,144,38,127);
        vector<Frame> signal(902);
        sampler.render(t,signal.data(),int(signal.size()),notes);
        CHECK(signal[200].l>.39&&signal[200].r==0);
        CHECK(signal[880].r>.39&&signal[880].l==0);
        std::cout<<"One-shot, pan and exclusive group OK"<<std::endl;
    }
    {
        Sampler sampler(rate);Track t;t.instrument=Instrument::Sample;t.sampler=src;t.attack=.1;
        t.sample.gain=0;t.sample.mode=SampleMode::Loop;t.sample.reverse=true;t.sample.crossfade=2;
        for(auto kind:{SampleFilter::LowPass,SampleFilter::HighPass,SampleFilter::BandPass}){
            sampler.reset();t.sample.filter=kind;t.sample.cutoff=9100;t.sample.resonance=6;
            MidiBuffer notes;notes.add(0,144,62,90);notes.add(371,224,127,126);notes.add(94000,128,62,0);
            vector<Frame> signal(rate*3);sampler.render(t,signal.data(),int(signal.size()),notes);
            double rms=0;
            for(auto y:signal){CHECK(std::isfinite(y.l)&&std::isfinite(y.r));rms+=y.l*y.l;}
            std::cout<<"Filter "<<int(kind)<<" energy "<<rms<<" last "<<signal.back().peak()<<std::endl;
            CHECK(signal.back().peak()==0);
            if(kind==SampleFilter::LowPass)CHECK(rms>5000&&rms<9500);
            if(kind==SampleFilter::HighPass)CHECK(rms>.25&&rms<2);
            if(kind==SampleFilter::BandPass)CHECK(rms>25&&rms<220);
        }
    }
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
