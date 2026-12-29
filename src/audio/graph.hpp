#pragma once
#include "dsp.hpp"
#include "recording.hpp"

namespace ml {
struct MidiWires;
struct Launch {
    Id track{},clip{};
    double start{};
    bool stop{};
    double until{std::numeric_limits<double>::infinity()};
};
struct Monitor {
    enum class Mode {Master,Bypass,Diff,Reference,CodecDiff};
    enum class Channel {Stereo,Mono,Side,L,R,Swap};
    Mode mode{Mode::Master};
    Channel channel{Channel::Stereo};
    float gainDb{-6},matchDb{};
    double tail{};
    bool metronome{},dim{},mute{},match{},audition{};
    Id armed{},motionBus{};
    vector<Launch> session;
    vector<Id> pfl;
    bool privateClick{},hardware{};
    RecordRun recording;
    int threads{-1}; // -1 uses the preference, zero selects an automatic limit.
};
struct Levels {
    std::array<float,maxTracks+maxGroups+maxReturns> gain{};
    std::array<Id,maxTracks+maxGroups+maxReturns> id{};
    int count{};
    std::array<BandLevels,16> bands{};
    int multi{};
    MotionMeters motion;
    void add(const Rack& rack){
        rack.meters(bands,multi);
    }
    float reduction{},left{},right{},input{},underrun{},cue{};
};
struct AudioBlock {
    std::array<Frame,blockMax> before{},master{},listen{},cue{},cueClick{};
    Levels levels;
    bool ok{true};
};
class MixGraph {
    struct Impl;
    std::unique_ptr<Impl> p;
public:
    MixGraph(const Project&,const Monitor&,bool offline,const MixGraph* previous=nullptr);
    ~MixGraph();
    MixGraph(const MixGraph&)=delete;
    int rate()const;
    int concurrency()const;
    int latency()const;
    // The address stays valid for this offline graph's lifetime. Each
    // render overwrites the block. The lag is local to this output,
    // before its parent groups, returns and master have been applied.
    struct ChannelOutput {Id id;int lag;const Frame* signal;};
    vector<ChannelOutput> outputs()const;
    double duration()const;
    double beat()const;
    const Monitor& monitor()const;
    const MotionEngine& motionAt(Id channel,int& inputDelay)const;
    void reset();
    void wrap();
    void routeMidi(MidiWires&,int64_t at,int n)const;
    void render(int64_t at,int n,AudioBlock& output,const MidiBuffer* keyboard=nullptr,ScopeBlock* scope=nullptr);
};
void preparePlugins(Project&,const Paths&,bool clone,bool offline);
void enableFloatMode();
}
