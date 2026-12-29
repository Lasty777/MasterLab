#pragma once
#include "common.hpp"
namespace ml {
inline constexpr int midiOutputCount=4;
enum class SyncMode {Off,Clock,Start,Position};
struct MidiDestination {
    string name;
    SyncMode sync{};
    float shift{}; // ms relative to predicted audio presentation
    bool operator==(const MidiDestination&)const=default;
};
using MidiDestinations=std::array<MidiDestination,midiOutputCount>;
using MidiSwitches=std::array<bool,midiOutputCount>;
// A project stores a numbered bus only. Device names and permissions never
// come from the project, even when it contains a template or an imported track.
struct MidiRoute {
    int port{-1},channel{},transpose{};
    bool hardwareOnly{},mpe{};
    bool enabled()const{return port>=0&&port<midiOutputCount&&channel>=0&&channel<16;}
    bool conflicts(const MidiRoute& other)const{
        return enabled()&&other.enabled()&&port==other.port&&(mpe||other.mpe||channel==other.channel);
    }
    bool operator==(const MidiRoute&)const=default;
};
using MidiSendMessage=std::function<bool(const MidiEvent&)>;
using MidiConnect=std::function<MidiSendMessage(string_view)>;
struct MidiOutputStatus {
    bool open{},failed{};
    unsigned sent{},pending{},underruns{};
    double last{};
};
}
