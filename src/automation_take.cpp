#include "automation_take.hpp"
namespace ml {
namespace {constexpr double gap=1.e-6;}
void AutomationTake::start(const Lane& l,float baseValue,double left,double right,double returnTime,float tolerance){
    original=l;base=finite(baseValue);epsilon=clamp(finite(tolerance),0.f,1.e5f);
    in=clamp(finite(left),0.,86400.-4*gap);
    out=clamp(finite(right),in+4*gap,86400.);
    release=clamp(finite(returnTime),gap,2.);
    moved.clear();published={};started=false;
}
bool AutomationTake::write(double t,float v){
    if(!std::isfinite(t)||!std::isfinite(v)||t<in||t>out)return false;
    t=clamp(t,in+gap,out-gap);
    if(!moved.empty()){
        auto& back=moved.back();
        if(t+gap<back.t)return false;
        if(t-back.t<gap){
            back.value=v;return true;
        }
        // Keep both ends of a hold. Never drop the first point of the
        // gesture even with several messages sharing a UI frame.
        if(moved.size()>1&&v==back.value&&v==moved[moved.size()-2].value){
            back.t=t;return true;
        }
        if(moved.size()>1&&t-back.t<.002){
            back={t,v};return true;
        }
    }
    moved.push_back({t,v});return true;
}
bool AutomationTake::render(Lane& target,double until,bool finish){
    if(moved.empty()||!std::isfinite(until)||(started&&!owns(target)))return false;
    until=clamp(until,last(),out-gap);
    const double from=std::max(in,first()-.008),to=std::min(out,until+release);
    // Split only the two boundary segments. The rational subdivision in
    // Lane::split keeps each original bend and step to numerical precision.
    Lane result=original;
    if(result.points.empty())result.points.push_back({0.,base});
    auto a=result.split(from);
    auto b=result.split(to);
    if(a>=b)return false;
    auto& points=result.points.edit();
    points[a].bend=0;points[a].hold=false;
    points[a].t=from;points[b].t=to;
    points.erase(points.begin()+a+1,points.begin()+b);
    points.insert(points.begin()+a+1,moved.begin(),moved.end());
    if(until-last()>gap)points.insert(points.begin()+a+1+moved.size(),Point{until,value()});
    // Simplification never changes the guards, neighbouring material,
    // message ordering or the ramp back to the original envelope.
    if(finish&&epsilon>0&&moved.size()>2)result.simplify(epsilon,first(),last());
    target.points=std::move(result.points);target.enabled=true;
    published=target.points;started=true;
    return true;
}
}
