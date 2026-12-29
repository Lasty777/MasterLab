#pragma once
#include "model.hpp"
#include <deque>
namespace ml {
// A volatile journal of played notes. Editor previews and audio input never enter it.
class MidiCapture {
    struct Played {
        double clock{},position{},release{-1};
        int key{},velocity{};
        uint8_t releaseVelocity{};
        int member{};
        shared_ptr<const mpe::Gesture> gesture;
    };
    std::deque<Played> notes;
    Id id{};
    bool onTimeline{};
    static constexpr int limit=4096;
    static constexpr double window=300;
public:
    Id track()const{return id;}
    int size()const{return int(notes.size());}
    bool available(double clock)const;
    void clear();
    void begin(Id track,int key,int velocity,double clock,double position,bool running,int member=0);
    void end(int key,double clock,uint8_t releaseVelocity=0,int member=0,shared_ptr<const mpe::Gesture> gesture={});
    void releaseAll(double clock);
    double estimatedTempo(double fallback)const;
    Clip clip(double clock,double cursor,const Timebase&)const;
    Clip clip(double clock,double cursor,double bpm,Signature signature={})const{
        return clip(clock,cursor,Timebase(bpm,signature));
    }
};
}
