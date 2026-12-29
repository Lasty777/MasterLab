#include "space.hpp"
#include <signalsmith-linear/fft.h>

namespace ml {
namespace {
struct Acoustic {
    Text title;
    float seconds,early,bright,density,width,buildup;
};
constexpr Acoustic rooms[]={
    {{"Студия","Studio"},.48f,4,.63f,.73f,.78f,.006f},
    {{"Деревянный зал","Wood hall"},1.37f,14,.37f,.55f,.96f,.032f},
    {{"Пластина","Plate"},2.13f,2,.92f,.95f,1.f,.011f},
    {{"Каменная арка","Stone arch"},2.83f,31,.52f,.37f,.95f,.046f},
    {{"Собор","Cathedral"},5.14f,55,.31f,.29f,1.f,.086f},
    {{"Зеркальная комната","Glass room"},.73f,7,.95f,.24f,.91f,.009f},
    {{"Кабинет 2×12","2×12 cabinet"},.075f,0,0,0,0,0}
};
static_assert(std::size(rooms)==Impulse::spaces);
shared_ptr<Source> designRoom(int index){
    // Deterministic synthetic impulse responses. No recorded material.
    auto& r=rooms[index];
    constexpr int rate=48000;
    vector<Frame> samples(size_t(std::lround(r.seconds*rate)));
    uint32_t seed=2803u+index*3271u;
    auto random=[&](){seed=seed*1664525u+1013904223u;return (seed>>8)/16777216.f;};
    auto noise=[&](){return 2.f*random()-1.f;};
    auto at=[&](float t){return clamp(int(std::round(t*rate)),0,int(samples.size())-1);};
    if(index==6){
        for(int i=0;i<int(samples.size());++i){
            float t=float(i)/rate;
            auto mode=[&](float hz,float decay){return std::sin(float(2*pi)*t*hz)*std::exp(-t*decay);};
            float v=mode(3200,5100)+.73f*mode(1730,2400)+.25f*mode(960,1900)+
                    .05f*mode(121,155)-.065f*mode(235,371);
            samples[i]={v,v};
        }
    }else{
        float first=r.early*.001f;
        for(int i=0;i<36;++i){
            float t=first*(1+random()*.23f)+i*(.001f+.0017f*random())*(1+r.early*.022f);
            float gain=(random()>.5f?1.f:-1.f)*(.25f+random()*.25f)*std::exp(-i*.093f);
            float pan=noise()*.7f*r.width;
            samples[at(t)].l+=gain*(1-pan);
            samples[at(t+.00085f*pan)].r+=gain*(1+pan);
        }
        Frame lp{},low{};
        for(int i=at(first);i<int(samples.size());++i){
            float t=float(i)/rate-first;
            float age=t/r.seconds;
            float density=std::min(1.f,r.density+age*3.f);
            Frame z{random()<density?noise():0,random()<density?noise():0};
            lp+=(z-lp)*(r.bright*(1-age*.77f));
            low+=(lp-low)*.042f;
            float ramp=std::min(1.f,t/r.buildup);
            float level=.089f*std::exp(-7.3f*age)*ramp/std::sqrt(r.seconds*density);
            auto v=(lp-low*.94f)*level;
            samples[i]+=Frame{std::lerp(v.mid(),v.l,r.width),std::lerp(v.mid(),v.r,r.width)};
        }
    }
    return Source::fromPCM(std::move(samples),rate);
}

using Cpx=std::complex<float>;
using FFT=signalsmith::linear::RealFFT<float>;
// An overlap-save stage of length B contributes samples delayed by exactly B.
// The next stage starts at its own block length minus the global delay.
// Accumulate older partitions progressively, spreading the work across calls.
struct Stage {
    const int size,parts;
    int pos{},index{},done{};
    FFT fft;
    vector<float> input,temp;
    vector<Cpx> history,weights,sums;
    vector<Frame> output;

    Stage(std::span<const Frame> h,int n):size(n),parts((int(h.size())+n-1)/n),fft(2*n),
        input(4*n),temp(2*n),history(2*parts*n),weights(2*parts*n),sums(2*n),output(n){
        for(int j=0;j<parts;++j)for(int ch=0;ch<2;++ch){
            std::fill_n(temp.data(),n,0.f);
            int k=std::min(n,int(h.size())-j*n);
            for(int i=0;i<k;++i){
                auto x=h[j*n+i];
                temp[i]=(ch?x.r:x.l)*(.5f/n);
            }
            fft.fft(temp.data(),weights.data()+(2*j+ch)*n);
        }
    }
    void reset(){
        pos=index=done=0;
        std::fill(input.begin(),input.end(),0.f);
        std::fill(history.begin(),history.end(),Cpx{});
        std::fill(sums.begin(),sums.end(),Cpx{});
        std::fill(output.begin(),output.end(),Frame{});
    }
    void add(int j){
        int read=index-j;
        if(read<0)read+=parts;
        for(int ch=0;ch<2;++ch){
            auto* h=weights.data()+(2*j+ch)*size;
            auto* x=history.data()+(2*read+ch)*size;
            auto* y=sums.data()+ch*size;
            // DC / Nyquist are packed into the first complex value.
            y[0]+=Cpx{x[0].real()*h[0].real(),x[0].imag()*h[0].imag()};
            for(int k=1;k<size;++k){
                float a=x[k].real(),b=x[k].imag(),c=h[k].real(),d=h[k].imag();
                y[k]+=Cpx{a*c-b*d,a*d+b*c};
            }
        }
    }
    void advance(){
        for(int ch=0;ch<2;++ch){
            auto* data=input.data()+ch*size*2;
            fft.fft(data,history.data()+(2*index+ch)*size);
            std::copy_n(data+size,size,data);
        }
        add(0);
        for(int ch=0;ch<2;++ch){
            fft.ifft(sums.data()+ch*size,temp.data());
            if(!ch)for(int i=0;i<size;++i)output[i].l=temp[size+i];
            else for(int i=0;i<size;++i)output[i].r=temp[size+i];
        }
        std::fill(sums.begin(),sums.end(),Cpx{});
        if(++index==parts)index=0;
        done=pos=0;
    }
    void render(std::span<const Frame> x,std::span<Frame> y){
        int i=0;
        while(i<int(x.size())){
            const int count=std::min(size-pos,int(x.size())-i);
            for(int k=0;k<count;++k){
                input[size+pos+k]=x[i+k].l;
                input[size*3+pos+k]=x[i+k].r;
                y[i+k]+=output[pos+k];
            }
            pos+=count;i+=count;
            int goal=((parts-1)*pos+size-1)/size;
            while(done<goal)add(++done);
            if(pos==size)advance();
        }
    }
};
}
Text impulseName(int index){return index<0?Text{"Свой импульс","Custom impulse"}:rooms[std::min(index,Impulse::spaces-1)].title;}
shared_ptr<Source> impulseSource(const Impulse& spec){
    if(spec.preset<0)return spec.src;
    static std::array<std::once_flag,Impulse::spaces> once;
    static std::array<shared_ptr<Source>,Impulse::spaces> source;
    int index=clamp(spec.preset,0,Impulse::spaces-1);
    std::call_once(once[index],[index]{source[index]=designRoom(index);});
    return source[index];
}
std::pair<double,double> impulseRange(const Impulse& spec,const Source& s){
    if(s.count<1||s.rate<=0)return {};
    double begin=clamp(spec.start,0.,double(s.count-1)/s.rate);
    double end=spec.end>begin?spec.end:s.duration();
    return {begin,clamp(end,begin+1./s.rate,std::min(begin+Impulse::maxTime,s.duration()+1.e-12))};
}
vector<Frame> impulseWave(const Impulse& spec,int rate){
    auto src=impulseSource(spec);
    if(!src||!src->count||!rate)return {};
    auto [start,end]=impulseRange(spec,*src);
    double size=clamp(double(spec.size)*.01,.25,2.);
    int n=std::max(1,int(std::round(std::min(Impulse::maxTime,(end-start)*size)*rate)));
    int64_t first=frames(start,src->rate),last=frames(end,src->rate);
    first=clamp<int64_t>(first,0,src->count-1);last=clamp<int64_t>(last,first+1,src->count);
    Source crop;
    crop.samples=src->samples+first;crop.rate=src->rate;crop.count=last-first;
    double step=src->rate/(size*rate);
    std::unique_ptr<SincTable> sinc;
    if(std::abs(step-1)>1.e-9)sinc=std::make_unique<SincTable>(step);
    const int ramp=int(std::round(clamp(spec.attack,0.f,500.f)*.001*rate));
    double energy=0;
    double gain=1;
    double delta=std::exp(std::log(10.)*clamp(spec.slope,-60.f,12.f)/(20.*std::max(1,n-1)));
    vector<Frame> result(n);
    for(int i=0;i<n;++i){
        double t=i*step;
        if(spec.reverse)t=crop.count-1-t;
        auto y=sinc?sinc->read(crop,t):crop[int64_t(std::llround(t))];
        if(!std::isfinite(y.l)||!std::isfinite(y.r))y={};
        y=y*float(i<ramp?gain*i/ramp:gain);gain*=delta;
        energy+=double(y.l)*y.l+double(y.r)*y.r;
        result[i]=y;
    }
    if(spec.normalize&&energy>1.e-18){
        float factor=float(.8/std::sqrt(.5*energy));
        for(auto& x:result)x=x*factor;
    }
    return result;
}
struct PartitionedIR::State {
    vector<std::unique_ptr<Stage>> stages;
    std::array<Frame,blockMax> sum;
};
PartitionedIR::PartitionedIR(std::span<const Frame> h):s(std::make_unique<State>()){
    constexpr int steps[]={impulseLatency,1024,4096};
    for(size_t i=0;i<std::size(steps);++i){
        int n=steps[i],offset=n-impulseLatency;
        if(int(h.size())<=offset)break;
        int count=int(h.size())-offset;
        if(i+1<std::size(steps))count=std::min(count,steps[i+1]-n);
        s->stages.push_back(std::make_unique<Stage>(h.subspan(offset,count),n));
    }
}
PartitionedIR::~PartitionedIR()=default;
void PartitionedIR::reset(){for(auto& part:s->stages)part->reset();}
void PartitionedIR::process(std::span<Frame> data){
    while(!data.empty()){
        int n=std::min(int(data.size()),blockMax);
        auto x=data.first(n);
        auto y=std::span<Frame>(s->sum).first(n);
        std::fill_n(y.data(),n,Frame{});
        for(auto& part:s->stages)part->render(x,y);
        std::copy_n(y.data(),n,x.data());
        data=data.subspan(n);
    }
}
}
