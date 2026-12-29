#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace ml::ui {
// Wall-clock frame scheduling. The audio and MIDI clocks do not use this timer.
struct Cadence {
    static constexpr int history=240;
    struct Sample {float ms{},gap{};};
    struct Info {float fps{},median{},p95{},interval{};};
    std::array<Sample,history> values{};
    int count{},position{},cap{},prior{},lastDropouts{},graphicsLimit{240};
    double deadline{},previous{},protectUntil{},heavySince{},adjustAt{},resumed{};
    float average{};
    bool protectedAudio{},limited{},idle{};
    void sample(double start,double end){
        auto ms=float(std::clamp((end-start)*1000,0.,2000.));
        float gap=previous>0?float(std::clamp(start-previous,0.,1.)):0.f;
        if(!average||!gap||gap>.35f)average=ms;
        else average=std::lerp(average,ms,1-std::exp(-std::min(gap,.05f)*4.5f));
        previous=start;
        values[position]={ms,1000*gap};
        position=(position+1)%history;count=std::min(history,count+1);
    }
    Info latest()const{
        Info result;
        if(!count)return result;
        std::array<float,history> costs{};
        float elapsed=0;
        int n=0,steps=0;
        for(int i=1;i<=count;++i){
            auto& value=values[(position+history-i)%history];
            costs[n++]=value.ms;
            if(value.gap>0){elapsed+=value.gap;++steps;}
            if(elapsed>=1500)break;
        }
        std::sort(costs.begin(),costs.begin()+n);
        if(steps){result.interval=elapsed/steps;result.fps=1000/result.interval;}
        result.median=costs[(n-1)/2];result.p95=costs[(n*95-1)/100];
        return result;
    }
    int budget(double now,int requested,bool economy,bool adapt,bool playing,float load,int glitches){
        int target=std::clamp(requested,20,240);
        if(economy)target=std::min(target,30);
        if(!adapt||!playing){
            protectUntil=heavySince=0;
        }else{
            if(load>.85f){
                if(!heavySince)heavySince=now;
                if(now-heavySince>.18)protectUntil=now+3.5;
            }else heavySince=0;
            if(glitches>lastDropouts)protectUntil=now+4;
            if(load>.70f&&protectUntil>now)protectUntil=now+3;
        }
        lastDropouts=playing?glitches:0;
        protectedAudio=adapt&&playing&&protectUntil>now;
        if(!adapt)graphicsLimit=240;
        else if(now>=adjustAt&&count>=12&&!idle){
            // Reserve CPU time for the transport when drawing becomes expensive.
            auto safe=[&](float share){
                int max=20;
                for(int f:{24,30,45,50,60,75,90,120,144,165,180,240})
                    if(average*f<=share*1000)max=f;
                return max;
            };
            if(average*std::min(target,graphicsLimit)>890){
                graphicsLimit=safe(.73f);
                adjustAt=now+1.6;
            }else if(graphicsLimit<target&&average*graphicsLimit<595){
                graphicsLimit=std::max(graphicsLimit,safe(.79f));
                adjustAt=now+1.;
            }
        }
        limited=adapt&&graphicsLimit<target;
        cap=std::min({target,graphicsLimit,protectedAudio?30:240});
        return cap;
    }
    double next(double start,double finished,int fps){
        const auto period=1./std::clamp(fps,1,240);
        // Keep sub-millisecond remainders for 60/120/144 Hz. After a stall,
        // skip the past deadline instead of issuing a burst of catch-up paints.
        if(fps!=prior||std::abs(start-deadline)>.52*period)deadline=start;
        prior=fps;
        deadline+=period;
        if(deadline<finished)deadline=finished;
        return deadline;
    }
};
}
