#pragma once
#include "common.hpp"
#include <complex>
#include <map>

namespace ml {
class InterSample {
    static constexpr int taps=24;
    alignas(32) std::array<Frame,taps*2> past{};
    alignas(32) float kernel[3][taps]{};
    int head{};
public:
    InterSample();
    static constexpr int delay=taps/2;
    void reset(){past.fill({});head=0;}
    inline std::array<Frame,4> phases(Frame x) {
        if(--head<0)head=taps-1;
        past[head]=past[head+taps]=x;
        const auto* signal=past.data()+head;
        auto y=signal[delay];
        Frame a{},b{},c{};
        for(int i=0;i<taps;++i){
            a+=signal[i]*kernel[0][i];b+=signal[i]*kernel[1][i];c+=signal[i]*kernel[2][i];
        }
        return {y,a,b,c};
    }
    inline float peak(Frame x,int* phase=nullptr) {
        auto z=phases(x);
        float y=z[0].peak(),l=z[1].peak(),m=z[2].peak(),r=z[3].peak();
        auto best=std::max({y,l,m,r});
        if(phase)*phase=best==y?0:best==l?1:best==m?2:3;
        return best;
    }
};
struct Report {
    float integrated{-160}, shortTerm{-160}, momentary{-160}, loudnessRange{}, maxShort{-160}, maxMomentary{-160};
    float truePeak{-160}, samplePeak{-160}, rms{-160}, correlation{}, dc{}, crest{};
    float peakL{-160},peakR{-160};
    uint64_t overs{},samples{},peakQuarter{};
    double seconds{};
    bool valid()const {return integrated>-100;}
};
struct HistoryPoint {
    float momentary{},shortTerm{},peak{-160};
    float samplePeak{-160},rms{-160},correlation{},balance{},dc{};
    uint64_t peakQuarter{},sampleFrame{};
    uint32_t overs{};
    float dcL{},dcR{};
};
class KWeighting {
    struct Filter {
        double b0{},b1{},b2{},a1{},a2{},s1[2]{},s2[2]{};
        double run(double x,int ch) {
            double y=b0*x+s1[ch];s1[ch]=b1*x-a1*y+s2[ch];s2[ch]=b2*x-a2*y;return y;
        }
    };
    Filter shelf,hp;
public:
    explicit KWeighting(int rate);
    double energy(Frame x){
        auto left=hp.run(shelf.run(x.l,0),0),right=hp.run(shelf.run(x.r,1),1);
        return left*left+right*right;
    }
};
class Meter {
    KWeighting weight;
    InterSample tp;
    int rate{},tick{},counter{};
    uint64_t samples{},overs{},tpAt{},intervalAt{};
    struct Boundary {
        double l{},r{},ll{},rr{},lr{};
        uint64_t count{},overs{};
    } prior;
    float sampleMax{};
    uint64_t sampleFrame{};
    double sumL{},sumR{},sumLL{},sumRR{},sumLR{},sumWeighted{};
    float tpMax{},lMax{},rMax{},intervalPeak{};
    double rolling[30]{};
    size_t ticks{};
    struct LoudnessPool {
        struct Bin {
            vector<double> powers;
            double sum{},lo{std::numeric_limits<double>::max()},hi{};
            size_t above(double gate)const;
            double at(double gate,size_t index)const;
        };
        std::map<int,Bin> bins;
        double sum{};
        size_t count{};
        void add(double energy);
        double mean()const{return count?sum/double(count):0.;}
        double integrated()const;
        float range()const;
    };
    LoudnessPool blocks,shortBlocks;
    bool keepHistory;
    vector<HistoryPoint> trace;
    float moment{-160},shortLu{-160},maxM{-160},maxS{-160};
    void step(double mean,bool padding=false);
    void point();
    void measured(float peak,uint64_t quarter);
    void intersample(Frame x,uint64_t at);
public:
    explicit Meter(int sampleRate=48000,bool keepHistory=true);
    void add(std::span<const Frame>);
    Report read(bool includeRange=false) const;
    Report finish(vector<HistoryPoint>* historyOut=nullptr) const &;
    Report finish(vector<HistoryPoint>* historyOut=nullptr) &&;
    const vector<HistoryPoint>& history() const { return trace; }
};
class Spectrum {
public:
    static constexpr int size=4096, bins=size/2+1;
    Spectrum();
    void compute(std::span<const Frame> signal,int mode=0);
    float value(float freq,int rate) const;
    const std::array<float,bins>& db() const {return values;}
private:
    std::array<float,bins> values{};
    std::array<float,size> window{};
    std::array<int,size> reverse{};
    std::array<std::complex<float>,size/2> factors{};
    std::array<std::complex<float>,size> data{};
    void transform();
};
}
