#pragma once
#include "../model.hpp"
#include <unordered_map>

namespace ml::mpe {
// A gesture uses the note's own duration, independent of tempo or device rate.
enum Axis {Pitch,Slide,Pressure,Count};
inline constexpr int maxPoints=4096,channels=15;
inline constexpr float span=48;
constexpr float centre(int axis){return axis==Slide?64.f:0.f;}
constexpr float low(int axis){return axis==Pitch?-span:0.f;}
constexpr float high(int axis){return axis==Pitch?span:127.f;}
constexpr int control(int axis){return axis==Pitch?pitchBend:axis==Pressure?channelPressure:74;}
constexpr int axisOf(int cc){return cc==pitchBend?Pitch:cc==channelPressure?Pressure:cc==74?Slide:-1;}
int encode(int axis,float value);
float decode(int axis,int value);
const char* title(int axis);
struct Point {
    double phase{};
    float value{},bend{};
    bool operator==(const Point&)const=default;
};
using Lane=vector<Point>;
struct Gesture {
    std::array<Lane,Count> lines;
    bool empty()const{return lines[0].empty()&&lines[1].empty()&&lines[2].empty();}
    float at(int axis,double phase)const;
    void normalize();
    int set(int axis,Point point,double tolerance=1.e-8);
    bool operator==(const Gesture&)const=default;
};
void crop(Note& note,double from,double to);
void replace(Note&,Gesture);
void simplify(Lane& points,float tolerance);
void fromMidi(Note&,const Controllers&,double first,double last,int range=48);
struct Plan {
    std::unordered_map<Id,uint8_t> member;
    int overflow{};
    bool active{};
    void build(const Track&,const Timebase&,bool force=false);
    int channel(Id note)const{
        auto it=member.find(note);return it==member.end()?0:it->second;
    }
};
// Carry notes across a seek and put expression updates on a clock referenced
// to the actual note onset. Work in a fixed-size buffer on the audio thread.
void emit(MidiBuffer&,const Note&,int channel,int velocity,int64_t on,int64_t off,int64_t head,
          int count,int rate,const Timebase&,bool seek);
struct Touch {
    float pitch{},ratio{1},slide{},pressure{};
    bool set(const MidiEvent& e){
        switch(e.status&240){
            case 224:pitch=decode(Pitch,(e.value<<7)|e.key);ratio=std::exp2(pitch/12);return true;
            case 176:if(e.key==74){slide=(int(e.value)-64)/64.f;return true;}return false;
            case 208:pressure=e.key/127.f;return true;
            default:return false;
        }
    }
};
}
