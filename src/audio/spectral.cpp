#include "spectral.hpp"
#include <signalsmith-linear/fft.h>

namespace ml::spectral {
const char* title(int i){
    constexpr Text titles[]={{"Резонансы","Resonance"},{"Освободить место","Unmask"},{"Компрессия","Compress"},
                             {"Выделение","Enhance"},{"Очистка","Gate"}};
    return titles[clamp(i,0,int(Count)-1)].get();
}
const char* description(int i){
    constexpr Text hints[]={
        {"Убирает пики, выступающие над соседними частотами.","Tame peaks that stand above nearby frequencies."},
        {"Выберите другую дорожку в Sidechain. Ослабляет совпадающие частоты, пока звучит эта дорожка.",
         "Pick another track in Sidechain. Carve out overlapping frequencies while that track plays."},
        {"Сжимает каждую частоту выше порога независимо.","Compress individual frequencies above the threshold."},
        {"Придаёт выразительность частотам, выступающим над соседними.","Bring out frequencies that stand above their neighbors."},
        {"Приглушает частоты ниже порога.","Reduce frequencies below the threshold."}};
    return hints[clamp(i,0,int(Count)-1)].get();
}
Device definition(){
    return {{"Спектральная динамика","Spectral dynamics"},
            {"Резонансы, пересечения частот и точная обработка по спектру","Resonances, unmasking and per-frequency dynamics"},{
        {{"Режим","Mode"},0,Count-1,0,1},
        {{"Глубина","Depth"},0,200,65,1,Unit::Percent},
        {{"Порог","Threshold"},-100,0,-55,.1f,Unit::dB},
        {{"Предел","Range"},0,24,5,.1f,Unit::dB},
        {{"Атака","Attack"},.1f,500,12,.1f,Unit::Ms,true},
        {{"Возврат","Release"},5,4000,125,.1f,Unit::Ms,true},
        {{"От","Low edge"},20,20000,130,1,Unit::Hz,true},
        {{"До","High edge"},20,20000,18000,1,Unit::Hz,true},
        {{"Точность","Precision"},0,100,74,1,Unit::Percent},
        {{"Наклон","Tilt"},-6,6,2,.1f,Unit::DbOct},
        {{"Фокус","Focus"},20,20000,3100,1,Unit::Hz,true},
        {{"Акцент","Emphasis"},-18,18,0,.1f,Unit::dB},
        {{"Ширина Q","Focus Q"},.2f,12,1,.01f,Unit::Q,true},
        {{"Связь L/R","Link L/R"},0,100,100,1,Unit::Percent},
        {{"Канал","Channel"},0,4,0,1},
        {{"Контраст","Contrast"},0,24,6,.1f,Unit::dB}
    }};
}
const char* presetName(int i){
    constexpr Text titles[]={
        {"Мягкий мастер","Gentle master"},{"Резкость вокала","Harsh vocal"},{"Гулкий низ","Boomy bass"},
        {"Место для вокала","Vocal space"},{"Кик и бас","Kick and bass"},{"Ровная верхушка","Tame highs"},
        {"Выделить детали","Bring out detail"},{"Тихий фон","Quiet background"}};
    return titles[clamp(i,0,presets-1)].get();
}
void preset(Slot& m,int i){
    if(m.type!=Fx::Spectral)return;
    const auto& d=device(m.type);
    auto& p=m.p;
    for(size_t j=0;j<d.args.size();++j)p[j]=d.args[j].initial;
    switch(i){
    case 0:p[Depth]=41;p[Range]=2.5f;p[Contrast]=8;p[Release]=195;break;
    case 1:p[Low]=1650;p[High]=12000;p[FocusHz]=5400;p[FocusGain]=5;p[Attack]=3;p[Range]=7;break;
    case 2:p[Low]=35;p[High]=370;p[FocusHz]=125;p[Range]=4;p[FocusGain]=3;p[Release]=240;p[Tilt]=0;break;
    case 3:p[Mode]=Unmask;p[Low]=175;p[High]=9800;p[FocusHz]=2400;p[FocusGain]=3;p[Threshold]=-45;p[Precision]=45;p[Depth]=50;p[Range]=4;p[Release]=175;break;
    case 4:p[Mode]=Unmask;p[Low]=25;p[High]=260;p[FocusHz]=80;p[Threshold]=-38;p[Precision]=28;p[Tilt]=0;p[Attack]=1;p[Release]=105;p[Range]=6;break;
    case 5:p[Mode]=Compress;p[Low]=3200;p[High]=20000;p[Threshold]=-39;p[Depth]=35;p[Attack]=5;break;
    case 6:p[Mode]=Lift;p[Range]=2;p[Threshold]=-58;p[Low]=650;p[Contrast]=4;p[Depth]=40;break;
    case 7:p[Mode]=Clean;p[Range]=12;p[Low]=60;p[High]=20000;p[Threshold]=-79;p[Tilt]=0;p[Precision]=82;p[Attack]=120;p[Release]=9;break;
    }
}
namespace {
using Bin=std::complex<float>;
float smooth(float x){x=clamp(x,0.f,1.f);return x*x*(3-2*x);}
float over(float x){
    // Soft knee of 3 dB on each side.
    return x < -3?0:x>3?x:(x+3)*(x+3)/12;
}
float sane(float x){return std::isfinite(x)?clamp(x,-256.f,256.f):0.f;}
struct Shape {
    float oct{},scale{},focus{},spread{};
    int first{},last{},plot{};
};
struct ChannelData {
    vector<Bin> main,key;
    vector<float> level,request,curve;
    explicit ChannelData(int bins):main(bins),key(bins),level(bins),request(bins),curve(bins){}
};
}
// A causal weighted overlap-add processor. One full window of fixed delay
// covers the startup frames as well. Periodic Hann on both sides, fourfold
// overlap and 2/3 reconstruction weight give unity at every sample offset.
struct Dynamics::State {
    int rate,n,bins,hop,cursor{},elapsed{};
    float scale,level{},gainPeak{};
    signalsmith::linear::RealFFT<float> fft;
    vector<Frame> input,detector,output;
    vector<float> window,work;
    vector<Shape> shape;
    vector<double> powerPrefix;
    ChannelData channels[2];
    std::array<float,maxParams> last{};
    SpectralTrace record{};
    bool changed{true},external{};
    State(int size,int sr):rate(sr),n(size),bins(n/2),hop(n/4),scale(4.f/n),fft(n),input(n),detector(n),output(n),
        window(n),work(n),shape(bins),powerPrefix(bins+1),channels{ChannelData(bins),ChannelData(bins)}{
        for(int i=0;i<n;++i)window[i]=float(.5-.5*std::cos(2*pi*i/n));
        for(int i=1;i<bins;++i){
            auto& s=shape[i];
            float hz=i*float(rate)/n;
            s.oct=std::log2(hz/1000.f);
            s.first=std::max(1,int(.72f*i)-4);
            s.last=std::min(bins,int(1.38f*i)+6);
            s.plot=clamp(int(std::lround((SpectralTrace::bins-1)*std::log(hz/20.f)/std::log(1000.f))),0,SpectralTrace::bins-1);
        }
    }
    void reset(){
        cursor=elapsed=0;level=gainPeak=0;record={};changed=true;
        for(auto* buf:{&input,&detector,&output})std::fill(buf->begin(),buf->end(),Frame{});
        for(auto& c:channels)std::fill(c.curve.begin(),c.curve.end(),0.f);
    }
    void configure(const Slot& m){
        auto& p=m.p;
        bool spread=changed||p[Precision]!=last[Precision];
        if(!changed&&!spread&&p[Low]==last[Low]&&p[High]==last[High]&&p[FocusHz]==last[FocusHz]&&
           p[FocusQ]==last[FocusQ]&&p[FocusGain]==last[FocusGain])return;
        changed=false;last=p;
        float low=std::log2(std::min(p[Low],p[High])/1000.f);
        float high=std::log2(std::max(p[Low],p[High])/1000.f);
        float center=std::log2(p[FocusHz]/1000.f);
        float width=1-.01f*p[Precision];width*=width;
        for(int i=1;i<bins;++i){
            auto& s=shape[i];
            float distance=(s.oct-center)*1.6f*p[FocusQ];
            s.focus=p[FocusGain]/(1+distance*distance);
            s.scale=smooth((s.oct-low)*5.f+.5f)*smooth((high-s.oct)*5.f+.5f);
            if(spread)s.spread=std::exp(-1.f/(.04f+width*(2.f+i*.14f)));
        }
    }
    void transform(const vector<Frame>& source,Bin* dest,int channel,bool ms){
        for(int i=0;i<n;++i){
            auto f=source[(i+cursor)&(n-1)];
            float v=ms?(channel?(f.l-f.r)*.5f:(f.l+f.r)*.5f):(channel?f.r:f.l);
            work[i]=v*window[i];
        }
        fft.fft(work.data(),dest);
    }
    void determine(const Slot& m,ChannelData& c,int task,bool enabled){
        auto& p=m.p;
        std::fill(c.request.begin(),c.request.end(),0);
        const auto& key=external?c.key:c.main;
        bool contrast=task==Tame||task==Lift;
        powerPrefix[1]=0;
        for(int i=1;i<bins;++i){
            float power=std::norm(key[i])*scale*scale;
            c.level[i]=power;
            if(contrast)powerPrefix[i+1]=powerPrefix[i]+power;
        }
        if(!enabled||(task==Unmask&&!external))return;
        float amount=p[Depth]*.01f;
        for(int i=1;i<bins;++i){
            const auto& s=shape[i];
            if(!(s.scale>0))continue;
            float power=c.level[i];
            if(power<1.e-14f&&task!=Clean)continue;
            float db=3.01029996f*std::log2(std::max(power,1.e-16f));
            float above=db+p[Tilt]*s.oct+s.focus-p[Threshold];
            float target=over(task==Clean?-above:above);
            if(target<=0)continue;
            if(contrast){
                double local=(powerPrefix[s.last]-powerPrefix[s.first])/(s.last-s.first);
                float rise=db-3.01029996f*std::log2(std::max(1.e-16f,float(local)));
                target=std::min(target,over(rise-p[Contrast]+s.focus));
            }else if(task==Unmask){
                // Only duck where this channel and the key are both audible.
                float own=3.01029996f*std::log2(std::max(std::norm(c.main[i])*scale*scale,1.e-16f));
                target*=smooth((own+100)/35)*smooth((db-own+46)/36);
            }
            c.request[i]=std::min(target*amount,p[Range]);
        }
        // Spread the strongest request in a perceptual neighbourhood.
        // Two linear passes replace a variable-radius inner convolution.
        for(int i=2;i<bins;++i)c.request[i]=std::max(c.request[i],c.request[i-1]*shape[i].spread);
        for(int i=bins-2;i>0;--i)c.request[i]=std::max(c.request[i],c.request[i+1]*shape[i].spread);
    }
    void frame(const Slot& m,bool report){
        configure(m);
        const auto& p=m.p;
        auto task=clamp(int(std::lround(p[Mode])),0,int(Count)-1);
        int target=clamp(int(std::lround(p[Channel])),0,4);
        bool ms=target==1||target==2;
        bool enabled[]={target==0||target==1||target==3,target==0||target==2||target==4};
        if(report){record={};record.external=external;}
        for(int k=0;k<2;++k){
            auto& c=channels[k];
            transform(input,c.main.data(),k,ms);
            if(external)transform(detector,c.key.data(),k,ms);
            determine(m,c,task,enabled[k]);
        }
        float atk=1-std::exp(-1000.f*hop/(rate*std::max(.1f,p[Attack])));
        float rel=1-std::exp(-1000.f*hop/(rate*std::max(.1f,p[Release])));
        float link=target==0?p[Link]*.01f:0.f;
        float sign=task==Lift?1.f:-1.f;
        level=0;
        int previous=-1;
        for(int i=1;i<bins;++i){
            float largest=std::max(channels[0].request[i],channels[1].request[i]);
            float gainDb=0;
            for(int k=0;k<2;++k){
                auto& c=channels[k];
                float goal=sign*shape[i].scale*std::lerp(c.request[i],largest,link);
                auto& g=c.curve[i];
                if(enabled[k])g+=(goal-g)*(std::abs(goal)>std::abs(g)?atk:rel);
                else g=0;
                if(std::abs(g)<1.e-5f&&goal==0)g=0;
                if(g!=0)c.main[i]*=toGain(g);
                if(std::abs(g)>std::abs(gainDb))gainDb=g;
            }
            level=std::max(level,-gainDb);
            if(report){
                int j=shape[i].plot;
                float key=std::sqrt(std::max(channels[0].level[i],channels[1].level[i]));
                if(std::abs(gainDb)>std::abs(record.peak)){record.peak=gainDb;record.frequency=float(i)*rate/n;}
                if(previous>=0&&j>previous+1){
                    for(int t=previous+1;t<j;++t){
                        float a=float(t-previous)/(j-previous);
                        record.gain[t]=std::lerp(record.gain[previous],gainDb,a);
                        record.key[t]=std::lerp(record.key[previous],key,a);
                    }
                }
                if(std::abs(gainDb)>std::abs(record.gain[j]))record.gain[j]=gainDb;
                record.key[j]=std::max(record.key[j],key);previous=j;
            }
        }
        gainPeak=std::max(gainPeak,level);
        for(int k=0;k<2;++k){
            fft.ifft(channels[k].main.data(),work.data());
            for(int i=0;i<n;++i){
                auto& out=output[(cursor+i)&(n-1)];
                float y=work[i]*window[i]*(2.f/(3*n));
                if(ms){out.l+=y;out.r+=k?-y:y;}
                else (k?out.r:out.l)+=y;
            }
        }
    }
};
Dynamics::Dynamics(const Slot& m,int rate):state(std::make_unique<State>(size(m),rate)){}
Dynamics::~Dynamics()=default;
void Dynamics::reset(){state->reset();}
float Dynamics::process(const Slot& m,std::span<Frame> audio,const Frame* side,ScopeBlock* scope){
    auto& s=*state;
    s.external=side!=nullptr;
    s.gainPeak=s.level;
    bool trace=scope&&scope->source==m.id;
    for(size_t i=0;i<audio.size();++i){
        auto& f=audio[i];
        s.input[s.cursor]={sane(f.l),sane(f.r)};
        s.detector[s.cursor]=side?Frame{sane(side[i].l),sane(side[i].r)}:Frame{};
        f=std::exchange(s.output[s.cursor],Frame{});
        s.cursor=(s.cursor+1)&(s.n-1);
        if(++s.elapsed==s.hop){s.elapsed=0;s.frame(m,trace);}
    }
    if(trace){scope->curve=s.record;scope->gotCurve=true;}
    return s.gainPeak;
}
}
