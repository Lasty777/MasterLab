#pragma once
#include "model.hpp"

namespace ml {
enum class RecordSource {Auto,Audio,Midi,Master,Multi};
enum class RecordChannels {Stereo,Left,Right,Mono};
enum class RecordSpan {Free,Punch,Loop};
struct RecordOptions {
    RecordSource source{};
    RecordChannels channels{};
    RecordSpan range{};
    int bars{};
    float gain{};
    bool monitor{},replace{};
};
// One producer and one consumer. The master tap writes from the mix thread to
// disk, input monitoring from the capture thread into the mix. Neither path
// allocates or waits on the other while rendering.
namespace card {class Input;}
class RecordFeed {
    vector<Frame> data;
    alignas(64) std::atomic<uint64_t> head{};
    alignas(64) std::atomic<uint64_t> tail{};
public:
    std::atomic<bool> go{},overflow{};
    shared_ptr<card::Input> direct;
    // Only the calibration job uses a bounded in-memory tap instead of a file.
    shared_ptr<vector<float>> probe;
    int graphLatency{}; // published once, before go
    explicit RecordFeed(size_t capacity=131072);
    size_t available()const;
    size_t push(std::span<const Frame> in);
    size_t pop(std::span<Frame> out,bool mix=false);
};
struct InputTake {
    int index{};
    InputAssignment route;
    bool create{};
    Path file;
    shared_ptr<RecordFeed> monitor;
    string name()const;
    void validate(int channels)const;
    float extract(std::span<const float> interleaved,int channels,std::span<Frame> dest)const;
};
using ListenInputs=std::array<bool,maxInputs>;
vector<InputTake> planInputs(const Project&,const ListenInputs&,int block,bool loop);
void attachInputs(Project&,const vector<InputTake>&);
struct RecordRun {
    double start{},end{},lead{};
    Id inputTrack{},replaceTrack{};
    bool loop{},print{};
    shared_ptr<RecordFeed> feed;
    bool active{};
    vector<InputTake> inputs;
    RecordFeed* listen(Id id)const{
        if(!id||print)return nullptr;
        if(inputTrack==id)return feed.get();
        for(auto& input:inputs)if(input.route.track==id)return input.monitor.get();
        return nullptr;
    }
    int index(Id track)const{
        for(size_t i=0;i<inputs.size();++i)if(inputs[i].route.track==track)return int(i);
        return -1;
    }
    // Unwrapped timeline of the post-PDC master. Excludes the count-in,
    // microphone offset, control room gain and metronome.
    void tap(int64_t at,int rate,std::span<const Frame> samples)const;
    int64_t length(int rate)const{return frames(end,rate)-frames(start,rate);}
};
float inputStage(std::span<Frame> in,RecordChannels channels,float gain);
inline constexpr size_t takeLimit=1024;
void addTake(Track&,Clip take);
Id promoteTake(Track&,const Clip&,double from,double to,const Timebase& bpm,double crossfade=0);
struct AddedTakes {
    Id selected{};
    int passes{};
    bool truncated{};
};
AddedTakes placeRecording(Track&,Clip,const RecordRun&,const Timebase& bpm,int sr,bool replace);
}
