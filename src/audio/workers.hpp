#pragma once
#include "common.hpp"
#include <thread>
#include <exception>
#include <SDL3/SDL_mutex.h>

namespace ml {
// One producer dispatches a complete batch. It does part of the batch itself,
// then collects the other workers before accessing their output buffers.
// The pool is built with the graph, never on a hardware audio callback.
class AudioWorkers {
public:
    static constexpr int limit=8;
    static int available();
    static void preference(int threads);
    static int preference();
    static void background(bool enabled);
    static bool background();
    explicit AudioWorkers(int lanes,bool offline);
    ~AudioWorkers();
    AudioWorkers(const AudioWorkers&)=delete;
    int size()const{return lanes;}
    template<class F> void run(int jobs,F&& job){
        if(lanes<=1||jobs<=1){for(int i=0;i<jobs;++i)job(i,0);return;}
        start(jobs,&job,[](void* address,int index,int worker){
            (*static_cast<std::remove_reference_t<F>*>(address))(index,worker);
        });
    }
private:
    struct Worker {
        SDL_Semaphore* wake{};
        SDL_Semaphore* done{};
        std::thread thread;
        std::exception_ptr error;
    };
    using Action=void(*)(void*,int,int);
    alignas(64) std::atomic<int> next{};
    alignas(64) int count{},lanes{1};
    void* task{};
    Action invoke{};
    bool playback{},low{};
    std::array<Worker,limit> team;
    void start(int jobs,void* context,Action fn);
    void consume(int index)noexcept;
    void loop(int index)noexcept;
};
}
