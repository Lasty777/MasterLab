#pragma once
#include "render.hpp"

namespace ml {
constexpr int pitchRate=100;
struct PitchDot {
    float pitch{},confidence{},level{-160};
};
struct TuneNote {
    int first{},last{}; // 10 ms boundaries, end exclusive.
    float center{},target{},level{-160},confidence{};
    bool manual{},bypass{};
    double start()const{return first/double(pitchRate);}
    double end()const{return last/double(pitchRate);}
};
struct TuneOptions {
    Tonality key;
    float strength{100},flatten{15},glide{45},transpose{},formants{};
    float reference{440},gate{-54},certainty{70},minimum{70};
    bool preserve{true};
    int range{},channel{};
    float offset()const{return 12.f*std::log2(reference/440.f);}
    void constrain();
    float nearest(float center)const;
};
struct TuneMap {
    shared_ptr<Source> src;
    Path file;
    int stream{};
    double offset{},duration{},speed{1};
    bool reverse{};
    TuneOptions opt;
    vector<TuneNote> notes;
    bool valid()const;
    bool fits(const Clip&)const;
    Clip original(Clip c)const;
};
struct PitchStudy {
    TuneMap map;
    vector<PitchDot> dots;
    struct Value {float shift{},mix{};};
    vector<Value> curve;
    Value at(double seconds)const;
    void detect();
    void correct();
    void snap(bool manual=false);
    int guide(const Track&,double start,const Timebase& timing);
    bool split(int index,double seconds);
    bool join(int index);
    void move(int index,float pitch);
    Clip midi(const Clip&,const Timebase& timing,bool expression)const;
};
PitchStudy studyPitch(const Clip&,TuneOptions opt={},bool reopen=true,const Progress& cb={});
Clip bakeTuning(const Clip&,const PitchStudy&,const Paths&,const Path& folder,const Progress& cb={});
struct TunePreview {
    shared_ptr<Source> before,after;
    double start{},end{};
};
TunePreview auditionTuning(const PitchStudy&,Range window,const Paths&,const Progress& cb={});
}
