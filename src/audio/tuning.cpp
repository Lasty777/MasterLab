#include "tuning.hpp"
#include <signalsmith-stretch/signalsmith-stretch.h>

namespace ml {
void TuneOptions::constrain(){
    key.scale=clamp(key.scale,0,scaleCount-1);key.root=clamp(key.root,0,11);
    strength=clamp(finite(strength),0.f,100.f);flatten=clamp(finite(flatten),0.f,100.f);
    glide=clamp(finite(glide),0.f,300.f);transpose=clamp(finite(transpose),-12.f,12.f);
    formants=clamp(finite(formants),-12.f,12.f);reference=clamp(finite(reference),400.f,480.f);
    gate=clamp(finite(gate),-84.f,-18.f);certainty=clamp(finite(certainty),50.f,95.f);
    minimum=clamp(finite(minimum),30.f,350.f);
    range=clamp(range,0,3);channel=clamp(channel,0,3);
}
float TuneOptions::nearest(float center)const{
    float p=center-offset();
    int lo=key.nearest(int(std::floor(p)),-1),hi=key.nearest(int(std::ceil(p)),1);
    return float((p-lo<=hi-p)?lo:hi)+offset();
}
bool TuneMap::valid()const{
    if(!src||src->rate<8000||src->rate>384000||!(duration>=.039&&duration<=86400.)||
       !(speed>=.0625&&speed<=16&&offset>=0&&offset+duration*speed<=src->duration()+.002))return false;
    int end=0;
    for(const auto& n:notes){
        if(n.first<end||n.last<=n.first||n.last>std::ceil(duration*pitchRate-1.e-8)||
          !(n.center>0&&n.center<128&&n.target>=0&&n.target<=127&&std::isfinite(n.level)&&std::isfinite(n.confidence)))return false;
        end=n.last;
    }
    return true;
}
bool TuneMap::fits(const Clip& c)const{
    return !c.midi&&!c.reverse&&c.src&&std::abs(c.offset)<1.e-7&&std::abs(c.speed-1)<1.e-7&&
        std::abs(c.duration-duration)<1.1/c.src->rate;
}
Clip TuneMap::original(Clip c)const{
    c.src=src;c.file=file;c.offset=offset;c.speed=speed;c.stream=stream;c.reverse=reverse;c.duration=duration;
    c.tuning.reset();c.warp.reset();c.constrain();return c;
}
void PitchStudy::correct(){
    auto& o=map.opt;
    o.constrain();curve.assign(dots.size(),{});
    const float strength=o.strength*.01f;
    const float flatten=o.flatten*.01f*strength;
    for(auto& note:map.notes){
        if(!note.manual)note.target=o.nearest(note.center);
        if(note.bypass)continue;
        float tune=std::lerp(0.f,note.target-note.center,strength)+o.transpose;
        bool dry=std::abs(tune)<.001f&&std::abs(o.formants)<.001f&&flatten==0;
        if(dry)continue;
        for(int i=note.first;i<note.last;++i){
            auto& d=dots[i];
            if(d.pitch<=0||d.level<o.gate-4||d.confidence*100<o.certainty-12)continue;
            float drift=clamp(note.center-d.pitch,-5.f,5.f)*flatten;
            curve[i]={clamp(tune+drift,-24.f,24.f),1};
        }
    }
    // Bidirectional one-pole smoothing leaves the correction centred on
    // transitions. A gap interrupts the glide, protecting non-voiced audio.
    float k=o.glide>0?1.f-std::exp(-30.f/o.glide):1;
    auto smooth=[&](int i,int prev){
        if(curve[i].mix&&curve[prev].mix)curve[i].shift=std::lerp(curve[prev].shift,curve[i].shift,k);
    };
    for(int i=1;i<int(curve.size());++i)smooth(i,i-1);
    for(int i=int(curve.size())-2;i>=0;--i)smooth(i,i+1);
}
PitchStudy::Value PitchStudy::at(double t)const{
    if(curve.empty()||t<0||t>=map.duration)return {};
    double p=std::max(0.,t*pitchRate-.5);
    int i=std::min(int(p),int(curve.size())-1);
    auto a=curve[i],b=curve[std::min(i+1,int(curve.size())-1)];
    float f=float(p-i);
    auto shift=a.mix&&b.mix?std::lerp(a.shift,b.shift,f):a.mix?a.shift:b.shift;
    return {shift,std::lerp(a.mix,b.mix,f)};
}
void PitchStudy::snap(bool manual){
    if(manual)for(auto& n:map.notes){n.manual=false;n.bypass=false;}
    correct();
}
void PitchStudy::move(int index,float pitch){
    if(index<0||index>=int(map.notes.size()))return;
    auto& n=map.notes[index];
    n.manual=true;n.bypass=false;
    n.target=clamp(finite(pitch),std::max(0.f,n.center-24),std::min(127.f,n.center+24));
    correct();
}
int PitchStudy::guide(const Track& track,double start,const Timebase& timing){
    const auto& opt=map.opt;
    int count=0;
    vector<float> closest(map.notes.size(),-1.f);
    for(auto& c:track.clips)if(c.midi&&!c.muted&&!c.sessionOnly){
        for(auto& note:c.notes)if(!note.muted){
            double lo=timing.advance(c.start,note.beat)-start;
            double hi=std::min(c.end()-start,timing.advance(c.start,note.beat+note.length)-start);
            auto it=std::lower_bound(map.notes.begin(),map.notes.end(),lo,[](const TuneNote& n,double t){return n.end()<=t;});
            for(;it!=map.notes.end()&&it->start()<hi;++it){
                double length=std::min(it->end(),hi)-std::max(it->start(),lo);
                float pitch=float(note.key)+opt.offset();
                float d=std::abs(pitch-it->center);
                if(d>24)continue;
                auto& best=closest[size_t(it-map.notes.begin())];
                float score=float(length)/(1.f+d*.08f);
                if(score<=best)continue;
                if(best<0)++count;
                best=score;it->manual=true;it->target=pitch;it->bypass=false;
            }
        }
    }
    correct();return count;
}
Clip PitchStudy::midi(const Clip& c,const Timebase& timing,bool expression)const{
    auto q=[&](double s){return timing.spanBeats(c.start,s);};
    Clip result=Clip::pattern(c.start,q(map.duration),timing);
    result.name=c.name+" · MIDI";result.scene=c.scene;result.sessionOnly=c.sessionOnly;result.follow=c.follow;
    for(auto& n:map.notes){
        if(n.bypass)continue;
        auto pitch=std::lerp(n.center,n.target,map.opt.strength*.01f)+map.opt.transpose;
        int key=clamp(int(std::round(pitch)),0,127);
        int velocity=clamp(int(std::round(128+2.25f*n.level)),20,124);
        double length=std::min(n.end(),map.duration)-n.start();
        if(length<.001)continue;
        result.notes.push_back({q(n.start()),q(n.start()+length)-q(n.start()),key,velocity});
        if(expression){
            int last=-1;
            for(int i=n.first;i<n.last;++i){
                auto& dot=dots[i];
                float actual=dot.pitch>0?dot.pitch+curve[i].shift:float(pitch);
                int bend=clamp(int(std::round(8192+4096*(actual-key))),0,16383);
                if(last>=0&&std::abs(last-bend)<20)continue;
                setController(result.controllers,pitchBend,q(double(i)/pitchRate),bend);
                last=bend;
            }
            setController(result.controllers,pitchBend,q(n.start()+length),8192);
        }
    }
    return result;
}
namespace {
void renderTune(const PitchStudy& pitch,int64_t first,int64_t last,const Sink& dest,const Sink& before,const Progress& cb){
    auto& map=pitch.map;
    if(!map.valid()||last<=first||pitch.curve.size()!=pitch.dots.size()||pitch.curve.empty())
        throw Error(tr("Проверьте границы настройки","Check tuning range"));
    int sr=map.src->rate;
    const auto& opt=map.opt;
    const int block=std::max(32,sr/125);
    signalsmith::stretch::SignalsmithStretch<float> dsp(469);
    dsp.configure(2,int(sr*(opt.range==2?.115:.078)),block);
    const int pre=dsp.inputLatency(),post=dsp.outputLatency();
    int size=std::max({block,pre,post});
    vector<float> l(size),r(size),x(size),y(size);
    vector<Frame> wet(size),dry(size);
    std::array<float*,2> input{l.data(),r.data()},output{x.data(),y.data()};
    auto original=map.original(Clip{});
    auto sinc=map.speed==1?nullptr:std::make_unique<SincTable>(map.speed);
    auto count=frames(map.duration,sr);
    auto sample=[&](int64_t j){
        if(j<0||j>=count)return Frame{};
        double at=original.sourceAt(double(j)/sr)*sr;
        return sinc?sinc->read(*map.src,at):(*map.src)[int64_t(std::llround(at))];
    };
    auto read=[&](int64_t start,int n){
        for(int j=0;j<n;++j){auto a=sample(start+j);l[j]=a.l;r[j]=a.r;}
    };
    // Render a little lead-in for preview cuts. One continuous stereo engine
    // spans all notes, with an explicit dry route for gaps and bypassed regions.
    int64_t start=std::max<int64_t>(0,first-pre*3);
    int64_t written=0;
    read(start,pre);dsp.seek(input,pre,1.f);
    dsp.setFormantSemitones(opt.formants,opt.preserve);
    for(int64_t at=start;at<last+post;at+=block){
        int n=int(std::min<int64_t>(block,last+post-at));
        read(at+pre,n);
        double t=double(at+n/2)/sr;
        auto v=pitch.at(std::min(t,map.duration-1./sr));
        dsp.setTransposeSemitones(v.shift);
        auto& dot=pitch.dots[clamp(int(t*pitchRate),0,int(pitch.dots.size())-1)];
        dsp.setFormantBase((dot.pitch>0?440.f*std::exp2((dot.pitch-69.f)/12):160.f)/sr);
        dsp.process(input,n,output,n);
        int used=0;
        for(int j=0;j<n;++j){
            int64_t pos=at-post+j;
            if(pos<first||pos>=last)continue;
            Frame a=sample(pos),b{finite(x[j]),finite(y[j])};
            auto value=pitch.at(double(pos)/sr);
            dry[used]=a;wet[used]=value.mix==0?a:a*(1-value.mix)+b*value.mix;
            ++used;
        }
        if(used){
            if(before)before({dry.data(),size_t(used)});
            dest({wet.data(),size_t(used)});written+=used;
        }
        progress(cb,float(double(at+n-start)/(last+post-start)));
    }
    if(written!=last-first)throw Error(tr("Ошибка длины обработанного клипа","Tuned clip length mismatch"));
}
}
Clip bakeTuning(const Clip& clip,const PitchStudy& pitch,const Paths& paths,const Path& folder,const Progress& cb){
    const auto& map=pitch.map;
    if(!map.src||map.notes.empty())throw Error(tr("Нет распознанных нот","No detected notes"));
    int rate=map.src->rate;
    auto count=frames(map.duration,rate);
    auto file=availableName(folder,clip.name+" - Tune",".wav");
    Writer w(file,{Format::Float32,rate,false},uint64_t(count));
    renderTune(pitch,0,count,[&](auto data){w.write(data);},{},[&](float v){progress(cb,.9f*v);});
    w.finish();
    Clip result=clip;
    try{
        result.src=Source::read(file,paths.cache,[&](float v){progress(cb,.9f+.1f*v);});
        result.tuning=make_shared<TuneMap>(map);
    }catch(...){std::error_code ec;fs::remove(file,ec);throw;}
    result.file=file;result.offset=0;result.speed=1;result.stream=0;result.reverse=false;
    result.duration=result.src->duration();result.warp.reset();result.constrain();return result;
}
TunePreview auditionTuning(const PitchStudy& pitch,Range window,const Paths& paths,const Progress& cb){
    auto& map=pitch.map;
    if(!map.src)throw Error(tr("Нет исходника","Source unavailable"));
    int sr=map.src->rate;
    auto n=frames(map.duration,sr);
    auto first=clamp<int64_t>(frames(window.start,sr),0,n);
    auto last=clamp<int64_t>(window.end>window.start?frames(window.end,sr):n,first,n);
    PCMStore a(paths.cache,sr),b(paths.cache,sr);
    renderTune(pitch,first,last,[&](auto data){b.append(data);},[&](auto data){a.append(data);},[&](float v){progress(cb,.9f*v);});
    auto before=a.finish([&](float v){progress(cb,.9f+.05f*v);});
    auto after=b.finish([&](float v){progress(cb,.95f+.05f*v);});
    return {before,after,double(first)/sr,double(last)/sr};
}
}
