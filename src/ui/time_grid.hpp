#pragma once
#include "../timing.hpp"

namespace ml::ui {
// Render only visible bars. Half bars at meter changes remain real bars,
// and very distant views jump by bar index instead of walking every beat.
template<class Callback>
void musicalGrid(const Timebase& t,double a,double b,double step,float width,Callback emit){
    if(b<=a||width<=0||step<=0)return;
    const auto first=t.barAt(a),last=t.barAt(b);
    const double pixels=width/(b-a);
    int64_t stride=1;
    while(double(last.bar-first.bar+1)*13>stride*width&&stride<1LL<<30)stride*=2;
    auto downbeat=[&](int64_t n){return t.quarter(t.atBar(n));};
    if(stride>1){
        for(auto i=(first.bar+stride-1)/stride*stride;i<=last.bar;i+=stride){
            auto q=downbeat(i);
            if(q>=a-1e-8)emit(q,t.barAt(q),true,true);
        }
        return;
    }
    while(step*pixels<10)step*=2;
    while(step*pixels>160)step*=.5;
    auto bar=first;
    for(int64_t index=first.bar;index<=last.bar;++index){
        const auto cap=std::min(b+1.e-9,bar.next);
        const auto k=std::max<int64_t>(0,int64_t(std::ceil((a-bar.start)/step-1.e-7)));
        for(auto j=k;;++j){
            double q=bar.start+j*step;
            if(q>=cap)break;
            bool beat=std::abs(std::remainder(q-bar.start,bar.meter.unit()))<1e-6;
            emit(q,bar,j==0,beat);
        }
        if(index<last.bar)bar=t.barAt(bar.next);
    }
}
}
