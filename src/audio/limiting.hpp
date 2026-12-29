#pragma once
#include "model.hpp"
#include "tap.hpp"
namespace ml::limiting {
enum Index {Input,Ceiling,Release,Ahead,TruePeak,Adaptive,Knee,Hold,PeakLink,ReleaseLink,MidSide,Clip,Lift,Threshold};
constexpr int presets=8;
const char* name(int i);
void preset(Slot&,int index);
Device definition();
int latency(const Slot&,int rate);
class Processor {
    struct State;
    std::unique_ptr<State> state;
public:
    Processor(const Slot&,int sr);
    ~Processor();
    bool matches(const Slot&)const;
    void reset();
    float process(const Slot&,std::span<Frame>,ScopeBlock*);
};
}
