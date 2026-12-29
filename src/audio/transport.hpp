#pragma once
#include "graph.hpp"
#include "replay.hpp"
#include "direct.hpp"
#include "monitoring.hpp"
#include <condition_variable>
#include <SDL3/SDL.h>

namespace ml {
struct AudioOptions {
    string output,input;
    int block{512},periods{3};
    double recordOffset{};
    string cueOutput;
    int mainPair{},cuePair{-1},inputPair{-1};
    RoomSettings room;
    card::Descriptor asio;
    bool nativeBuffer{true},compensateIO{true};
    int threads{};
    const string& inputName()const{return asio?asio.name:input;}
    const string& outputName()const{return asio?asio.name:output;}
    bool dual()const{return cuePair>=0;}
    bool separate()const{return dual()&&!asio&&!cueOutput.empty()&&cueOutput!=output;}
    bool sameDevices(const AudioOptions& o)const{
        return ((!asio&&!o.asio)||asio==o.asio)&&nativeBuffer==o.nativeBuffer&&compensateIO==o.compensateIO&&
            output==o.output&&input==o.input&&block==o.block&&periods==o.periods&&
            mainPair==o.mainPair&&cuePair==o.cuePair&&cueOutput==o.cueOutput&&inputPair==o.inputPair;
    }
    bool operator==(const AudioOptions&)const=default;
};
struct DeviceInfo {string name;int rate{},samples{},channels{};};
vector<DeviceInfo> devices(bool capture);
struct VisualBlock:ScopeBlock {
    WorkProfile times;
    int count{};
    Levels levels;
    std::array<Frame,blockMax> master;
};
class Transport {
    struct Impl;
    std::unique_ptr<Impl> p;
public:
    Transport();
    ~Transport();
    void configure(const AudioOptions&);
    void outputs(const MidiDestinations&,const MidiSwitches&,const MidiConnect& open={});
    MidiOutputStatus midiOutput(int port)const;
    void monitoring(const RoomSettings&);
    void publish(const Project&,const Monitor&);
    void play(double at,bool freeRun=false);
    void seek(double at);
    void stop(bool wait=true);
    void forgetIfStopped();
    void releaseDevices();
    void note(uint8_t key,uint8_t velocity);
    void midi(MidiEvent event);
    void panic();
    bool playing()const;
    double position()const;
    double timeline()const;
    float load()const;
    int glitches()const;
    int deviceBuffer()const;
    int deviceRate()const;
    int latency()const;
    void inspect(Id source,Id other=0);
    void profile(bool enabled);
    Replay& replay();
    void listenBand(float hz,float q);
    void listenDevice(Id source,AuditionMode mode);
    bool pop(VisualBlock& block);
    string error();
};
struct RecordPeak {
    int64_t first{};
    float low{},high{};
    int lane{};
};
class Recorder {
    struct Impl;
    std::unique_ptr<Impl> p;
public:
    Recorder();
    ~Recorder();
    void start(Path file,int rate,const AudioOptions&,const RecordOptions& options={},const RecordRun& run={});
    Path finish();
    bool active()const;
    bool failed()const;
    bool pop(RecordPeak& peak);
    float peak(int lane=-1)const;
    double seconds()const;
};
}
