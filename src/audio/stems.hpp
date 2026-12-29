#pragma once
#include "model.hpp"

namespace ml {
enum class StemMode {Vocals,Four,Six,MidSide,Transients,Bands};
struct StemOptions {
    StemMode mode{StemMode::Vocals};
    bool reconstruct{true};
    int threads{2};
    float low{180},high{3500};
};
struct Stem {string name;shared_ptr<Source> src;};
inline bool usesModel(StemMode mode){return int(mode)<=int(StemMode::Six);}
vector<string> stemNames(StemMode);
bool modelInstalled(const Paths&);
vector<Stem> separateClip(const Clip&,const Paths&,StemOptions,const Progress& cb={});
}
