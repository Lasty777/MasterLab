#pragma once
#include "graph.hpp"

namespace ml {
// Plan musical transitions on the control thread, ahead of the audio queue.
// Scheduled changes are consumed by the audio graph at a sample boundary.
class SessionPlan {
    struct Pending {Id track{};int scene{};double when{},period{},quarters{};Follow rule;};
    vector<Pending> pending;
    uint32_t seed{23917};
    int random(int n);
    int target(const Project&,const Pending&);
    void queue(Id,int,double,double,const Follow&,const Timebase&,double quarters);
public:
    void clear(){pending.clear();}
    bool empty()const{return pending.empty();}
    int start(const Project&,int scene,Id track,bool stop,double when,double now,
              vector<Launch>& live,vector<Launch>* log=nullptr);
    bool advance(const Project&,double now,double horizon,vector<Launch>& live,vector<Launch>* log=nullptr);
};
}
