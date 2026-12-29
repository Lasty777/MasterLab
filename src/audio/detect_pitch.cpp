#include "tuning.hpp"
#include <signalsmith-linear/fft.h>

namespace ml {
namespace {
// 56 ms centred window with a 10 ms hop. Zero padding leaves enough
// room for all linear (non-circular) autocorrelation lags above 35 Hz.
struct Detector {
    static constexpr int fs=12000,hop=fs/pitchRate,width=672,n=1024,maxLag=345;
    static_assert(n>=width+maxLag);
    std::array<Frame,width> buffer{};
    std::array<float,n> raw{},correlation{};
    std::array<std::complex<float>,n/2> power{};
    std::array<double,width+1> sums{};
    std::array<float,maxLag+1> difference{},norm{};
    signalsmith::linear::RealFFT<float> fft{n};
    const TuneMap& map;
    SincTable sinc;
    int64_t head{-width/2+hop/2};
    Detector(const TuneMap& data):map(data),sinc(data.speed*data.src->rate/fs){}
    Frame sample(int64_t at)const{
        auto t=at/double(fs);
        if(t<0||t>=map.duration)return {};
        double frame=(map.offset+map.speed*(map.reverse?map.duration-t:t))*map.src->rate-(map.reverse?1:0);
        return sinc.read(*map.src,frame);
    }
    PitchDot point(int i){
        int filled=0;
        if(i){
            std::move(buffer.begin()+hop,buffer.end(),buffer.begin());
            filled=width-hop;
        }
        for(;filled<width;++filled)buffer[filled]=sample(head++);
        int ch=map.opt.channel;
        if(!ch){
            double l=0,r=0,m=0;
            for(auto p:buffer){l+=p.l*p.l;r+=p.r*p.r;m+=p.mid()*p.mid();}
            if(m<.13*std::max(l,r))ch=l>=r?1:2;
        }
        double mean=0;
        for(int j=0;j<width;++j){
            auto p=buffer[j];
            raw[j]=ch==1?p.l:ch==2?p.r:ch==3?p.side():p.mid();
            mean+=raw[j];
        }
        mean/=width;
        for(int j=0;j<width;++j){
            raw[j]-=float(mean);
            sums[j+1]=sums[j]+double(raw[j])*raw[j];
        }
        PitchDot out;
        constexpr int middle=(width-hop)/2;
        auto inner=std::max(0.,sums[middle+hop]-sums[middle]);
        out.level=toDb(float(std::sqrt(inner/hop)));
        if(out.level<-96||!std::isfinite(out.level))return out;
        std::fill(raw.begin()+width,raw.end(),0.f);
        fft.fft(raw.data(),power.data());
        auto dc=power[0];
        power[0]={dc.real()*dc.real(),dc.imag()*dc.imag()};
        for(size_t j=1;j<power.size();++j)power[j]={std::norm(power[j]),0};
        fft.ifft(power.data(),correlation.data());
        // YIN cumulative mean normalized squared difference. Normalize
        // variable overlap before accumulating, keeping the edges untapered.
        double total=0;
        for(int t=1;t<=maxLag;++t){
            auto d=std::max(0.,sums[width-t]+sums[width]-sums[t]-2.*correlation[t]/n)/(width-t);
            difference[t]=float(d);total+=d;
            norm[t]=float(t*d/std::max(total,1.e-24));
        }
        const int range=clamp(map.opt.range,0,3);
        constexpr int low[]={35,70,35,150},high[]={1500,850,360,1800};
        int first=int(std::floor(double(fs)/high[range])),last=std::min(maxLag-1,(fs+low[range]-1)/low[range]);
        static const auto fractional=[] {
            std::array<std::array<float,17>,9> kernel{};
            for(int p=0;p<9;++p){
                for(int k=-8;k<=8;++k){
                    auto z=pi*(k-(p-4)*.125);
                    kernel[p][k+8]=float((std::abs(z)<1.e-10?1.:std::sin(z)/z)*(.42+.5*std::cos(z/8)+.08*std::cos(z/4)));
                }
            }
            return kernel;
        }();
        int best=0;
        float score=1;
        for(int j=first;j<=last;++j){
            if(norm[j]>norm[j-1]||norm[j]>=norm[j+1])continue;
            // Compare interpolated minima. At short periods a remote exact
            // integer multiple would otherwise beat the first true period.
            float bend=norm[j-1]+norm[j+1]-2*norm[j];
            float slope=norm[j-1]-norm[j+1];
            float value=std::max(0.f,norm[j]-.125f*slope*slope/std::max(bend,1.e-10f));
            if(j<32&&value<.4f&&difference[j]>0){
                float bestRaw=difference[j];
                for(auto& kernel:fractional){
                    float raw=0;
                    for(int k=-8;k<=8;++k)raw+=kernel[k+8]*difference[std::abs(j+k)];
                    bestRaw=std::min(bestRaw,raw);
                }
                value=std::max(0.f,bestRaw*norm[j]/difference[j]);
            }
            if(value>=score||(best&&score<.18f&&(score<.052f||value>.35f*score||j>3.1f*best)))continue;
            best=j;score=value;
        }
        if(!best||score>.62f)return out;
        out.confidence=clamp(1.f-score,0.f,1.f);
        auto refine=[&](int t){
            double a=difference[t-1],b=difference[t],c=difference[t+1];
            auto delta=.5*(a-c)/std::max(1.e-24,a+c-2*b);
            return t+clamp(delta,-.5,.5);
        };
        double lag=refine(best);
        // Refining a period multiple reduces bias at the short high-note lags.
        int k=std::min(6,int(136./lag));
        if(k>=2){
            int near=int(std::round(lag*k));
            while(near>2&&difference[near-1]<difference[near]&&near>lag*k-1.6)--near;
            while(near<maxLag-1&&difference[near+1]<difference[near]&&near<lag*k+1.6)++near;
            double alt=refine(near)/k;
            if(std::abs(alt-lag)<lag*.025&&norm[near]<norm[best]+.065f)lag=alt;
        }
        auto freq=double(fs)/lag;
        if(freq<low[range]*.98||freq>high[range]*1.02)return out;
        out.pitch=float(69+12*std::log2(freq/440.));
        return out;
    }
};
TuneNote measure(const vector<PitchDot>& dots,const TuneOptions& opt,int first,int last){
    TuneNote note{first,last};
    vector<float> pitches;
    double quality=0,level=0;
    for(int i=first;i<last;++i){
        auto& dot=dots[i];
        if(dot.pitch<=0||dot.confidence*100<opt.certainty||dot.level<opt.gate)continue;
        pitches.push_back(dot.pitch);
        quality+=dot.confidence;level+=dot.level;
    }
    if(!pitches.empty()){
        auto middle=pitches.begin()+pitches.size()/2;
        std::nth_element(pitches.begin(),middle,pitches.end());
        float median=*middle;
        double mean=0,sum=0;
        for(float p:pitches){
            double w=1./(1.+std::pow((p-median)*2.,2));
            mean+=p*w;sum+=w;
        }
        note.center=float(mean/sum);
        note.target=opt.nearest(note.center);
        note.level=float(level/pitches.size());
        note.confidence=float(quality/pitches.size());
    }
    return note;
}
}
PitchStudy studyPitch(const Clip& c,TuneOptions options,bool reopen,const Progress& cb){
    if(c.midi||!c.src||c.duration<.04)
        throw Error(tr("Нужен аудиоклип длиной не менее 40 мс","Choose an audio clip at least 40 ms long"));
    PitchStudy result;
    auto& map=result.map;
    bool saved=reopen&&c.tuning&&c.tuning->fits(c);
    if(saved){
        map=*c.tuning;
        if(!map.src)throw Error(tr("Не найден исходник коррекции высоты","Original audio for pitch correction is missing"));
    }else{
        map={c.src,c.file,c.stream,c.offset,c.duration,c.speed,c.reverse,options,{}};
    }
    map.opt.constrain();
    if(!map.valid())throw Error(tr("Проверьте длину и настройки клипа","Check clip duration and pitch settings"));
    auto detector=std::make_unique<Detector>(map);
    int n=int(std::ceil(map.duration*pitchRate-1.e-8));
    result.dots.resize(n);
    for(int i=0;i<n;++i){
        result.dots[i]=detector->point(i);
        if(!(i%32))progress(cb,.93f*i/n);
    }
    if(saved)result.correct();
    else result.detect();
    progress(cb,1.f);
    return result;
}
void PitchStudy::detect(){
    auto& opt=map.opt;
    opt.constrain();map.notes.clear();
    int n=int(dots.size());
    vector<float> pitch(n);
    for(int i=0;i<n;++i){
        auto& d=dots[i];
        if(d.confidence*100>=opt.certainty&&d.level>=opt.gate)pitch[i]=d.pitch;
    }
    // Repair isolated glitches without blurring sustained glides, breaths
    // or consonants. Only bridge short gaps bounded by the same pitch.
    for(int i=1;i+1<n;++i){
        float a=pitch[i-1],b=pitch[i+1];
        if(a>0&&b>0&&std::abs(a-b)<.55f&&std::abs(pitch[i]-a)>1.2f)pitch[i]=(a+b)*.5f;
        if(a>0&&pitch[i]==0){
            int j=i;while(j<n&&pitch[j]==0&&j<i+3)++j;
            if(j<n&&pitch[j]>0&&std::abs(a-pitch[j])<.6f)
                for(int k=i;k<j;++k)pitch[k]=std::lerp(a,pitch[j],float(k-i+1)/(j-i+1));
        }
    }
    int start=-1;
    int length=std::max(3,int(std::round(opt.minimum*.1f)));
    auto close=[&](int end){
        if(start>=0&&end-start>=length){
            auto note=measure(dots,opt,start,end);
            if(note.center>0)map.notes.push_back(note);
        }
        start=-1;
    };
    float anchor=0;
    for(int i=0;i<n;++i){
        if(pitch[i]<=0){close(i);continue;}
        if(start<0){start=i;anchor=pitch[i];continue;}
        bool change=false;
        if(std::abs(pitch[i]-anchor)>.65f){
            int count=1;double mean=pitch[i];
            while(count<5&&i+count<n&&pitch[i+count]>0){mean+=pitch[i+count];++count;}
            change=(count>=3&&std::abs(mean/count-anchor)>.74)||std::abs(pitch[i]-anchor)>3.5f;
        }
        if(!change&&i-start>length&&i+2<n&&pitch[i+1]>0&&pitch[i+2]>0){
            // A single 10 ms RMS minimum can be part of a low bass cycle.
            // Require a sustained valley with activity on both sides.
            float floor=std::max(dots[i-1].level,dots[i-2].level);
            auto attack=std::min(dots[i+1].level,dots[i+2].level);
            auto before=std::min(dots[i-4].level,dots[i-3].level);
            change=attack-floor>11&&before-floor>8;
        }
        if(change){close(i);start=i;anchor=pitch[i];}
        else anchor=std::lerp(anchor,pitch[i],i-start<=5?.27f:.065f);
    }
    close(n);
    correct();
}
bool PitchStudy::split(int index,double seconds){
    auto& notes=map.notes;
    if(index<0||index>=int(notes.size()))return false;
    auto old=notes[index];
    auto k=int(std::round(seconds*pitchRate));
    if(k-old.first<3||old.last-k<3)return false;
    auto a=measure(dots,map.opt,old.first,k),b=measure(dots,map.opt,k,old.last);
    if(a.center==0||b.center==0)return false;
    if(old.manual){a.manual=b.manual=true;a.target=b.target=old.target;}
    a.bypass=b.bypass=old.bypass;
    notes[index]=a;notes.insert(notes.begin()+index+1,b);
    correct();return true;
}
bool PitchStudy::join(int index){
    auto& notes=map.notes;
    if(index<0||index+1>=int(notes.size()))return false;
    auto old=notes[index];
    auto a=measure(dots,map.opt,old.first,notes[index+1].last);
    if(a.center<=0)return false;
    if(old.manual){a.manual=true;a.target=old.target;}
    a.bypass=old.bypass;
    notes[index]=a;notes.erase(notes.begin()+index+1);
    correct();return true;
}
}
