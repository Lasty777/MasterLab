#pragma once
#include "model.hpp"

namespace ml {
constexpr int impulseLatency=128;
constexpr int divisionCount=18;
const char* divisionName(int index);
float delayMilliseconds(float division,float freeMs,double bpm);
Text impulseName(int index);
double rackTail(const Bus&,double bpm);
double effectTail(const Project&,bool full=false);
shared_ptr<Source> impulseSource(const Impulse&);
std::pair<double,double> impulseRange(const Impulse&,const Source&);
vector<Frame> impulseWave(const Impulse&,int rate);

class PartitionedIR {
    struct State;
    std::unique_ptr<State> s;
public:
    PartitionedIR(std::span<const Frame>);
    ~PartitionedIR();
    void reset();
    void process(std::span<Frame> data);
};
class SpaceProcessor {
    struct State;
    std::unique_ptr<State> s;
public:
    SpaceProcessor(const Slot&,int rate);
    ~SpaceProcessor();
    void reset();
    bool matches(const Slot&,int rate)const;
    void process(const Slot&,std::span<Frame>,double bpm,const Frame* side);
};
}
