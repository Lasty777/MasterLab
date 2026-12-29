#include "session.hpp"

namespace ml {
int SessionPlan::random(int n){
    seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
    return int(seed%uint32_t(std::max(n,1)));
}
void SessionPlan::queue(Id id,int scene,double at,double duration,const Follow& action,const Timebase& timing,double quarters){
    if(action.kind==FollowKind::Loop||action.chance==0)return;
    const auto q=(action.beats>0?action.beats:quarters)*action.repeats;
    const auto period=std::max(.025,q>0?timing.spanTime(at,q):duration*action.repeats);
    pending.push_back({id,scene,at+period,period,q,action});
}
int SessionPlan::target(const Project& p,const Pending& from){
    if(from.rule.kind==FollowKind::Stop)return -1;
    if(from.rule.kind==FollowKind::Restart)return from.scene;
    if(from.rule.kind==FollowKind::Jump)return from.rule.target;
    std::array<bool,64> present{};
    for(auto& t:p.tracks)if(!t.frozen&&(!from.track||from.track==t.id))
        for(auto& c:t.clips)if(c.scene>=0&&c.scene<64&&c.duration>0)present[c.scene]=true;
    vector<int> choices;
    for(int i=0;i<64;++i)if(present[i]&&(from.rule.kind!=FollowKind::Other||from.scene!=i))choices.push_back(i);
    if(choices.empty())return from.rule.kind==FollowKind::Other?from.scene:-1;
    switch(from.rule.kind){
        case FollowKind::First:return choices.front();
        case FollowKind::Last:return choices.back();
        case FollowKind::Next:{
            auto it=std::upper_bound(choices.begin(),choices.end(),from.scene);
            return it==choices.end()?choices.front():*it;
        }
        case FollowKind::Previous:{
            auto it=std::lower_bound(choices.begin(),choices.end(),from.scene);
            return it==choices.begin()?choices.back():*std::prev(it);
        }
        case FollowKind::Any:case FollowKind::Other:return choices[random(int(choices.size()))];
        default:return -1;
    }
}
int SessionPlan::start(const Project& p,int scene,Id id,bool stop,double start,double now,
                       vector<Launch>& live,vector<Launch>* log){
    if(scene<0||scene>=64)return 0;
    const auto& row=p.scenes[scene];
    if(!id)std::erase_if(pending,[](const Pending& a){return !a.track;});
    double longest=0,longestQ=0;
    int changed=0;
    for(const auto& t:p.tracks){
        if(t.frozen||(id&&id!=t.id))continue;
        auto* clip=t.sceneAt(scene);
        if(!clip&&!stop&&!id&&!row.stopEmpty)continue;
        std::erase_if(pending,[&](const Pending& a){return a.track==t.id;});
        Launch event{t.id,clip&&!stop?clip->id:0,start,stop||!clip};
        auto append=[&](vector<Launch>& list,bool archive){
            std::erase_if(list,[&](auto& e){return e.track==t.id&&(e.start>=start-1e-8||(!archive&&e.until<=now));});
            for(auto& active:list)if(active.track==t.id&&active.until>start)active.until=start;
            list.push_back(event);
        };
        append(live,false);if(log)append(*log,true);
        if(!event.stop){
            double q=clip->midi?p.spanBeats(clip->start,clip->duration):0;
            double length=q>0?p.spanTime(start,q):clip->duration;
            if(length>longest){longest=length;longestQ=q;}
            queue(t.id,scene,start,length,clip->follow,p,q);
        }
        ++changed;
    }
    if(!id&&!stop)queue(0,scene,start,longest,row.follow,p,longest>0?longestQ:p.meterAt(start).quarters());
    return changed;
}
bool SessionPlan::advance(const Project& p,double now,double horizon,vector<Launch>& live,vector<Launch>* log){
    bool changed=false;
    // Manual launches can supersede scheduled ones. Keep only a short window
    // of future events and bound the work per frame even for very short loops.
    for(int i=0;i<2048&&!pending.empty();++i){
        auto it=std::min_element(pending.begin(),pending.end(),[](auto& a,auto& b){
            if(a.when!=b.when)return a.when<b.when;
            return a.track<b.track;
        });
        if(it->when>horizon)break;
        auto action=*it;pending.erase(it);
        if(action.track&&!p.track(action.track))continue;
        if(action.rule.chance<100&&random(100)>=action.rule.chance){
            action.when+=action.quarters>0?std::max(.025,p.spanTime(action.when,action.quarters)):action.period;pending.push_back(action);continue;
        }
        int scene=target(p,action);
        changed|=start(p,std::max(0,scene),action.track,scene<0,action.when,now,live,log)>0;
    }
    return changed;
}
}
