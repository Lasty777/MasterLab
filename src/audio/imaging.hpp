#pragma once
#include "common.hpp"
namespace ml {
// A display-only meter. All averaging is tied to sample positions rather than paint rate.
class StereoMeter {
public:
    struct Stats{
        double left{},right{},cross{};
        float peakL{},peakR{};
        int64_t count{};
        float rmsL()const{return float(std::sqrt(left/std::max<int64_t>(1,count)));}
        float rmsR()const{return float(std::sqrt(right/std::max<int64_t>(1,count)));}
        float mid()const{return float(std::sqrt(std::max(0.,left+right+2*cross)/(4*std::max<int64_t>(1,count))));}
        float side()const{return float(std::sqrt(std::max(0.,left+right-2*cross)/(4*std::max<int64_t>(1,count))));}
        float correlation()const{return validPair()?clamp(float(cross/std::sqrt(left*right)),-1.f,1.f):0.f;}
        float sidePercent()const{return valid()?clamp(float(50.*(1.-2.*cross/(left+right))),0.f,100.f):0.f;}
        float monoDb()const{return valid()?toDb(float(std::sqrt(clamp(.5+cross/(left+right),0.,1.)))):-160.f;}
        float rms()const{return count>0?float(std::sqrt((left+right)/(2*count))):0.f;}
        float balance()const{return valid()?float((right-left)/(left+right)):0.f;}
        bool valid()const{return count>0&&left+right>count*1.e-14;}
        bool validPair()const{return count>0&&left>count*1.e-14&&right>count*1.e-14;}
        void add(Frame);
        void include(const Stats&);
    };
    static constexpr int bins=121,points=600;
    using Polar=std::array<float,bins>;
    static int bin(Frame);
    static Frame components(Frame f,bool ms){return ms?Frame{f.mid(),f.side()}:f;}
    void reset(int sampleRate);
    void push(std::span<const Frame>);
    Frame sample(int age)const;
    int trigger(int frames,bool ms)const;
    int available()const{return filled;}
    int rate()const{return sr;}
    int elapsed()const{return head;}
    int saved()const{return historySize;}
    // History contains 600 cells of 20 ms, newest cell first.
    const Stats& history(int age)const;
    Stats window(int ms)const;
    Polar polar(int ms)const;
private:
    struct Slice {
        Stats value;
        Polar angles{};
    };
    vector<Frame> data;
    vector<Slice> slices;
    int sr{48000},index{},filled{},clock{},head{},historySize{};
};
}
