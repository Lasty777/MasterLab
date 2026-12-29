#pragma once
#include "model.hpp"

namespace ml::fade {
enum class Mode {In,Join,Out};
struct Options {
    Mode mode{Mode::Join};
    float lengthMs{50},shiftMs{};
    bool slide{},linked{true};
    Curve a{Curve::EqualPower},b{Curve::EqualPower};
    float bendA{},bendB{};
    bool operator==(const Options&)const=default;
};
struct Bounds {
    double left{},right{},middle{};
    double maximum()const{return std::max(0.,right-left);}
};
struct Preview {
    Clip a,b;
    double from{},to{};
    float peak{},correlation{},rms{};
    bool valid{},measured{};
    double length()const{return to-from;}
};
bool available(const Clip&);
Bounds bounds(const Clip& a,const Clip& b,const Options&,int rate);
Options initial(const Clip& a,const Clip& b,Mode mode,int rate);
Preview prepare(const Clip& a,const Clip& b,const Options&,const Timebase&,int rate);
void measure(Preview&,Mode,int rate);
Curve suggest(const Preview&);
void commit(Track&,const Preview&,Mode);
double zero(const Clip&,double at,int rate,double radius=.01);
Frame source(const Clip&,double absolute);
bool paired(const Clip&,const Clip&,int rate);
}
