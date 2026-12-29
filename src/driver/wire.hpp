#pragma once
#include "host/protocol.hpp"

namespace ml::card {
// The audio device runs in its own helper process. Reuse the studio's
// private transport for named shared memory, parent liveness and events.
// A separate tag inside the payload rejects other types of helper.
constexpr uint32_t protocol=0x4d4c4102;
constexpr int maxPeriod=8192,slotCount=131072,maxPorts=8;
static_assert(std::atomic<uint32_t>::is_always_lock_free);
static_assert((slotCount&(slotCount-1))==0);
enum class Mode:int {Probe,Panel,Stream};
enum class Fault:uint32_t {Ok,Stopped,Rate,Reset,Buffer,LostClock};
struct alignas(64) Ring {
    // At most one producer and one consumer. Synchronizing read and write
    // positions permits both to wrap around uint32_t without a clock reset.
    alignas(64) std::atomic<uint32_t> read{};
    alignas(64) std::atomic<uint32_t> write{};
    alignas(64) std::atomic<uint32_t> enable{},ack{},missed{},draining{};
    int available()const{
        auto out=read.load(std::memory_order_acquire);
        auto in=write.load(std::memory_order_acquire);
        return int(std::min<uint32_t>(in-out,slotCount));
    }
    int space()const{return slotCount-available();}
    static uint32_t index(uint32_t pos){return pos&(slotCount-1);}
    // The consumer acknowledges a stop only after the hardware callback
    // has finished touching any previous audio. New audio may then be primed.
    bool consuming(){
        auto on=enable.load(std::memory_order_acquire);
        if(ack.load(std::memory_order_relaxed)!=on){
            if(!(on&1))read.store(write.load(std::memory_order_acquire),std::memory_order_release);
            ack.store(on,std::memory_order_release);
        }
        return (on&1)!=0;
    }
    int pull(float* dest,int frames,int stride,const float* data){
        int n=std::min(frames,available());
        auto r=read.load(std::memory_order_relaxed);
        int start=int(index(r)),a=std::min(n,slotCount-start);
        if(a)std::memcpy(dest,data+start*stride,a*stride*sizeof(float));
        if(n>a)std::memcpy(dest+a*stride,data,(n-a)*stride*sizeof(float));
        read.store(r+n,std::memory_order_release);
        return n;
    }
    int push(const float* src,int frames,int stride,float* data){
        int n=std::min(frames,space());
        auto w=write.load(std::memory_order_relaxed);
        int start=int(index(w)),a=std::min(n,slotCount-start);
        if(a)std::memcpy(data+start*stride,src,a*stride*sizeof(float));
        if(n>a)std::memcpy(data,src+a*stride,(n-a)*stride*sizeof(float));
        write.store(w+n,std::memory_order_release);
        return n;
    }
};
struct Report {
    int rate{},inputs{},outputs{},preferred{},minimum{},maximum{},granularity{},block{};
    int inputLatency{},outputLatency{};
    char input[maxPorts][128]{},output[maxPorts][128]{};
};
struct alignas(64) Packet {
    uint32_t tag{protocol},bytes{sizeof(Packet)};
    Mode mode{Mode::Probe};
    int block{},mainPair{},cuePair{-1},inputs{};
    uint32_t mask{};
    Report report;
    std::atomic<uint32_t> quit{},begin{},tick{},fault{};
    Ring master,preview,record;
    // Interleaved main + cue output pairs, media preview and audio inputs.
    alignas(64) float out[slotCount*4];
    alignas(64) float cue[slotCount*2];
    alignas(64) float in[slotCount*maxPorts];
};
static_assert(sizeof(Packet)<=plug::maxState);
static_assert(offsetof(plug::Wire,state)%alignof(Packet)==0);
static_assert(std::is_standard_layout_v<Packet>);

inline int chooseBlock(int requested,const Report& r){
    int lo=r.minimum,hi=r.maximum,g=r.granularity;
    if(lo<=0||hi<lo||lo>maxPeriod||r.preferred<lo||r.preferred>hi)return 0;
    hi=std::min(hi,maxPeriod);
    if(!requested||!g||requested==r.preferred)return r.preferred>maxPeriod?0:r.preferred;
    int target=clamp(requested,lo,hi);
    if(g==-1){
        int size=1;
        while(size<lo||size<target)size*=2;
        if(size>hi)size/=2;
        if(size>=lo)return size;
        return 0;
    }
    if(g<1||g>maxPeriod)return r.preferred<=maxPeriod?r.preferred:0;
    return lo+std::min((target-lo+g/2)/g,(hi-lo)/g)*g;
}
}
