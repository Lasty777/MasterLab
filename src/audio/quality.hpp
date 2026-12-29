#pragma once
#include "model.hpp"
#include <complex>

namespace ml {
inline bool phaseChoice(Fx f){return f==Fx::Eq||f==Fx::Graphic;}
inline bool rateChoice(Fx f){return f==Fx::Saturate||f==Fx::Exciter||f==Fx::Clipper||f==Fx::Limiter;}
inline int linearLength(const Slot& m) {
    constexpr int sizes[]={0,2049,8193,16385};
    return phaseChoice(m.type)?sizes[clamp(m.phase,0,3)]:0;
}
inline int oversample(const Slot& m){
    int n=m.oversampling;
    return rateChoice(m.type)&&(n==2||n==4||n==8)?n:1;
}
bool phaseAutomated(const Slot&,const Bus&);
inline constexpr int partition=256;
struct FirKernel {
    using Spectrum=std::array<std::complex<float>,partition>;
    std::array<float,maxParams> params;
    int rate{},count{},paths{};
    vector<Spectrum> weights;
    FirKernel(const Slot&,int rate);
    FirKernel(int rate,int taps,double lowpass);
};
vector<double> lowpassTaps(int rate,int taps,double lowpass);
class Fir {
    struct Buffers;
    std::unique_ptr<Buffers> b;
public:
    Fir(shared_ptr<const FirKernel> kernel);
    ~Fir();
    void reset();
    void process(std::span<Frame>,const shared_ptr<const FirKernel>*);
};

// A 97-tap symmetric half-band filter. The alternating zero coefficients
// reduce the up/down pair to 48 vector multiply-adds per native sample.
class RateMultiplier {
    static constexpr int half=48;
    struct Buffer {
        Frame data[2*half]{};
        int pos{};
        void push(Frame f){
            if(!pos)pos=half;
            --pos;data[pos]=data[pos+half]=f;
        }
        Frame center()const{return data[pos+half/2];}
        Frame dot(const float* taps)const{
            auto* p=data+pos;
            Frame sum{};
            for(int j=0;j<half/2;++j)sum+=(p[j]+p[half-1-j])*taps[j];
            return sum;
        }
    };
    struct Stage {Buffer in,even,odd;};
    std::array<Stage,3> stages{};
    std::array<float,half/2> taps{};
    int factor;
public:
    explicit RateMultiplier(int n);
    void reset(){stages={};}
    static int latency(int n){return 2*half-2*half/n;}
    template<class Shape> void process(std::span<Frame> data,const Shape& shape){
        Frame a[8],b[8];
        for(auto& sample:data){
            a[0]=sample;
            auto* x=a;
            auto* y=b;
            int k=0;
            for(int size=1;size<factor;size*=2){
                Stage& s=stages[k++];
                for(int i=0;i<size;++i){
                    s.in.push(x[i]);
                    y[2*i]=s.in.center();
                    y[2*i+1]=s.in.dot(taps.data())*2;
                }
                std::swap(x,y);
            }
            for(int i=0;i<factor;++i)x[i]=shape(x[i]);
            for(int size=factor/2;size;size/=2){
                Stage& s=stages[--k];
                for(int i=0;i<size;++i){
                    s.even.push(x[2*i]);
                    y[i]=s.even.center()*.5f+s.odd.dot(taps.data());
                    s.odd.push(x[2*i+1]);
                }
                std::swap(x,y);
            }
            sample=x[0];
        }
    }
};
}
