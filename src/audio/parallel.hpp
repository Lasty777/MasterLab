#pragma once
#include "dsp.hpp"
#include "quality.hpp"

namespace ml {
inline int crossoverSize(int rate){
    return rate<=24000?1025:rate<=48000?2049:rate<=96000?4097:8193;
}
struct ParallelUnit {
    struct State;
    shared_ptr<State> memory;
    Branches layout;
    BandLevels meter;
    int rate{},pre{},latency{};
    std::array<Rack,4> lanes;
    std::array<shared_ptr<const FirKernel>,3> filters;
    std::array<std::array<Frame,blockMax>,4> audio;
    vector<Rack::Modulation> bindings;
    ParallelUnit(const Bus&,const Slot&,int rate,const ParallelUnit* previous,int upstream);
    void reset();
    float reduction()const;
    bool process(const Bus&,const Slot&,std::span<Frame>,BlockContext,
                 const vector<std::pair<Id,const Frame*>>* inputs);
};
}
