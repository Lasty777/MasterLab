#pragma once
#include "render.hpp"

namespace ml {
enum class PhaseChannel {Auto,Mid,Left,Right,Side};
struct PhaseScan {
    PhaseChannel channel{PhaseChannel::Auto};
    double window{25}; // max lag in ms, up to 250
    bool fractional{true};
};
struct PhaseSignals {
    static constexpr double limit=12.;
    shared_ptr<Source> a,b;
    int rate{},padding{},length{};
    double start{},baseMs{},oldMs{};
    bool basePolarity{},oldPolarity{};
};
struct PhaseResult {
    PhaseChannel channel{};
    int margin{},strongest{};
    vector<float> curve;
    double lag{},delayMs{};
    float coefficient{},runnerUp{};
    bool invert{},boundary{},confident{},outside{};
    double at(double samples)const;
    double fit(bool fractional)const;
};
struct PhasePreview {shared_ptr<Source> before,after;};
PhasePreview previewPhase(const PhaseSignals&,double delay,bool inverted,const Progress& cb={});
PhaseSignals phaseSignals(Project,Id reference,Id moving,const Paths&,Range,const Progress& cb={});
PhaseResult measurePhase(const PhaseSignals&,PhaseScan,const Progress& cb={});
inline float phaseComponent(Frame s,PhaseChannel ch){
    return ch==PhaseChannel::Left?s.l:ch==PhaseChannel::Right?s.r:ch==PhaseChannel::Side?s.side():s.mid();
}
}
