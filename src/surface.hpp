#pragma once
#include "model.hpp"

namespace ml::surface {
constexpr int capacity=256, bankSize=8, pages=(maxTracks+bankSize-1)/bankSize;
enum class Kind {CC,Note,Key};
enum class Mode {Direct,Pickup,Twos,Offset,Sign};
enum class Place {Bank,Track,Selected,Master,Group,Return};
enum class Command {
    PlayPause,Play,Stop,Home,Loop,Click,Tap,Marker,Previous,Next,
    Scene,Slot,StopTrack,StopAll,Arrange,Back,Forward,
    Select,Mute,Solo,Bypass,Mono,Dim,ListenMono,Swap,
    Volume,Pan,Width,Trim,Send,Macro,Cross,
    Count
};
const char* title(Command);
const char* modeName(Mode);
constexpr int lastPlace=int(Place::Return);
constexpr int keyCount=58; // 0..9, A..Z, keypad 0..9, F13..F24
struct Input {
    Kind kind{Kind::CC};
    int number{},channel{1}; // 1-based MIDI, 0/1 = unmodified / Shift for computer keys
    bool valid()const;
    bool operator==(const Input&)const=default;
};
struct Mapping {
    Input source;
    Command command{Command::Volume};
    Place place{Place::Bank};
    int index{},argument{};
    Mode mode{Mode::Pickup};
    float low{},high{1};
    int steps{127};
    bool continuous()const{return command>=Command::Volume;}
    bool strip()const;
    int positions()const;
    int arguments()const;
    bool valid()const;
    Id resolve(const Project&,Id selected,int page)const;
    bool operator==(const Mapping&)const=default;
};
struct Profile {
    bool enabled{};
    vector<Mapping> items;
    int find(Input)const;
    bool set(Mapping,int replace=-1);
    // Expand eight adjacent faders, pads or buttons atomically.
    bool fill(Mapping,int count);
};
struct Move {
    bool trigger{},waiting{};
    float value{};
};
struct Tracker {
    int previous{-1};
    Id destination{};
    float last{-10};
    bool down{};
    Move feed(const Mapping&,Id,int value,float normalized);
};
}
