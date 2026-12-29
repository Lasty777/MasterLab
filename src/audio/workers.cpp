#include "workers.hpp"
#include <SDL3/SDL_cpuinfo.h>
#include <SDL3/SDL_thread.h>

namespace ml {
void enableFloatMode();
namespace {
std::atomic<int> preferenceCount{};
thread_local bool lowPriority{};
}
int AudioWorkers::available(){
    static const int hardware=clamp(SDL_GetNumLogicalCPUCores(),1,limit);
    return hardware;
}
void AudioWorkers::preference(int value){preferenceCount.store(clamp(value,0,limit),std::memory_order_relaxed);}
int AudioWorkers::preference(){return preferenceCount.load(std::memory_order_relaxed);}
void AudioWorkers::background(bool value){lowPriority=value;}
bool AudioWorkers::background(){return lowPriority;}
AudioWorkers::AudioWorkers(int requested,bool offline):playback(!offline),low(offline&&background()){
    // If a system cannot create another thread or event, keep the workers
    // we already own and run the rest on the calling thread.
    for(int k=1;k<std::min(requested,limit);++k){
        auto& w=team[k];
        w.wake=SDL_CreateSemaphore(0);w.done=SDL_CreateSemaphore(0);
        if(!w.wake||!w.done)break;
        try{w.thread=std::thread([this,k]{loop(k);});}
        catch(...){break;}
        ++lanes;
    }
}
AudioWorkers::~AudioWorkers(){
    task=nullptr;
    for(int i=1;i<lanes;++i)SDL_SignalSemaphore(team[i].wake);
    for(auto& w:team){
        if(w.thread.joinable())w.thread.join();
        if(w.done)SDL_DestroySemaphore(w.done);
        if(w.wake)SDL_DestroySemaphore(w.wake);
    }
}
void AudioWorkers::loop(int index)noexcept{
    enableFloatMode();
    if(playback)SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH);
    else if(low)SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
    auto& w=team[index];
    for(;;){
        SDL_WaitSemaphore(w.wake);
        if(!task)return;
        consume(index);
        SDL_SignalSemaphore(w.done);
    }
}
void AudioWorkers::consume(int index)noexcept{
    try{
        for(;;){
            auto i=next.fetch_add(1,std::memory_order_relaxed);
            if(i>=count)break;
            invoke(task,i,index);
        }
    }catch(...){
        team[index].error=std::current_exception();
        next.store(count,std::memory_order_relaxed);
    }
}
void AudioWorkers::start(int jobs,void* context,Action fn){
    task=context;invoke=fn;count=jobs;next.store(0,std::memory_order_relaxed);
    int active=std::min(jobs,lanes);
    for(int i=1;i<active;++i)SDL_SignalSemaphore(team[i].wake);
    consume(0);
    for(int i=1;i<active;++i)SDL_WaitSemaphore(team[i].done);
    task=nullptr;
    std::exception_ptr first;
    for(int i=0;i<active;++i)if(auto& failure=team[i].error){
        if(!first)first=failure;
        failure={};
    }
    if(first)std::rethrow_exception(first);
}
}
