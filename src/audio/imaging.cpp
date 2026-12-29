#include "imaging.hpp"
namespace ml {
void StereoMeter::Stats::add(Frame x){
    left+=double(x.l)*x.l;right+=double(x.r)*x.r;cross+=double(x.l)*x.r;
    peakL=std::max(peakL,std::abs(x.l));peakR=std::max(peakR,std::abs(x.r));++count;
}
void StereoMeter::Stats::include(const Stats& a){
    left+=a.left;right+=a.right;cross+=a.cross;
    peakL=std::max(peakL,a.peakL);peakR=std::max(peakR,a.peakR);count+=a.count;
}
int StereoMeter::bin(Frame f){
    // Fold opposite samples onto the same half-plane. L is left of centre.
    float x=f.r-f.l,y=f.r+f.l;
    if(y<0){x=-x;y=-y;}
    if(!y)return x<0?0:bins-1;
    // 121 sectors over 180 degrees. A compact atan lookup keeps 384 kHz affordable.
    static const auto lookup=[]{
        std::array<float,1025> values;
        for(int i=0;i<1025;++i)values[i]=std::atan(float(i)/1024)*float((bins-1)/pi);
        return values;
    }();
    float t=std::abs(x),a=lookup[clamp(int(1024*std::min(t,y)/std::max(t,y)+.5f),0,1024)];
    if(t>y)a=(bins-1)*.5f-a;
    return (bins-1)/2+int(std::copysign(a+.5f,x));
}
void StereoMeter::reset(int rate){
    sr=clamp(rate,8000,384000);
    // Keep at most half a second of raw waveform. Long displays operate on summaries.
    data.assign(sr/2+1,{});slices.assign(points+1,{});
    index=filled=clock=head=historySize=0;
}
void StereoMeter::push(std::span<const Frame> signal){
    if(data.empty())reset(sr);
    for(auto x:signal){
        if(!std::isfinite(x.l)||!std::isfinite(x.r)||x.peak()>1.e12f)x={};
        data[index]=x;
        if(++index==int(data.size()))index=0;
        auto& current=slices[head];
        current.value.add(x);
        auto power=x.l*x.l+x.r*x.r;
        if(power>1.e-14f)current.angles[bin(x)]+=power;
        clock+=50;
        if(clock>=sr){
            clock-=sr;
            if(++head==int(slices.size()))head=0;
            slices[head]={};
            if(historySize<points)++historySize;
        }
    }
    filled=std::min(int(data.size()),filled+int(signal.size()));
}
Frame StereoMeter::sample(int age)const{
    if(age<0||age>=filled)return {};
    int i=index-1-age;
    return data[i<0?int(data.size())+i:i];
}
int StereoMeter::trigger(int frames,bool ms)const{
    int first=std::max(1,frames-1);
    // Start the oscilloscope immediately before a positive-going zero crossing.
    int n=std::min(filled-1,first+sr/20);
    Frame latest=components(sample(first-1),ms);
    for(int age=first;age<=n;++age){
        auto x=components(sample(age),ms);
        if(x.l<=0&&latest.l>0)return age;
        latest=x;
    }
    return first;
}
const StereoMeter::Stats& StereoMeter::history(int age)const{
    static const Stats zero{};
    if(age<0||age>=historySize)return zero;
    int i=head-1-age;
    return slices[i<0?int(slices.size())+i:i].value;
}
StereoMeter::Stats StereoMeter::window(int ms)const{
    Stats total;
    if(slices.empty())return total;
    int cells=std::min(historySize,clamp(ms/20,1,points));
    for(int i=0;i<cells;++i)total.include(history(i));
    if(!cells)return slices[head].value;
    return total;
}
StereoMeter::Polar StereoMeter::polar(int ms)const{
    Polar sum{};
    if(slices.empty())return sum;
    int cells=std::min(historySize,clamp(ms/20,1,points));
    if(!cells)return slices[head].angles;
    for(int j=1;j<=cells;++j){
        auto& a=slices[(head-j+int(slices.size()))%int(slices.size())].angles;
        for(int i=0;i<bins;++i)sum[i]+=a[i];
    }
    return sum;
}
}
