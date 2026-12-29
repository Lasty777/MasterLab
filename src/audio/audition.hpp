#pragma once
#include "transport.hpp"

namespace ml {
// Independent cue stream. It never writes to the project, master, meters,
// resampling input, or export signal, and it doesn't change transport time.
class Audition {
    SDL_AudioStream* stream{};
    shared_ptr<Source> src;
    int64_t first{},last{},head{};
    std::atomic<int64_t> positionSamples{};
    std::atomic<float> target{};
    std::atomic<bool> repeat{},drained{};
    bool flushed{},direct{};
    std::thread directWorker;
    std::atomic<bool> cancel{};
    string error;
    void playDirect(const AudioOptions&);
    float previous{},ratio{1},level{1};
    AudioPort port;
    static void SDLCALL callback(void*,SDL_AudioStream*,int,int);
public:
    Audition()=default;
    Audition(const Audition&)=delete;
    ~Audition();
    void play(shared_ptr<Source> source,const AudioOptions&,float gain,double start=0,bool loop=false);
    void update(float gain,bool loop,float speed=1);
    bool active()const{return bool(stream);}
    double position()const;
    void stop();
};
}
