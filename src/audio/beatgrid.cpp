#include "automix.hpp"
#include <numeric>

namespace ml {
namespace {
struct Reader {
    const Source& src;
    double first,step;
    explicit Reader(const Clip& c):src(*c.src),first(c.sourceAt(0)*src.rate),step(c.reverse?-c.speed:c.speed){}
    Frame sample(int64_t i)const{
        double at=first+i*step;
        int64_t k=int64_t(std::floor(at));
        float w=float(at-k);
        Frame a=src[k];return w>0?a+(src[k+1]-a)*w:a;
    }
};

// Three-band log-energy novelty. Use both channels rather than a mid signal
// so a stereo phase difference cannot hide transients from the beat tracker.
struct Pulse {
    Frame low{},mid{};
    float a,b;
    float last[3]{},floor[3]{},bass{};
    double lowPower{},highPower{};
    explicit Pulse(int rate){
        a=float(1-std::exp(-2*pi*160/rate));
        b=float(1-std::exp(-2*pi*2800/rate));
    }
    float add(std::span<const Frame> data){
        float squares[3]{};
        auto energy=[](Frame y){return y.l*y.l+y.r*y.r;};
        for(auto x:data){
            low+=(x-low)*a;mid+=(x-mid)*b;
            squares[0]+=energy(low);
            squares[1]+=energy(mid-low);
            squares[2]+=energy(x-mid);
        }
        lowPower+=squares[0];highPower+=squares[2];
        float result=0;
        for(int i=0;i<3;++i){
            float e=std::log1p(std::sqrt(squares[i]/data.size())*90);
            float onset=std::max(0.f,e-last[i]);
            floor[i]+=(onset-floor[i])*.05f;
            float peak=std::max(0.f,onset-floor[i]*1.6f);
            if(!i)bass=peak;
            result+=peak*(i==0?1.32f:i==1?1.f:.74f);
            last[i]=e;
        }
        return result;
    }
};
void beatGrid(DJDeck& deck,vector<float>& env,double hop,const Progress& cb){
    int n=int(env.size());
    if(n<200||deck.hits.size()<4)return;
    const int first=std::max(1,int(.292/hop)),last=int(std::ceil(.946/hop));
    vector<float> corr(last*4+10,0);
    // Limit correlation work while retaining distant parts of long tracks.
    int blocks=clamp(n/16000,1,6),width=std::min(n/blocks,5600);
    if(n<22000){blocks=1;width=n;}
    double denom=1e-10;
    for(int k=0;k<blocks;++k){
        int offset=blocks==1?0:(n-width)*k/(blocks-1);
        for(int i=offset;i<offset+width;++i)denom+=double(env[i])*env[i];
        for(int lag=first-2;lag<int(corr.size());++lag){
            float dot=0;
            for(int i=offset+lag;i<offset+width;++i)dot+=env[i]*env[i-lag];
            corr[lag]+=dot;
        }
        progress(cb,.65f*(k+1)/blocks);
    }
    for(auto& q:corr)q=float(q/denom);
    auto ac=[&](double d){
        int i=int(d);float x=float(d-i);
        return std::lerp(corr[i],corr[i+1],x);
    };
    double period=0,best=0,coherence=0;
    for(double lag=first;lag<=last;lag+=.125){
        double bpm=60./(lag*hop);
        double value=.5*ac(lag)+.22*ac(2*lag)+.1*ac(3*lag)+.18*ac(4*lag);
        double score=value*(1-.18*std::abs(std::log2(bpm/122)));
        if(score>best){best=score;period=lag*hop;coherence=value;}
    }
    if(!period||coherence<.038)return;
    // Refine from pairs separated by many beats. This removes integer-hop
    // BPM quantisation without assuming that every hit is a quarter note.
    auto& hits=deck.hits;
    for(int pass=0;pass<3;++pass){
        double total=0,weighted=0;
        size_t stride=std::max<size_t>(1,hits.size()/3800);
        int distance=pass==0?8:pass==1?24:56;
        for(size_t i=0;i+1<hits.size();i+=stride){
            auto& x=hits[i];
            for(size_t j=i+1;j<hits.size();++j){
                const auto& y=hits[j];double dt=y.t-x.t;
                if(dt>period*(distance+.25))break;
                int steps=int(std::round(dt/period));if(steps<2)continue;
                double diff=std::abs(dt-steps*period);
                double tolerance=pass==0?.045:.025;
                if(diff>tolerance)continue;
                double w=x.weight*y.weight*steps*(1-diff/tolerance);
                total+=w;weighted+=w*dt/steps;
            }
        }
        if(total>0)period=weighted/total;
        progress(cb,.7f+.07f*pass);
    }
    // Phase correlation folded onto one beat, then test the four possible
    // downbeats. Accent strength, bass and the first onset resolve ties.
    constexpr int bins=128;
    std::array<double,bins> phase{};
    for(auto& h:hits){
        int center=int(std::round(std::fmod(h.t,period)*bins/period));
        for(int j=-10;j<=10;++j)phase[(center+j+bins)%bins]+=(11-std::abs(j))*(h.weight+.8*h.bass);
    }
    auto pos=std::max_element(phase.begin(),phase.end());
    double anchor=(pos-phase.begin())*period/bins;
    for(int pass=0;pass<3;++pass){
        double w=0,t=0,y=0,tt=0,ty=0;
        for(auto& h:hits){
            double k=std::round((h.t-anchor)/period);
            double diff=h.t-anchor-k*period;
            if(std::abs(diff)>.057)continue;
            double m=(h.weight+.8*h.bass)*(1-std::abs(diff)/.057);
            t+=m*k;y+=m*h.t;tt+=m*k*k;ty+=m*k*h.t;w+=m;
        }
        if(w*tt-t*t<=0)break;
        double step=(w*ty-t*y)/(w*tt-t*t);
        if(step<.285||step>1.||std::abs(step-period)>.002)break;
        period=step;anchor=(y-step*t)/w;
    }
    std::array<double,4> accent{};
    double certainty=0,energy=1e-9;int matched=0,firstAccent=-1;
    for(auto& h:hits){
        auto index=int(std::round((h.t-anchor)/period));
        double dist=std::abs(h.t-anchor-index*period);
        double weight=h.weight+h.bass;
        energy+=weight;
        if(dist>std::min(.058,period*.14))continue;
        int which=(index%4+4)%4;
        if(firstAccent<0)firstAccent=which;
        accent[which]+=weight+h.bass;
        certainty+=weight*(1-dist/.08);++matched;
    }
    if(firstAccent>=0)accent[firstAccent]+=certainty*.008;
    int offset=int(std::max_element(accent.begin(),accent.end())-accent.begin());
    anchor+=offset*period;
    double tempo=60./period;
    if(std::abs(tempo-std::round(tempo))<.035)tempo=std::round(tempo);
    if(matched<4||tempo<60||tempo>212)return;
    deck.detected=deck.bpm=float(std::round(tempo*100)/100);
    deck.anchor=anchor;
    deck.confidence=float(clamp((.55*std::min(1.,coherence*1.65)+.45*std::min(1.,certainty/energy*1.9))*std::min(1.,matched/12.),0.,1.));
    progress(cb,1.f);
}
void keyEstimate(DJDeck& deck,const Reader& reader,int rate,const Progress& cb){
    int factor=std::max(1,rate/11025);
    std::array<double,12> chroma{};
    Spectrum fft;
    std::array<Frame,Spectrum::size> samples;
    int count=clamp(int(deck.length()*2),4,88);
    double sr=double(rate)/factor;
    for(int k=0;k<count;++k){
        double sec=deck.start+(k+.5)*deck.length()/count;
        auto at=frames(sec,rate)-int64_t(samples.size()*factor/2);
        for(auto& f:samples){
            Frame sum{};
            for(int j=0;j<factor;++j,++at)if(at>=0&&at<frames(deck.clip.duration,rate))sum+=reader.sample(at);
            f=sum*(1.f/factor);
        }
        fft.compute(samples);
        const auto& db=fft.db();
        std::array<double,12> energy{};
        for(int i=3;i<Spectrum::bins-2;++i){
            if(db[i]<-68||db[i]<db[i-1]||db[i]<=db[i+1])continue;
            double den=db[i-1]+db[i+1]-2*db[i];
            double d=den!=0?.5*(db[i-1]-db[i+1])/den:0;
            double freq=(i+d)*sr/Spectrum::size;
            if(freq<55||freq>3600)continue;
            double pitch=69+12*std::log2(freq/440);
            int key=int(std::round(pitch));
            double strength=std::pow(toGain(db[i]),.68)*std::min(1.,800/freq);
            energy[key%12]+=strength*(1-.8*std::abs(pitch-key));
        }
        double sum=std::accumulate(energy.begin(),energy.end(),0.);
        if(sum>.001)for(int j=0;j<12;++j)chroma[j]+=energy[j]/sum;
        if(k%8==0)progress(cb,float(k)/count);
    }
    double sum=std::accumulate(chroma.begin(),chroma.end(),0.);
    // Sparse percussion or a lone sustained tone does not establish a key.
    if(sum<count*.36||std::count_if(chroma.begin(),chroma.end(),[&](double v){return v>.085*sum;})<3)return;
    double best=0,second=0;
    for(int key=0;key<24;++key){
        auto q=[&](int degree){return chroma[(key+degree)%12]/sum;};
        int third=key>=12?3:4;
        double score=q(0)+.7*q(third)+.75*q(7)+.21*(q(5)+q(2)+q(third+5)+q(third+7))-.26*(q(1)+q(6)+q(7-third));
        if(score>best){second=best;best=score;deck.key=key;}
        else if(score>second)second=score;
    }
    deck.keyScore=float(clamp((best-.27)*2.1+(best-second)*2,0.,1.));
    if(deck.keyScore<.14f)deck.key=-1;
}
}
DJDeck scanDeck(Clip clip,const Progress& cb){
    if(!clip.src||clip.midi||clip.duration<.5)
        throw Error(tr("Для перехода нужен аудиоклип длиной не менее половины секунды","Use an audio clip at least half a second long"));
    const int rate=clip.src->rate;
    const int hop=std::max(8,int(std::round(rate*.005)));
    const int64_t n=frames(clip.duration,rate);
    DJDeck deck;
    deck.clip=std::move(clip);
    Reader reader(deck.clip);
    Pulse pulse(rate);Meter meter(rate,false);
    auto map=std::make_shared<DJDeck::Map>();
    map->step=8.*hop/rate;
    map->rows.reserve(size_t(n/(hop*8))+1);
    double activeEnergy=0,activeFrames=0;
    vector<float> novelty;
    novelty.reserve(size_t(n/hop)+1);
    vector<Frame> buf(hop);
    int64_t first=n,last=0;
    double lastAttack=-1;
    double blockEnergy=0,oldEnergy=0;
    int dynamics=0,windows=0;
    float previous=0,before=0,prevBass=0,avg=0;
    float threshold=std::max(.00025f,deck.clip.src->peak*.0014f);
    for(int64_t t=0;t<n;t+=hop){
        int size=int(std::min<int64_t>(hop,n-t));
        for(int i=0;i<size;++i){
            auto x=reader.sample(t+i);
            if(x.peak()>threshold){first=std::min(first,t+i);last=t+i+1;}
            blockEnergy+=double(x.l)*x.l+double(x.r)*x.r;
            buf[i]=x;
        }
        std::span<const Frame> signal{buf.data(),size_t(size)};
        meter.add(signal);
        float v=pulse.add(signal);
        if(novelty.size()%8==7||t+size==n){
            auto count=double((novelty.size()%8)*hop+size)*2;
            if(blockEnergy>threshold*threshold*count){
                activeEnergy+=blockEnergy;activeFrames+=count;
            }
            map->rows.push_back({float(blockEnergy/count),float(pulse.lowPower/count),float(pulse.highPower/count)});
            pulse.lowPower=pulse.highPower=0;
            if(blockEnergy>threshold*threshold*hop*4){
                if(blockEnergy>1.3*oldEnergy)++dynamics;
                ++windows;
            }
            oldEnergy=blockEnergy;blockEnergy=0;
        }
        novelty.push_back(.25f*before+.5f*previous+.25f*v);
        if(previous>before&&previous>=v&&previous>std::max(.092f,avg*2.7f)){
            double at=double(t-hop)/rate;
            float weight=std::min(5.f,previous);
            if(at-lastAttack>.065){
                deck.hits.push_back({at,weight,prevBass});lastAttack=at;
            }else if(!deck.hits.empty()&&weight>deck.hits.back().weight){
                deck.hits.back()={at,weight,prevBass};lastAttack=at;
            }
        }
        avg=avg*.94f+v*.06f;before=previous;previous=v;prevBass=pulse.bass;
        if(novelty.size()%127==0)progress(cb,.7f*float(double(t)/n));
    }
    if(first>=last)throw Error(tr("Нет слышимого сигнала для перехода","There is no audible signal for a transition"));
    auto report=std::move(meter).finish();
    deck.lufs=report.valid()?report.integrated:report.rms;
    deck.peak=report.truePeak;
    map->reference=float(activeEnergy/std::max(1.,activeFrames));
    deck.map=std::move(map);
    deck.start=std::max(0.,double(first)/rate-.025);
    deck.stop=std::min(deck.clip.duration,double(last)/rate+.125);
    if(deck.length()<.45){deck.start=0;deck.stop=deck.clip.duration;}
    if(dynamics>=3&&dynamics*100>=windows)beatGrid(deck,novelty,double(hop)/rate,[&](float v){progress(cb,.7f+v*.19f);});
    keyEstimate(deck,reader,rate,[&](float v){progress(cb,.89f+.11f*v);});
    progress(cb,1);
    return deck;
}
int DJDeck::wheel()const{
    if(key<0)return -1;
    return ((key%12+(key>=12?3:0))*7+7)%12+1;
}
string DJDeck::keyName()const{
    if(key<0)return "—";
    const char* names[]={"C","C#","D","Eb","E","F","F#","G","Ab","A","Bb","B"};
    return fmt("%s%s · %d%s",names[key%12],key>=12?"m":"",wheel(),key>=12?"A":"B");
}
}
