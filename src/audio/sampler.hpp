#pragma once
#include "model.hpp"

namespace ml {
class Sampler {
    struct Data;
    std::unique_ptr<Data> data;
public:
    explicit Sampler(int rate);
    ~Sampler();
    void render(const Track&,Frame* destination,int count,const MidiBuffer&);
    void reset();
};

inline constexpr int maxSlices=92;
vector<double> slicePoints(const Clip& c,std::span<const double> hits,int count,double minGap);
Track sliceToPads(const Clip& c,const Timebase& timing,std::span<const double> points,int root=36);
}
