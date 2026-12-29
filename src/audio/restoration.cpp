#include "restoration.hpp"
#include <signalsmith-linear/fft.h>

namespace ml {
namespace {
using Z=std::complex<float>;
float ease(float x){x=clamp(x,0.f,1.f);return x*x*(3-2*x);}
Frame projectChannel(Frame x,RepairChannel channel){
    switch(channel){
        case RepairChannel::Left:return {x.l,0};
        case RepairChannel::Right:return {0,x.r};
        case RepairChannel::Mid:return {x.mid(),x.mid()};
        case RepairChannel::Side:return {x.side(),-x.side()};
        default:return x;
    }
}
struct Input {
    const Clip& clip;
    int rate{};
    int64_t total{};
    double origin{},step{};
    std::unique_ptr<SincTable> sinc;
    explicit Input(const Clip& c):clip(c){
        if(!c.src||c.midi||c.duration<=0)throw Error(tr("Выберите аудиоклип","Select an audio clip"));
        rate=clamp(c.src->rate,8000,192000);
        total=frames(c.duration,rate);origin=c.sourceAt(0)*c.src->rate;
        step=c.speed*c.src->rate/rate;
        if(std::abs(step-1)>1.e-9)sinc=std::make_unique<SincTable>(step);
        if(c.reverse)step=-step;
        if(total<1)throw Error(tr("Пустой клип","Empty clip"));
    }
    Frame operator[](int64_t k)const {
        if(k<0||k>=total)return {};
        double pos=origin+k*step;
        return sinc?sinc->read(*clip.src,pos):(*clip.src)[std::llround(pos)];
    }
    void constrain(RepairOptions& o)const {
        o.start=clamp(finite(o.start),0.,clip.duration);
        o.end=o.end>o.start?std::min(finite(o.end),clip.duration):clip.duration;
        if(frames(o.end,rate)<=frames(o.start,rate))throw Error(tr("Выделите фрагмент","Select a region"));
        o.low=clamp(finite(o.low),0.f,.5f*rate-1);
        o.high=clamp(o.high>o.low?o.high:.5f*rate,o.low+1,.5f*rate);
        o.feather=clamp(finite(o.feather),0.f,50.f);o.fadeMs=clamp(finite(o.fadeMs),0.f,500.f);
        o.amount=clamp(finite(o.amount),0.f,1.f);o.gain=clamp(finite(o.gain),-96.f,18.f);
        o.sensitivity=clamp(finite(o.sensitivity),0.f,24.f);o.limit=clamp(finite(o.limit),0.f,60.f);
        o.mains=clamp(finite(o.mains),40.f,400.f);o.harmonics=clamp(o.harmonics,1,16);
        o.bandwidth=clamp(finite(o.bandwidth),.5f,20.f);o.clipDb=clamp(finite(o.clipDb),-24.f,0.f);
        if(o.fft!=1024&&o.fft!=2048&&o.fft!=4096&&o.fft!=8192&&o.fft!=16384)o.fft=4096;
    }
};
// Packing left + i*right into one FFT keeps stereo masks linked. Equal weights
// for conjugate bins preserve both channels' phase and the unselected channel.
struct WindowFFT {
    int n,bins;
    vector<float> window,power;
    vector<Z> work,freq;
    signalsmith::linear::Pow2FFT<float> fft;
    explicit WindowFFT(int size):n(size),bins(n/2+1),window(n),power(bins),work(n),freq(n),fft(n){
        for(int i=0;i<n;++i)window[i]=float(.5-.5*std::cos(2*pi*i/n));
    }
    void measure(const Input& input,int64_t first,RepairChannel channel,int64_t left=0,int64_t right=INT64_MAX){
        for(int i=0;i<n;++i){
            auto pos=first+i;
            auto x=projectChannel(input[clamp(pos,left,right-1)],channel)*window[i];
            work[i]={x.l,x.r};
        }
        fft.fft(work.data(),freq.data());
        float scale=4.f/(float(n)*n);
        for(int k=0;k<bins;++k)power[k]=(std::norm(freq[k])+std::norm(freq[(n-k)%n]))*scale;
    }
};
float spectralWeight(const RepairOptions& o,float frequency){
    float width=(o.high-o.low)*.01f*o.feather;
    float low=std::min(width,o.low*.2f),high=std::min(width,o.high*.2f);
    if(frequency<o.low)return low>0?ease(1+(frequency-o.low)/low):0;
    if(frequency>o.high)return high>0?ease(1+(o.high-frequency)/high):0;
    return 1;
}
struct RangeProcessor {
    const Input& input;
    RepairOptions o;
    int rate;
    int64_t from,to,begin,end,fade;
    Sink sink;
    Progress progressFn;
    RangeProcessor(const Input& reader,RepairOptions opt,int64_t a,int64_t b,Sink dest,Progress cb)
        :input(reader),o(std::move(opt)),rate(reader.rate),from(a),to(b),begin(frames(o.start,rate)),end(frames(o.end,rate)),
         fade(std::min<int64_t>(frames(o.fadeMs*.001,rate),(end-begin)/2)),sink(std::move(dest)),progressFn(std::move(cb)){}
    void send(int64_t start,const vector<Frame>& data,size_t n){
        if(start>=to||start+int64_t(n)<=from)return;
        auto left=std::max<int64_t>(start,from),right=std::min<int64_t>(start+int64_t(n),to);
        sink({data.data()+(left-start),size_t(right-left)});
        progress(progressFn,float(double(right-from)/(to-from)));
    }
    Frame combine(int64_t index,Frame x,Frame delta)const{
        if(index<begin||index>=end)return x;
        float gain=o.amount;
        if(fade&&begin>0&&index<begin+fade)gain*=ease(float(index-begin)/fade);
        if(fade&&end<input.total&&index>end-fade)gain*=ease(float(end-index)/fade);
        return x+projectChannel(delta,o.channel)*gain;
    }
    void spectral(){
        bool noise=o.kind==RepairKind::Noise;
        if(noise&&(!o.learned()||o.profile->rate!=rate||o.profile->energy.size()!=size_t(o.fft/2+1)))
            throw Error(tr("Измерьте образец шума в этом канале","Learn a noise profile for this channel first"));
        int n=o.fft,hop=n/4;
        WindowFFT fft(n);
        vector<float> mask(fft.bins),smoothed(fft.bins),target(fft.bins);
        for(int k=0;k<fft.bins;++k)mask[k]=spectralWeight(o,float(k)*rate/n);
        vector<Frame> sum(n),result(hop);
        float mul=toGain(o.gain)-1,ratio=std::pow(10.f,o.sensitivity*.1f),floor=toGain(-o.limit);
        bool primed=false;
        for(int64_t start=from/hop*hop-3*hop;start<to;start+=hop){
            if(start<end&&start+n>begin){
                fft.measure(input,start,o.channel,0,input.total);
                if(noise){
                    for(int k=0;k<fft.bins;++k){
                        float noisePower=o.profile->energy[k]*ratio;
                        float level=fft.power[k]/(noisePower+1.e-22f);
                        target[k]=noisePower<1.e-20f?1:floor+(1-floor)*ease((level-.65f)/3.2f);
                    }
                    // Gentle smoothing across neighbouring bins and asymmetric
                    // attack/release reduce isolated musical-noise artifacts.
                    for(int k=0;k<fft.bins;++k){
                        float aim=.25f*(target[std::max(0,k-1)]+2*target[k]+target[std::min(fft.bins-1,k+1)]);
                        // Preserve high-SNR partials and their immediate Hann lobes.
                        if(fft.power[k]>o.profile->energy[k]*ratio*8)aim=1;
                        smoothed[k]=primed?std::lerp(smoothed[k],aim,aim>smoothed[k]?.88f:.42f):aim;
                    }
                    primed=true;
                }
                for(int k=0;k<n;++k){
                    auto bin=std::min(k,n-k);
                    fft.freq[k]*=mask[bin]*(noise?smoothed[bin]-1:mul);
                }
                fft.fft.ifft(fft.freq.data(),fft.work.data());
                // Periodic Hann at 75% overlap has a squared-window sum of 3/2.
                for(int k=0;k<n;++k){
                    Z z=fft.work[k]*(fft.window[k]*(2.f/(3*n)));
                    sum[k]+={z.real(),z.imag()};
                }
            }
            if(start+hop>from){
                for(int i=0;i<hop;++i)result[i]=combine(start+i,input[start+i],sum[i]);
                send(start,result,hop);
            }
            std::move(sum.begin()+hop,sum.end(),sum.begin());
            std::fill(sum.end()-hop,sum.end(),Frame{});
        }
    }
    struct Notch {
        double b0{},b1{},a1{},a2{};
        struct State {
            double z1{},z2{};
            float process(float x,const Notch& f){
                double y=x*f.b0+z1;
                z1=f.b1*x-f.a1*y+z2;z2=f.b0*x-f.a2*y;
                return float(y);
            }
        } left,right;
        Notch(double hz,double width,double rate){
            auto wt=2*pi*hz/rate;
            double alpha=std::sin(wt)*width/(2*hz);
            b0=1/(1+alpha);a1=b1=-2*std::cos(wt)*b0;a2=(1-alpha)*b0;
        }
        Frame process(Frame x){return {left.process(x.l,*this),right.process(x.r,*this)};}
    };
    void direct(){
        vector<Notch> filters;
        Frame bias{};
        int64_t start=from;
        if(o.kind==RepairKind::DC){
            double l=0,r=0;
            for(int64_t i=begin;i<end;++i){
                auto x=input[i];l+=x.l;r+=x.r;
                if((i&65535)==0)progress(progressFn,0);
            }
            bias={float(l/(end-begin)),float(r/(end-begin))};
        }else if(o.kind==RepairKind::Hum){
            for(int k=1;k<=o.harmonics&&o.mains*k<rate*.49;++k)filters.emplace_back(o.mains*k,o.bandwidth,rate);
            start=std::max<int64_t>(0,from-int64_t(rate)*3);
        }
        constexpr int block=4096;
        vector<Frame> data(block);
        float ceiling=toGain(o.clipDb);
        double trigger=std::pow(10.,(27-o.sensitivity)*.05);
        struct RepairRun {
            int64_t first{-1},stop{-1};float a{},b{},u{},v{};
            float value(int64_t i)const{
                float t=float(i-first+1)/(stop-first+1),s=1-t;
                return a*s*s*(1+2*t)+b*t*t*(1+2*s)+t*s*(u*s-v*t);
            }
        } runs[2];
        for(int64_t pos=start;pos<to;pos+=block){
            int length=int(std::min<int64_t>(block,to-pos));
            for(int j=0;j<length;++j){
                int64_t i=pos+j;
                Frame x=input[i];
                auto y=projectChannel(x,o.channel);
                auto before=y;
                if(o.kind==RepairKind::DC)y=y-bias;
                else if(o.kind==RepairKind::Hum)for(auto& filter:filters)y=filter.process(y);
                else if(i>=begin&&i<end&&i>=9&&i+9<input.total){
                    auto repair=[&](float v,int channel){
                        auto point=[&](int64_t idx){
                            auto f=projectChannel(input[idx],o.channel);
                            return channel?f.r:f.l;
                        };
                        if(o.kind==RepairKind::Click){
                            auto diff=[&](int k){return std::abs(point(i+k)*2-point(i+k-1)-point(i+k+1));};
                            auto current=diff(0);
                            if(current<.001f||current<1.4f*std::max(diff(-1),diff(1)))return v;
                            float threshold=.0004f;
                            for(int k=3;k<=8;++k)threshold+=diff(-k)+diff(k);
                            if(current<threshold*trigger/12)return v;
                            float fixed=.5625f*(point(i-1)+point(i+1))-.0625f*(point(i-3)+point(i+3));
                            return fixed;
                        }
                        auto& run=runs[channel];
                        if(i<run.stop)return run.first>=0?run.value(i):v;
                        if(std::abs(v)<ceiling)return v;
                        int64_t end=i+1,maxLen=std::max(8,rate/200);
                        while(end<input.total&&end-i<=maxLen&&std::abs(point(end))>=ceiling)++end;
                        run.stop=end;run.first=-1;
                        if(end-i>maxLen||end+1>=input.total||std::abs(point(i-1))>=ceiling)return v;
                        run.first=i;run.a=point(i-1);run.b=point(end);
                        float n=float(end-i+1);
                        run.u=clamp((run.a-point(i-2))*n,-4*ceiling,4*ceiling);
                        run.v=clamp((point(end+1)-run.b)*n,-4*ceiling,4*ceiling);
                        return run.value(i);
                    };
                    y={repair(y.l,0),repair(y.r,1)};
                }
                data[j]=combine(i,x,y-before);
            }
            send(pos,data,length);
        }
    }
    void apply(){
        progress(progressFn,0);
        if(o.spectral())spectral();else direct();
        progress(progressFn,1);
    }
};
}
float SpectrumImage::frequency(float y)const{
    return std::exp2((1-clamp(y,0.f,1.f))*std::log2(1+high/28.f))*28-28;
}
float SpectrumImage::row(float frequency)const{
    return clamp(1-std::log2(1+std::max(frequency,0.f)/28.f)/std::log2(1+high/28.f),0.f,1.f);
}
SpectrumImage analyzeSpectrum(const Clip& c,double start,double end,RepairChannel channel,int w,int h,const Progress& cb){
    Input input(c);
    start=clamp(start,0.,std::max(0.,c.duration-1./input.rate));
    end=clamp(end>start?end:c.duration,start+1./input.rate,std::max(start+1./input.rate,c.duration));
    w=clamp(w,8,4096);h=clamp(h,16,1024);
    SpectrumImage result{start,end,float(input.rate)*.5f,w,h,vector<float>(w*h)};
    int n=input.rate>=88200?16384:input.rate>=32000?8192:4096;
    WindowFFT bass(n),air(n/4);
    struct Bins {
        int lo,hi;
        float position;
        float read(const WindowFFT& fft)const{
            auto bin=std::min(int(position),fft.bins-2);
            float e=std::lerp(fft.power[bin],fft.power[bin+1],position-bin);
            if(hi>lo)for(int b=lo;b<=hi;++b)e=std::max(e,fft.power[b]);
            return e;
        }
    };
    struct Row { Bins bass,air;float blend; };
    vector<Row> rows;
    for(int y=0;y<h;++y){
        auto f=result.frequency(float(y+.5f)/h);
        auto bins=[&](const WindowFFT& fft){
            float scale=float(fft.n)/input.rate;
            auto idx=[&](int pixel){
                return clamp(int(std::lround(scale*result.frequency(float(pixel)/h))),0,fft.bins-1);
            };
            return Bins{idx(y+1),idx(y),clamp(scale*f,0.f,float(fft.bins-1))};
        };
        rows.push_back({bins(bass),bins(air),ease((f-710.f)/1220.f)});
    }
    for(int x=0;x<w;++x){
        auto center=frames(std::lerp(start,end,(x+.5)/w),input.rate);
        bass.measure(input,center-bass.n/2,channel,0,input.total);air.measure(input,center-air.n/2,channel,0,input.total);
        for(int y=0;y<h;++y){
            auto& row=rows[y];
            float e=std::lerp(row.blend<1?row.bass.read(bass):0.f,row.blend>0?row.air.read(air):0.f,row.blend);
            result.db[y*w+x]=10*std::log10(std::max(1.e-14f,e));
        }
        if((x&15)==0)progress(cb,float(x)/w);
    }
    progress(cb,1);
    return result;
}
shared_ptr<const NoisePrint> learnNoise(const Clip& c,RepairOptions opt,const Progress& cb){
    Input input(c);input.constrain(opt);
    int64_t start=frames(opt.start,input.rate),end=frames(opt.end,input.rate);
    if(end-start<opt.fft)throw Error(fmt(tr("Выделите фрагмент шума длиной хотя бы %d мс","Select at least %d ms of noise"),
                                       int(std::ceil(1000.*opt.fft/input.rate))));
    auto profile=make_shared<NoisePrint>();
    profile->start=opt.start;profile->end=opt.end;profile->rate=input.rate;profile->fft=opt.fft;profile->channel=opt.channel;
    WindowFFT fft(opt.fft);
    profile->energy.resize(fft.bins);
    int count=int(std::min<int64_t>(512,1+(end-start-fft.n)/(fft.n/4)));
    for(int i=0;i<count;++i){
        auto pos=start+(end-start-fft.n)*i/std::max(1,count-1);
        fft.measure(input,pos,opt.channel,start,end);
        for(int j=0;j<fft.bins;++j)profile->energy[j]+=fft.power[j]/count;
        if(!(i%8))progress(cb,float(i)/count);
    }
    progress(cb,1);
    return profile;
}
Clip restoreAudio(const Clip& c,RepairOptions o,const Paths& paths,const Path& folder,const Progress& cb){
    Input input(c);input.constrain(o);
    if(input.total>536870900)throw Error(tr("Разделите клип на части короче 4 ГБ WAV Float","Split the clip into sections under 4 GB of float WAV audio"));
    auto name=availableName(folder,c.name+" - Repair",".wav");
    TemporaryFile work(name);
    Writer writer(work.name,{Format::Float32,input.rate,false},uint64_t(input.total));
    RangeProcessor processing(input,o,0,input.total,[&](auto x){writer.write(x);},[&](float v){progress(cb,v*.78f);});
    processing.apply();writer.finish();
    auto src=Source::read(work.name,paths.cache,[&](float v){progress(cb,.78f+.22f*v);});
    Clip result=c;result.warp.reset();result.tuning.reset();result.src=std::move(src);result.file=name;result.stream=0;
    result.speed=1;result.offset=0;result.reverse=false;result.duration=result.src->duration();
    result.constrain();
    progress(cb,1);work.name.clear();
    return result;
}
RepairPreview previewRepair(const Clip& c,RepairOptions o,const Progress& cb){
    Input input(c);input.constrain(o);
    int64_t start=std::max<int64_t>(0,frames(o.start-.32,input.rate));
    int64_t end=std::min<int64_t>({input.total,frames(o.end+.32,input.rate),start+int64_t(input.rate)*15});
    vector<Frame> before,after;before.reserve(end-start);after.reserve(end-start);
    for(auto i=start;i<end;++i)before.push_back(input[i]);
    RangeProcessor processing(input,o,start,end,[&](auto x){after.insert(after.end(),x.begin(),x.end());},cb);
    processing.apply();
    return {Source::fromPCM(std::move(before),input.rate),Source::fromPCM(std::move(after),input.rate),
            double(start)/input.rate,double(end)/input.rate};
}
}