#include "check.hpp"
#include "audio/dsp.hpp"

using namespace ml;
int main()try {
    constexpr int rate=48000;
    MidiBuffer notes;
    vector<Frame> tone(rate);
    for(int i=0;i<rate;++i) {
        float s=.53f*std::sin(float(2*pi*700*i/rate))+.18f*std::cos(float(2*pi*130*i/rate));
        tone[i]={s,float(.4*std::sin(2*pi*2800*i/rate))};
    }
    for(int i=0;i<int(Fx::Plugin);++i){
        Slot m{Fx(i)};
        CHECK(!device(m.type).args.empty());
        auto& d=device(m.type);
        for(size_t j=0;j<d.args.size();++j){
            auto& p=d.args[j];
            CHECK(m.p[j]==p.initial);CHECK(p.min<=p.initial&&p.initial<=p.max);
            CHECK(std::abs(p.actual(p.normalized(p.initial))-p.initial)<std::max(.011f,p.step));
        }
        auto audio=tone;Processor fx(m,rate);
        for(int at=0;at<rate;at+=512) {
            CHECK(fx.process(m,{audio.data()+at,size_t(std::min(512,rate-at))},{rate,at,120.,notes,true}));
        }
        double sq=0;
        for(auto y:audio){
            CHECK(std::isfinite(y.l)&&std::isfinite(y.r)&&y.peak()<5);
            sq+=y.l*y.l+y.r*y.r;
        }
        CHECK(sq>1);
        fx.reset();
        std::cout<<d.name.en<<" "<<std::sqrt(sq/(2*rate))<<std::endl;
    }
    {
        Slot s(Fx::Eq);
        CHECK(std::abs(eqResponse(s,700,rate))<.001);
        s.p[3*eqStride+1]=6;
        CHECK(std::abs(eqResponse(s,700,rate)-6)<.01f);
        Processor fx(s,rate);std::array<Frame,512> left{};
        s.p[3*eqStride+4]=3;
        for(int i=0;i<512;++i)left[i]={1,1};
        fx.process(s,left,{rate,0,120,notes,true});
        for(auto v:left)CHECK(v.r==1);
    }
    {
        Slot s(Fx::Limiter);s.p[0]=14;s.p[1]=-2;
        Processor fx(s,rate);auto audio=tone;
        for(int at=0;at<rate;at+=512)
            fx.process(s,{audio.data()+at,size_t(std::min(512,rate-at))},{rate,at,120,notes,true});
        for(int i=0;i<fx.latency();++i)CHECK(audio[i].peak()==0);
        Meter meter;meter.add(audio);auto r=meter.finish();
        std::cout<<"Ceiling -2.0 output "<<r.truePeak<<" dBTP"<<std::endl;
        CHECK(r.samplePeak<=-1.999f&&r.truePeak<-1.92f&&r.truePeak>-2.25f);
    }
    Project p;Edit e;History h;
    auto& t=p.addTrack("test");
    auto src=Source::fromPCM(tone,rate);
    t.clips.push_back(Clip::audio(src));
    auto& c=t.clips[0];c.start=2;c.reverse=true;
    h.push(p,e,"split");t.split(c.id,2.4,120);
    CHECK(t.clips.size()==2&&std::abs(t.clips[0].offset-.6)<1e-8);
    CHECK(t.clips[1].offset==0&&t.clips[1].reverse);
    h.undo(p,e);CHECK(p.tracks.front().clips.size()==1);
    h.redo(p,e);CHECK(p.tracks.front().clips.size()==2);
    auto& a=p.tracks.front();a.insert(2.2,1,120);
    CHECK(a.clips.size()==3);CHECK(std::abs(a.end()-4.)<1e-6);
    a.remove(2.2,3.2,120,true);CHECK(std::abs(a.end()-3.)<1e-6);
    auto* l=a.lane(Target::Volume,0,0,true);l->set(2,5);l->set(1,-5);CHECK(l->at(1.5,0)==0);
    for(int i=0;i<int(presetNames().size());++i) {auto a=masterPreset(i);CHECK(a.size()<=maxSlots);}
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
