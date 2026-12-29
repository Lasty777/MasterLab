#pragma once
#include "tap.hpp"
namespace ml {
class BandMonitor {
    struct Filter {
        Frame a{},b{};
        Frame step(Frame x,float g,float resonance){
            auto v=(a+(x-b)*g)*(1.f/(1+g*(g+resonance)));
            a=v*2.f-a;b+=v*(2*g);
            return v*resonance;
        }
    } stages[2];
    float mix{},gNow{},invQ{};
public:
    void apply(std::span<Frame>,int sampleRate,float hz,float q);
};
struct SpectralPeak {
    float hz{},level{-160};
    float midi()const{return hz>0?69.f+12.f*std::log2(hz/440.f):-1.f;}
};
struct LocalPeak:SpectralPeak {
    float q{},prominence{};
};
vector<LocalPeak> detectPeaks(std::span<const float> db,float step,int limit,float low=20,float high=20000);
struct StereoBand {
    float correlation{},sideShare{},level{-160};
};
// Runs on the presentation thread. The sound thread only fills ScopeBlock.
class Analyzer {
    struct Data;
    std::unique_ptr<Data> p;
public:
    enum Trace {Pre,Post,Other};
    enum Mode {Stereo,Mid,Side,Left,Right};
    enum Window {Hann,BlackmanHarris,FlatTop,Rectangular};
    Analyzer();
    ~Analyzer();
    void configure(int rate,int fftSize,int window);
    void clear();
    bool push(const ScopeBlock&,std::span<const Frame> master);
    void compute(int mode,bool pre=true);
    int size()const;
    int filled()const;
    bool aligned()const;
    Frame recent(int age)const;
    float blockPeak(int trace)const;
    float level(int trace,float hz,bool smooth=true)const;
    SpectralPeak peak(int trace,float low=20,float high=20000)const;
    vector<LocalPeak> resonances(int trace,int limit=12,float low=20,float high=20000)const;
    StereoBand stereo(float low,float high)const;
};
}
