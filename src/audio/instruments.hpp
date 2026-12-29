#pragma once
#include "model.hpp"

namespace ml {
Device polyDefinition();
Device arpDefinition();
namespace synth {
enum ParamIndex {
    ShapeA, PitchA, FineA, LevelA, ShapeB, PitchB, FineB, LevelB,
    Sub, Noise, PM, Unison, Detune, Spread, Mode, Glide,
    Cutoff, Resonance, Filter, Depth, TrackAmount, Drive,
    Attack, Decay, Sustain, Release, EnvAttack, EnvDecay, EnvSustain, EnvRelease,
    Lfo, Rate, Sync, Vibrato, Sweep, Tremolo, Bend, Velocity, Level, Voices, Pressure, Wheel, Motion, Pan, Count
};
static_assert(Count<=maxParams);
constexpr int maxVoices=32,maxUnison=6;
inline constexpr float beats[]={0,16,8,4,2,1.5f,1,.75f,2.f/3,.5f,1.f/3,.25f,1.f/6,.125f};
inline constexpr const char* divisions[]={"Hz","4/1","2/1","1/1","1/2","1/4.","1/4","1/8.","1/4 T","1/8","1/8 T","1/16","1/16 T","1/32"};
const vector<Text>& patches();
void load(Slot&,int index);
float wave(float shape,float phase,float hz=80,int sampleRate=48000);
const char* waveform(int n);
}
namespace arp {
enum Index {Pattern,Rate,Gate,Octaves,Swing,Transpose,Chord,Velocity,Accent,Chance,Repeats,Latch,Restart,Offset,Count};
inline constexpr int maxHeld=128;
const char* style(int i);
const char* harmony(int i);
}
class Synth {
    struct State;
    std::unique_ptr<State> state;
public:
    explicit Synth(int rate);
    ~Synth();
    void reset();
    void play(const Slot&,std::span<Frame>,const MidiBuffer&,int offset,double tempo);
    int voices()const;
};
class Arpeggiator {
    struct State;
    std::unique_ptr<State> state;
public:
    explicit Arpeggiator(int rate);
    ~Arpeggiator();
    void reset();
    void play(const Slot&,MidiBuffer&,int64_t start,int frames,const Timebase&);
};
vector<int> arpOrder(const Slot&,std::span<const int> keys,int count);
Clip bakeArp(const Clip&,const Slot&,const Timebase&,double start=0);
}
