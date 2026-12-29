#pragma once
#include "common.hpp"
#include <thread>
#include <SDL3/SDL.h>
namespace ml::ui {
// Optional hidden-window test. Synthetic motion stays inside SDL's event queue.
struct CadenceProbe {
    bool active{};
    std::atomic<bool> stop{},motion{};
    std::atomic<int> sent{};
    std::thread producer;
    Path file;
    int phase{},warmup{};
    double previous{};
    string log;
    vector<double> gaps,costs;
    void begin(SDL_Window* window,SDL_Renderer* renderer,const Path& dir){
        file=dir/"cadence.txt";
        active=true;
        log=string("Renderer = ")+SDL_GetRendererName(renderer)+"\n";
        producer=std::thread([this,id=SDL_GetWindowID(window)]{
            int n=0;
            while(!stop.load()){
                if(motion.load()){
                    SDL_Event event{};
                    event.type=SDL_EVENT_MOUSE_MOTION;
                    event.motion.windowID=id;
                    event.motion.x=680.f+100.f*std::sin(++n*.012f);
                    event.motion.y=258;
                    if(SDL_PushEvent(&event))++sent;
                }
                SDL_Delay(1);
            }
        });
    }
    bool tick(double start,double end,bool& economy){
        float target=phase==2?30:60;
        if(++warmup>10){
            gaps.push_back(1000*(start-previous));costs.push_back(1000*(end-start));
        }
        previous=start;
        if(gaps.size()<size_t(target*2))return false;
        double total=0;for(auto v:gaps)total+=v;
        std::sort(gaps.begin(),gaps.end());std::sort(costs.begin(),costs.end());
        auto rate=gaps.size()*1000/total;
        log+=fmt("Target %.0f, %d mouse events, %.2f fps, intervals %.3f/%.3f ms, full frames %.3f/%.3f ms (median/p95)\n",
            target,sent.load(),rate,gaps[gaps.size()/2],gaps[gaps.size()*95/100],costs[costs.size()/2],costs[costs.size()*95/100]);
        saveText(file,log);
        if(rate>target*1.07)throw Error("Frame cap exceeded");
        if(++phase==3)return true;
        motion=true;sent=0;economy=phase==2;
        gaps.clear();costs.clear();warmup=0;
        return false;
    }
    ~CadenceProbe(){stop=true;if(producer.joinable())producer.join();}
};
}
