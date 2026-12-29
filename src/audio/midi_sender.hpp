#pragma once
#include "midi_route.hpp"
#include "timing.hpp"

namespace ml {
struct MidiSource {
    Id track{};
    uint64_t revision{};
    const MidiBuffer* events{};
    int transpose{};
    bool mpe{};
};
using MidiChannels=std::array<MidiSource,16>;
// Non-owning views of the graph's sorted events, valid through this render call.
struct MidiWires {
    std::array<MidiChannels,midiOutputCount> outputs{};
    int64_t at{};
    int size{},rate{};
    double beat{};
    bool sync{};
    const Timebase* timing{};
};
struct MidiPackets {
    std::array<MidiEvent,16*maxEvents+128> data;
    int count{};
    void add(int sample,uint8_t status,uint8_t key=0,uint8_t value=0){
        if(count<int(data.size()))data[count++]={sample,status,key,value};
    }
};
class MidiSequencer {
    struct Stamp {
        Id track{};
        uint64_t revision{};
        int transpose{};
        bool mpe{};
        bool operator==(const Stamp&)const=default;
    };
    std::array<Stamp,16> previous{};
    bool running{};
    int64_t next{};
public:
    void process(MidiPackets&,const MidiWires&,int port,SyncMode);
};
// A separate bounded sender per device. The audio thread queues events and
// publishes a wall-clock anchor only once the audio device starts playback.
class MidiOutputs {
    struct Port;
    std::array<std::unique_ptr<Port>,midiOutputCount> ports;
    bool connected{};
    double epoch{};
public:
    MidiOutputs();
    ~MidiOutputs();
    void configure(const MidiDestinations&,const MidiSwitches&,const MidiConnect& opener={});
    bool active()const{return connected;}
    MidiOutputStatus status(int port)const;
    void stop();
    void schedule(const MidiWires&,double before);
    void anchor(double at);
    void adjust(double at);
    double extra()const;
};
}
