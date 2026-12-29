#pragma once
#include "common.hpp"

namespace ml {
struct AudioOptions;
struct IOCheck {
    int rate{};
    double applied{};         // round trip already removed by the capture path, in frames
    std::array<double,3> residual{};
    double correction{},spread{}; // ms
    float correlation{},peakDb{};
    bool inverted{};
    double measuredMs()const{return 1000.*applied/rate-correction;}
};
struct IOProbe {
    int rate{};
    std::array<int,3> start{};
    int length{};
    vector<float> send;
    explicit IOProbe(int rate);
    IOCheck detect(std::span<const float> received,double applied=0,const Progress& cb={})const;
};
// No disk capture, monitoring, plug-ins or hardware setting changes. Only
// called from the confirmed local loopback test in audio preferences.
IOCheck measureIO(AudioOptions device,int rate,bool rightOut,bool rightIn,const Progress& cb={});
}
