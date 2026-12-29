#pragma once
#include "common.hpp"
namespace ml {
struct AudioOptions;
namespace card {
struct Descriptor {
    string name;
    int rate{},block{},inputs{},outputs{};
    int minimum{},maximum{},granularity{},inputLatency{},outputLatency{};
    std::array<string,8> inputNames,outputNames;
    explicit operator bool()const{return !name.empty();}
    bool operator==(const Descriptor&)const=default;
};
vector<string> names();
Descriptor query(const string& name,bool panel=false,const Progress& cb={});
// A single ASIO device clock for playback, optional independent browser cue
// and capture. The actual driver never runs inside the studio process.
class Input {
    struct Impl;
    std::unique_ptr<Impl> p;
    friend class Stream;
public:
    Input(int projectRate,int channels,uint32_t mask);
    ~Input();
    uint32_t mask()const;
    int compensation()const;
    double appliedFrames()const;
    int read(float* dest,int frames,bool finishing);
    bool overflow()const;
};
class Stream {
    struct Impl;
    std::unique_ptr<Impl> p;
public:
    Stream(const AudioOptions&,int rate,Input* input=nullptr,bool preview=false);
    ~Stream();
    int rate()const;
    int period()const;
    int framesPerPeriod()const;
    int inputDelay()const;
    int outputDelay()const;
    int queued();
    void put(std::span<const Frame> mix,std::span<const Frame> cue={});
    void wait(int ms);
    void start();
    void stop();
    void flush();
    int misses()const;
};
}
}
