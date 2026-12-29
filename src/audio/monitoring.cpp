#include "monitoring.hpp"
#include "graph.hpp"

namespace ml {
const char* profileName(ListenProfile id){
    static constexpr Text names[]={
        {"Без обработки","Flat"},{"Наушники · Crossfeed","Headphone crossfeed"},
        {"Малые колонки","Small speakers"},{"Телефон · моно","Phone · mono"},
        {"Разборчивость речи","Voice check"},{"Низкие частоты","Bass check"}
    };
    static_assert(int(std::size(names))==int(ListenProfile::Count));
    return names[clamp(int(id),0,int(ListenProfile::Count)-1)].get();
}
string profileHint(ListenProfile id){
    switch(id){
    case ListenProfile::Headphones:return tr("Подмешивает низкие частоты другого канала с задержкой 0,24 мс.","Feeds delayed low frequencies from the opposite channel at 0.24 ms.");
    case ListenProfile::Nearfield:return tr("Узкая стереобаза, полоса 115 Гц – 13 кГц.","Narrow stereo field, 115 Hz to 13 kHz.");
    case ListenProfile::Pocket:return tr("Моносумма в полосе 340 Гц – 5,2 кГц.","Mono sum from 340 Hz to 5.2 kHz.");
    case ListenProfile::Voice:return tr("Центр микса в полосе 250 Гц – 3,5 кГц.","Mid signal from 250 Hz to 3.5 kHz.");
    case ListenProfile::Bass:return tr("Низ до 140 Гц. Для проверки баса и бочки.","Low pass at 140 Hz to check kick and bass.");
    default:return tr("Без дополнительной фильтрации при прослушивании.","No additional monitoring filter.");
    }
}
bool AudioPort::valid()const{
    return channels>=2&&channels<=8&&main>=0&&(main*2+1)<channels&&
        (cue==-1||(cue>=0&&cue!=main&&cue*2+1<channels));
}
void AudioPort::pack(std::span<float> out,std::span<const Frame> mix,std::span<const Frame> headphones)const{
    if(!valid()||out.size()<mix.size()*channels||(cue>=0&&headphones.size()!=mix.size()))
        throw Error(tr("Проверьте пары выходов","Check output channel pairs"));
    std::fill_n(out.data(),mix.size()*channels,0.f);
    auto* a=out.data();
    for(size_t i=0;i<mix.size();++i,a+=channels){
        a[main*2]=mix[i].l;a[main*2+1]=mix[i].r;
        if(cue>=0){a[cue*2]=headphones[i].l;a[cue*2+1]=headphones[i].r;}
    }
}
void AudioPort::extract(std::span<Frame> out,std::span<const float> input)const{
    if(!valid()||input.size()<out.size()*channels)throw Error(tr("Проверьте пару входов","Check recording channels"));
    auto* p=input.data();
    for(auto& v:out){v={p[main*2],p[main*2+1]};p+=channels;}
}
void ListeningRoom::Filter::set(ListenProfile type,int sr){
    *this={};kind=type;
    auto c=[sr](float hz){return 1.f-std::exp(-float(2*pi)*hz/sr);};
    switch(type){
    case ListenProfile::Headphones:lp=c(730);delay=clamp(int(std::round(sr*.00024)),1,63);break;
    case ListenProfile::Nearfield:hp=c(115);lp=c(13000);break;
    case ListenProfile::Pocket:hp=c(340);lp=c(5200);break;
    case ListenProfile::Voice:hp=c(250);lp=c(3500);break;
    case ListenProfile::Bass:lp=c(140);break;
    default:break;
    }
}
Frame ListeningRoom::Filter::apply(Frame x,float amount){
    if(kind==ListenProfile::Flat)return x;
    if(kind==ListenProfile::Headphones){
        lo[0]+=(x-lo[0])*lp;
        auto y=past[index];past[index]=lo[0];if(++index==delay)index=0;
        float z=(y.l-y.r)*amount*.5f;
        return {x.l-z,x.r+z};
    }
    if(kind!=ListenProfile::Bass){
        auto mono=(x.l+x.r)*.5f;
        auto side=kind==ListenProfile::Nearfield?(x.l-x.r)*.28f:0.f;
        x={mono+side,mono-side};
    }
    for(int j=0;j<2;++j){
        if(hp){hi[j]+=(x-hi[j])*hp;x=x-hi[j];}
        lo[j]+=(x-lo[j])*lp;x=lo[j];
    }
    return x;
}
void ListeningRoom::apply(AudioBlock& b,int n,int sr,const RoomSettings& settings,bool dual,bool muted){
    float goal=muted?0.f:toGain(clamp(settings.cueDb,-72.f,0.f));
    float mix=clamp(settings.mix*.01f,0.f,1.f);
    float feed=clamp(settings.crossfeed*.01f,0.f,1.f);
    if(rate!=sr){
        rate=sr;fade=0;length=std::max(1,sr/80);current.set(settings.profile,sr);
        gain=goal;blend=mix;amount=feed;
    }
    if(current.kind!=settings.profile){
        prior=current;current.set(settings.profile,sr);fade=length;
    }
    if(!dual&&!fade&&current.kind==ListenProfile::Flat)return;
    const auto smooth=1.f-std::exp(-1.f/(sr*.004f));
    auto safe=[](float x){return std::isfinite(x)?clamp(x,-1.f,1.f):0.f;};
    for(int i=0;i<n;++i){
        amount+=(feed-amount)*smooth;
        Frame x=b.listen[i];
        if(dual){
            gain+=(goal-gain)*smooth;blend+=(mix-blend)*smooth;
            auto dry=b.cue[i];
            if(!std::isfinite(dry.l)||!std::isfinite(dry.r))dry={};
            auto bus=dry*(1-blend)+b.master[i]*blend;
            x=(bus+b.cueClick[i])*gain;
        }
        auto y=current.apply(x,amount);
        if(fade){
            float old=float(fade--)/length;
            y=prior.apply(x,amount)*old+y*(1-old);
        }
        auto& dst=dual?b.cue[i]:b.listen[i];
        dst={safe(y.l),safe(y.r)};
        if(dual)b.levels.cue=std::max(b.levels.cue,dst.peak());
    }
}
}
