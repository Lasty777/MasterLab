#pragma once
#include "common.hpp"
namespace ml {
// Budget is the duration of a block in milliseconds. Profiling is opt-in,
// stored in the same single-producer queue as the meters and never allocates
// on the audio thread. A strip includes its own instruments and effects only.
struct WorkProfile {
    struct Mark { Id id;float ms;int latency; };
    static constexpr int maxItems=768;
    std::array<Mark,maxItems> items;
    int count{},latency{},workers{1};
    float elapsed{},budget{};
    bool truncated{};
    void start(int lag,float duration){
        count=0;latency=lag;elapsed=0;budget=duration;truncated=false;workers=1;
    }
    void add(Id id,double started,int lag,double extra=0){
        if(count==maxItems){truncated=true;return;}
        items[count++]={id,float((extra+now()-started)*1000),lag};
    }
    void merge(const WorkProfile& src){
        int n=std::min(src.count,maxItems-count);
        if(n<src.count||src.truncated)truncated=true;
        std::copy_n(src.items.begin(),n,items.begin()+count);
        count+=n;
    }
    void copyFrom(const WorkProfile& src){
        count=src.count;workers=src.workers;latency=src.latency;elapsed=src.elapsed;
        budget=src.budget;truncated=src.truncated;
        std::copy_n(src.items.begin(),count,items.begin());
    }
};
// A single producer writes directly into the unused end slot of the visual
// queue. Nothing here owns an audio processor or changes its state.
enum class AuditionMode:int {Mix,Input,Output,Difference};
// Comparison lives in the monitor path only. Align both sides to master
// time, including the remaining latency of the rack and its parent buses.
inline constexpr int maxCompareLag=262143;
struct LimiterTrace {
    float driven{},output{},guard{},changeL{},changeR{},clip{},lift{},link{};
};
struct SpectralTrace {
    static constexpr int bins=256;
    std::array<float,bins> gain{},key{};
    float peak{},frequency{};
    bool external{};
};
struct ScopeBlock {
    AuditionMode audition{};
    LimiterTrace limiting;
    bool gotLimiter{};
    SpectralTrace curve;
    bool gotCurve{};
    WorkProfile* profile{};
    Id source{},other{};
    bool postFader{}; // Offline comparison of two channels at their mixer outputs.
    int lagIn{},lagOut{},lagOther{};
    float gainReduction{};
    std::array<Frame,blockMax> before,after,overlay;
    int64_t head{};
    bool gotIn{},gotOut{},gotOther{};
    void begin(int64_t at,int totalLag){
        head=at;gainReduction=0;gotIn=gotOut=gotOther=gotCurve=gotLimiter=false;
        lagIn=lagOut=lagOther=totalLag;
    }
    void input(Id id,std::span<const Frame> data,int64_t time){
        if(!source||source!=id)return;
        lagIn=int(head-time);
        std::copy(data.begin(),data.end(),before.begin());gotIn=true;
    }
    void output(Id id,std::span<const Frame> data,int64_t time){
        if(source&&id==source){
            lagOut=int(head-time);
            std::copy(data.begin(),data.end(),after.begin());gotOut=true;
        }
        if(other&&id==other){
            lagOther=int(head-time);
            std::copy(data.begin(),data.end(),overlay.begin());gotOther=true;
        }
    }
    // Each id is owned by a single channel. Merge only the data that the
    // worker actually captured, leaving the other half of an A/B pair intact.
    void merge(const ScopeBlock& s,int n){
        if(s.gotIn){gotIn=true;lagIn=s.lagIn;std::copy_n(s.before.data(),n,before.data());}
        if(s.gotOut){
            gotOut=true;lagOut=s.lagOut;gainReduction=s.gainReduction;
            std::copy_n(s.after.data(),n,after.data());
        }
        if(s.gotOther){gotOther=true;lagOther=s.lagOther;std::copy_n(s.overlay.data(),n,overlay.data());}
        if(s.gotLimiter){limiting=s.limiting;gotLimiter=true;}
        if(s.gotCurve){curve=s.curve;gotCurve=true;}
        if(profile&&s.profile)profile->merge(*s.profile);
    }
    void finish(int n){
        if(source&&!gotIn)std::fill_n(before.data(),n,Frame{});
        if(source&&!gotOut)std::fill_n(after.data(),n,Frame{});
        if(other&&!gotOther)std::fill_n(overlay.data(),n,Frame{});
    }
    void copyFrom(const ScopeBlock& b,int n){
        source=b.source;other=b.other;head=b.head;gainReduction=b.gainReduction;
        lagIn=b.lagIn;lagOut=b.lagOut;lagOther=b.lagOther;
        gotIn=b.gotIn;gotOut=b.gotOut;gotOther=b.gotOther;
        gotLimiter=b.gotLimiter;if(gotLimiter)limiting=b.limiting;
        gotCurve=b.gotCurve;if(gotCurve)curve=b.curve;
        std::copy_n(b.before.data(),n,before.data());
        if(source)std::copy_n(b.after.data(),n,after.data());
        if(other)std::copy_n(b.overlay.data(),n,overlay.data());
    }
};
}
