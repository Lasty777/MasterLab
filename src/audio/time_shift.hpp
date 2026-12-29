#pragma once
#include "dsp.hpp"
namespace ml {
// A negative offset advances the strip by adding latency to the other paths
// through the graph's normal compensation. Positive offsets use a simple ring.
// For non-integer offsets, the centre of a windowed sinc adds a known latency
// that is removed by the same graph compensation.
class TimeShift {
    static constexpr int centre=24,taps=2*centre+1;
    DelayLine whole;
    std::array<Frame,taps*2> history{};
    std::array<float,taps> weights{};
    int pos{},extra{};
    bool fractional{};
public:
    const double samples;
    explicit TimeShift(double amount):samples(amount){
        int steps=int(std::round(amount));
        double f=amount-steps;
        whole.resize(std::max(0,steps));
        extra=std::max(0,-steps);
        if(std::abs(f)<1.e-7)return;
        fractional=true;extra+=centre;
        double sum=0;
        for(int j=0;j<taps;++j){
            double x=j-centre-f;
            double w=.42+.5*std::cos(pi*x/(centre+1))+.08*std::cos(2*pi*x/(centre+1));
            double a=w*std::sin(pi*x)/(pi*x);
            sum+=a;weights[j]=float(a);
        }
        for(auto& w:weights)w/=float(sum);
    }
    void clear(){pos=0;whole.clear();history.fill({});}
    int latency()const{return extra;}
    Frame tick(Frame x){
        x=whole.tick(x);
        if(!fractional)return x;
        if(--pos<0)pos=taps-1;
        history[pos]=history[pos+taps]=x;
        const Frame* read=history.data()+pos;
        Frame result{};
        for(int j=0;j<taps;++j)result+=read[j]*weights[j];
        return result;
    }
};
}
