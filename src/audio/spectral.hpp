#pragma once
#include "model.hpp"
#include "tap.hpp"

namespace ml::spectral {
enum Index {Mode,Depth,Threshold,Range,Attack,Release,Low,High,Precision,Tilt,FocusHz,FocusGain,FocusQ,Link,Channel,Contrast};
enum Task {Tame,Unmask,Compress,Lift,Clean,Count};
inline constexpr int sizes[]={512,1024,2048,4096,8192,16384};
inline int size(const Slot& m){
    int n=m.resolution;
    return n>=512&&n<=16384&&!(n&(n-1))?n:2048;
}
const char* title(int task);
const char* description(int task);
Device definition();
constexpr int presets=8;
const char* presetName(int index);
void preset(Slot&,int index);
class Dynamics {
    struct State;
    std::unique_ptr<State> state;
public:
    Dynamics(const Slot&,int rate);
    ~Dynamics();
    void reset();
    float process(const Slot&,std::span<Frame>,const Frame* side,ScopeBlock*);
};
}
