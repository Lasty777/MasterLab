#pragma once
#include "common.hpp"

namespace ml {
enum class ListenProfile:int {Flat,Headphones,Nearfield,Pocket,Voice,Bass,Count};
const char* profileName(ListenProfile);
string profileHint(ListenProfile);
struct RoomSettings {
    ListenProfile profile{ListenProfile::Flat};
    float crossfeed{38},cueDb{-12},mix{};
    bool privateClick{true};
    bool operator==(const RoomSettings&)const=default;
};
// Each port carries one or two independent stereo pairs in a device frame.
// The host only uses the selected pairs. Extra channels must remain silent.
struct AudioPort {
    int channels{2},main{},cue{-1};
    int frameBytes()const{return channels*int(sizeof(float));}
    bool valid()const;
    void pack(std::span<float> output,std::span<const Frame> mix,std::span<const Frame> headphones={})const;
    void extract(std::span<Frame> output,std::span<const float> input)const;
};
struct AudioBlock;
class ListeningRoom {
    struct Filter {
        Frame lo[2]{},hi[2]{};
        std::array<Frame,64> past{};
        int index{},delay{};
        float hp{},lp{};
        ListenProfile kind{ListenProfile::Flat};
        void set(ListenProfile profile,int rate);
        Frame apply(Frame v,float amount);
    } current,prior;
    int rate{},fade{},length{};
    float gain{},blend{},amount{};
public:
    void apply(AudioBlock&,int frames,int rate,const RoomSettings&,bool dual,bool muted=false);
};
}
