#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <utility>
#include <vector>

namespace ml::ui {
// Values are always in project seconds. A drag keeps its original extent,
// even if the visible window reaches beyond the last sound.
struct ArrangementView {
    double start{},length{};
    int first{};
    float height{};
    bool fit{},follow{};
    bool same(const ArrangementView& b)const{
        return std::abs(start-b.start)<1.e-7&&std::abs(length-b.length)<1.e-7&&
            first==b.first&&height==b.height&&fit==b.fit&&follow==b.follow;
    }
    void window(double left,double width,double extent){
        length=std::clamp(width,.005,std::max(extent,.005));
        start=std::clamp(left,0.,std::max(0.,extent-length));
        fit=follow=false;
    }
    void anchor(double at,double pivot,double width,double extent){
        width=std::clamp(width,.005,std::max(extent,.005));
        window(at-std::clamp(pivot,0.,1.)*width,width,extent);
    }
    void region(double a,double b,double extent,double margin=0){
        if(b<a)std::swap(a,b);
        anchor((a+b)*.5,.5,(b-a)*(1+margin*2),extent);
    }
};
struct ViewHistory {
    std::array<ArrangementView,4> marks{};
    std::deque<ArrangementView> back,next;
    double lastWheel{-1};
    void save(ArrangementView current,double time=-1){
        if(current.length<=0)return;
        if(time<0||lastWheel<0||time-lastWheel>.32||time<lastWheel||back.empty()){
            if(back.empty()||!back.back().same(current)){
                if(back.size()>=32)back.pop_front();
                back.push_back(current);
            }
        }
        next.clear();lastWheel=time;
    }
    ArrangementView step(ArrangementView current,bool forward){
        auto& from=forward?next:back;
        auto& to=forward?back:next;
        while(!from.empty()&&from.back().same(current))from.pop_back();
        if(from.empty())return current;
        if(to.size()>=32)to.pop_front();
        to.push_back(current);auto result=from.back();from.pop_back();
        lastWheel=-1;return result;
    }
};
struct ArrangementNavigator {
    enum class Part {Pan,Start,End,Region};
    ViewHistory history;
    ArrangementView old;
    Part part{};
    double extent{},from{},pointer{},cacheTime{};
    int version{-1},nx{},ny{};
    bool changed{},moved{},visible{};
    struct Bin{float peak{};int color{-1};bool edge{},muted{};};
    std::vector<Bin> bins;
    ArrangementView move(double to,double dy)const{
        ArrangementView result=old;
        const double delta=to-from;
        switch(part){
        case Part::Start:{
            double a=std::clamp(old.start+delta,0.,std::max(0.,old.start+old.length-.005));
            result.window(a,old.start+old.length-a,extent);break;
        }
        case Part::End:
            result.window(old.start,std::min(extent-old.start,old.length+delta),extent);break;
        case Part::Region:
            result.region(from,to,extent);break;
        case Part::Pan:{
            double ratio=(from-old.start)/old.length;
            double pivot=ratio>=0&&ratio<=1?ratio:.5;
            if(std::abs(dy)<4)dy=0;
            result.anchor(to,pivot,old.length*std::exp2(std::clamp(dy/75.,-24.,24.)),extent);
            break;
        }}
        return result;
    }
};
struct LoopGesture {
    enum class Part {None,Start,End,Move,Create} part{};
    double a{},b{},press{};bool changed{};
    std::pair<double,double> range(double time,double min=.002)const{
        if(part==Part::Move)return {std::max(0.,time),std::max(0.,time)+(b-a)};
        if(part==Part::End)return {a,std::max(a+min,time)};
        if(part==Part::Start)return {std::max(0.,std::min(b-min,time)),b};
        if(part==Part::Create)return {std::min(press,time),std::max(press,time)};
        return {a,b};
    }
};
}
