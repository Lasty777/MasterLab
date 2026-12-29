#pragma once
#include "common.hpp"
#include <mutex>

namespace ml {
// The audio writer owns the sample ring. UI changes prepare storage outside
// the lock. A stopped transport can copy a snapshot into a normal Source.
class Replay {
public:
    struct Part {
        int64_t first{},position{};
        int serial{};
        bool keys{};
    };
    struct Snapshot {
        vector<Frame> samples;
        vector<Part> parts;
        int rate{};
        bool pre{};
        int64_t missing{};
        int locate(int64_t first)const;
        int64_t timeline(int64_t first,int64_t last)const;
    };
    static int limit(int rate);
    void arm(int rate,int seconds,bool pre);
    void clear();
    bool armed()const{return hz.load(std::memory_order_relaxed)!=0;}
    int rate()const{return hz.load(std::memory_order_relaxed);}
    int framesReady()const{return count.load(std::memory_order_relaxed);}
    bool preMaster()const{return dry.load(std::memory_order_relaxed);}
    int seconds()const{return length.load(std::memory_order_relaxed);}
    Snapshot snapshot();
    void push(int rate,int serial,int64_t position,bool keys,std::span<const Frame> before,
              std::span<const Frame> master,int64_t loopStart=0,int64_t loopEnd=0);
private:
    static constexpr int maxParts=4096;
    std::mutex guard;
    vector<Frame> buffer;
    vector<Part> parts;
    int64_t written{};
    int mark{},used{};
    std::atomic<int> hz{},count{},length{};
    std::atomic<int64_t> missed{};
    std::atomic<bool> dry{},gap{};
};
}
