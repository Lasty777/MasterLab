#include "editing.hpp"
#include "render.hpp"
#include <signalsmith-stretch/signalsmith-stretch.h>
#include <numeric>

namespace ml {
Rhythm detectRhythm(const Clip& c,const Progress& cb) {
    if(!c.src||c.midi)throw Error(tr("Выберите аудиоклип","Select an audio clip"));
    const auto& src=*c.src;
    const auto sr=src.rate;
    int64_t n=frames(c.duration,sr);
    int window=std::max(16,sr/200);
    vector<float> energy;
    float previous=0;
    for(int64_t start=0;start<n;start+=window) {
        double sum=0;
        for(int64_t i=start;i<std::min(n,start+window);++i){
            auto a=src[frames(c.sourceAt(double(i)/sr),sr)];
            float x=a.mid();double high=x-previous;previous=x;
            sum+=a.l*a.l+a.r*a.r+4*high*high;
        }
        energy.push_back(float(std::log1p(std::sqrt(sum/window)*40)));
        if(energy.size()%512==0)progress(cb,.65f*float(double(start)/n));
    }
    vector<float> onset(energy.size(),0);
    for(size_t i=3;i<energy.size();++i)
        onset[i]=std::max(0.f,energy[i]-.7f*energy[i-1]-.3f*energy[i-3]);
    Rhythm result;
    double average=0;int last=-100;
    for(int i=1;i+1<int(onset.size());++i){
        float v=onset[size_t(i)];
        if(v>std::max(.08,average*2.35)&&v>onset[i-1]&&v>=onset[i+1]&&i-last>11){
            result.hits.push_back(double(i)*window/sr);last=i;
        }
        average=.95*average+.05*v;
    }
    auto limit=int(std::min<size_t>(onset.size(),36000));
    if(limit>200) {
        double best=0,bpm=0;
        for(int lag=std::max(1,int(60.*sr/window/205));lag<60.*sr/window/65;++lag){
            double sum=0,a=1e-10,b=1e-10;
            for(int i=lag;i<limit;++i){
                sum+=onset[i]*onset[i-lag];a+=onset[i]*onset[i];b+=onset[i-lag]*onset[i-lag];
            }
            double tempo=60.*sr/(window*lag);
            double score=sum/std::sqrt(a*b);
            double ranked=score*(1-.12*std::abs(std::log2(tempo/120.)));
            if(ranked>best){best=ranked;result.confidence=score;bpm=tempo;}
        }
        if(result.confidence>.08)result.bpm=std::round(bpm*10)/10;
    }
    progress(cb,1.f);return result;
}
vector<Note> notesForHits(const Rhythm& pattern,const Timebase& timing,int key,double start){
    vector<Note> notes;
    for(auto time:pattern.hits)notes.push_back({timing.spanBeats(start,time),.125,key,100});
    return notes;
}
void trimSilence(Clip& clip,float threshold,double pad,const Timebase& bpm){
    if(!clip.src)return;
    const auto& src=*clip.src;
    auto first=frames(clip.offset,src.rate),end=std::min(src.count,frames(clip.offset+clip.duration*clip.speed,src.rate));
    auto lo=first,hi=end;
    float level=toGain(threshold);
    while(lo<hi&&src[lo].peak()<level)++lo;
    while(hi>lo&&src[hi-1].peak()<level)--hi;
    if(lo>=hi)throw Error(tr("Весь клип тише порога","All samples are below threshold"));
    auto a=std::max(0.,double(lo-first)/src.rate/clip.speed-pad);
    auto b=std::max(0.,double(end-hi)/src.rate/clip.speed-pad);
    if(clip.reverse)std::swap(a,b);
    auto sub=clip.section(clip.start+a,clip.end()-b,bpm);
    sub.id=clip.id;clip=std::move(sub);
}
void autoCrossfade(Track& t,double maxSeconds){
    t.sort();
    for(size_t i=1;i<t.clips.size();++i){
        auto& a=t.clips[i-1];auto& b=t.clips[i];
        if(a.sessionOnly||b.sessionOnly||a.midi||b.midi||a.end()<=b.start||b.end()<=a.end())continue;
        float len=float(std::min({a.duration,b.duration,a.end()-b.start,maxSeconds}));
        a.fade(false,len,Curve::EqualPower);b.fade(true,len,Curve::EqualPower);
    }
}
static Clip stretchAudio(const Clip& c,const Paths& paths,const Path& folder,double length,float transpose,bool formant,const WarpMap* warp,const Progress& cb) {
    if(!c.src||c.midi||length<.01||c.duration<.01)throw Error(tr("Нужен аудиоклип от 10 мс","Use an audio clip of at least 10 ms"));
    int sr=c.src->rate;
    double original=c.duration*c.speed;
    if(length/original<.125||length/original>8.)
        throw Error(tr("Коэффициент растяжения должен быть от 0,125 до 8","Stretch ratio must be between 0.125 and 8"));
    int64_t nIn=frames(original,sr),nOut=frames(length,sr);
    signalsmith::stretch::SignalsmithStretch<float> dsp(143);
    dsp.presetDefault(2,float(sr));dsp.setTransposeSemitones(transpose);
    if(formant){dsp.setFormantBase(180.f/sr);dsp.setFormantFactor(1.f,true);}
    int pre=dsp.inputLatency(),post=dsp.outputLatency();
    bool varying=warp&&(warp->rendered||!warp->markers.empty());
    int block=varying?512:2048;
    int maxIn=block*8+8;
    // Invert the pin map for every block. A single phase-vocoder spans
    // transitions so that a marker never forces the synthesis state to reset.
    auto map=[&](int64_t sample){
        if(!varying)return int64_t(std::llround(double(sample)*nIn/nOut));
        auto t=warp->sourceAtBeat(warp->beatAtFraction(double(sample)/nOut));
        return clamp<int64_t>(frames(t,sr),0,nIn);
    };
    if(warp){
        double start=0,beat=0;
        auto segment=[&](double stop,double last){
            auto clock=warp->localTime();
            const auto ratio=(clock.seconds(last)-clock.seconds(beat))/(stop-start);
            if(!std::isfinite(ratio)||ratio<.125-1e-8||ratio>8.+1e-8)
                throw Error(tr("Слишком близкие метки Warp. Для каждого участка нужен коэффициент от 0,125 до 8.",
                               "Warp markers are too close. Each segment needs a stretch ratio between 0.125 and 8."));
            start=stop;beat=last;
        };
        // Validate each tempo interval as well as every pin. The processing
        // loop below also bounds the local slope of a steep tempo ramp.
        size_t index=1;
        auto check=[&](double source,double q){
            if(warp->rendered){
                auto& parts=warp->rendered->parts;
                while(index<parts.size()&&parts[index].start<q-1.e-7){
                    double x=parts[index++].start;
                    if(x>beat+1.e-7)segment(warp->sourceAtBeat(x),x);
                }
            }
            segment(source,q);
        };
        for(auto point:warp->markers)check(point.source,point.beat);
        check(warp->duration,warp->beats);
    }
    int maxOut=std::max(post,block)+1;
    vector<float> a(std::max(pre,maxIn)),b(a.size()),l(maxOut),r(maxOut);
    std::array<float*,2> input{a.data(),b.data()},output{l.data(),r.data()};
    vector<Frame> buf(maxOut);
    auto first=frames(c.offset,sr);
    auto read=[&](int64_t start,int n){
        for(int i=0;i<n;++i){
            auto pos=start+i;
            auto sample=pos<nIn?(*c.src)[first+(c.reverse?nIn-pos-1:pos)]:Frame{};
            a[i]=sample.l;b[i]=sample.r;
        }
    };
    read(0,pre);dsp.seek(input,pre,float(double(map(std::min<int64_t>(nOut,block)))/std::min<int64_t>(nOut,block)));
    auto file=availableName(folder,c.name+" - Stretch",".wav");
    Writer w(file,{Format::Float32,sr,false},nOut);
    int64_t skipped=0,written=0;
    auto push=[&](int n){
        int count=0;
        for(int i=0;i<n;++i){
            if(skipped<post){++skipped;continue;}
            if(written>=nOut)break;
            buf[count++]={finite(l[i]),finite(r[i])};++written;
        }
        if(count)w.write({buf.data(),size_t(count)});
    };
    for(int64_t at=0;at<nOut;at+=block){
        int take=int(std::min<int64_t>(block,nOut-at));
        int64_t start=map(at),end=map(at+take);
        if(end<start||end-start>maxIn)throw Error(tr("Некорректная кривая Warp","Invalid warp segment"));
        read(pre+start,int(end-start));
        dsp.process(input,int(end-start),output,take);
        push(take);progress(cb,.87f*float(double(at+take)/nOut));
    }
    dsp.flush(output,post);push(post);
    if(written!=nOut)throw Error(tr("Длина после растяжения отличается от ожидаемой","Time stretch length mismatch"));
    w.finish();
    shared_ptr<Source> src;
    try{src=Source::read(file,paths.cache,[&](float v){progress(cb,.87f+.13f*v);});}
    catch(...){std::error_code ec;fs::remove(file,ec);throw;}
    auto result=c;result.warp.reset();result.tuning.reset();result.file=file;result.src=src;result.stream=0;result.speed=1;result.offset=0;
    result.duration=src->duration();result.reverse=false;result.constrain();
    return result;
}
Clip bakeStretch(const Clip& c,const Paths& paths,const Path& folder,double length,float transpose,bool formant,const Progress& cb){
    return stretchAudio(c,paths,folder,length,transpose,formant,nullptr,cb);
}
Clip applyWarp(const Clip& c,WarpMap map,const Timebase& timing,const Paths& paths,const Path& folder,const Progress& cb){
    auto local=timing.window(c.start,map.beats);
    map.tempo=local.bpm;map.rendered=local.tempoMap;
    if(!map.valid())throw Error(tr("Проверьте исходник и метки Warp","Check the source and warp markers"));
    auto original=originalAudio(c,map);
    auto result=stretchAudio(original,paths,folder,map.renderLength(),map.transpose,map.formant,&map,cb);
    const auto ratio=result.duration/std::max(.000001,c.duration);
    result.fadeIn=float(c.fadeIn*ratio);result.fadeOut=float(c.fadeOut*ratio);
    result.warp=make_shared<WarpMap>(std::move(map));
    result.constrain();
    return result;
}
}
