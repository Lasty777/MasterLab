#pragma once
#include "../model.hpp"

namespace ml::ride {
enum class Mode {Balance,Follow,Duck};
struct Options {
    Mode mode{Mode::Balance};
    bool automatic{true};
    float target{-22},floor{-52},up{7},down{10},amount{78};
    float speed{340},hold{180},guide{55},protect{70},headroom{-2},precision{.10f};
    bool operator==(const Options&)const=default;
    void constrain();
    void preset(int index);
};
struct Bin {
    float power{},peak{},air{},guide{};
};
struct Analysis {
    Id bus{},guide{};
    int rate{},step{};
    double start{},end{},length{};
    vector<Bin> bins;
    double seconds(int index)const{return std::min(end,start+(index+.5)*step/rate);}
};
struct PointData {
    float before{-160},reference{-160},change{},activity{};
};
struct Result {
    vector<PointData> points;
    Lane correction;
    float target{},baseline{},reference{},spreadIn{},spreadOut{},boost{},cut{};
    double activeSeconds{};
    bool silent{},noGuide{};
    bool ready()const{return !silent&&!noGuide&&!correction.points.empty();}
};
Analysis analyze(Project project,Id bus,Id guide,double start,double end,const Paths&,const Progress& cb={});
Result design(const Analysis& scan,const Options&,const Progress& cb={});
// The generated lane is additive in dB. The ordinary fader, its automation
// and MIDI mapping are deliberately left in place.
void apply(Bus&,const Analysis&,const Result&);
}
