#pragma once
#include "model.hpp"

namespace ml {
enum class WriteMode {Read,Touch,Latch};
struct WriteSettings {
    WriteMode mode{WriteMode::Read};
    int returnMs{160},releaseMs{230};
    bool punch{},mixer{true},devices{true},hardware{true},thin{true};
};
// One parameter gesture. Keep the pristine curve for the two outside
// segments and generate only the spliced lane for the live document.
class AutomationTake {
    Lane original;
    vector<Point> moved;
    float base{},epsilon{};
    double in{},out{86400.},release{.16};
    Series<Point> published;
    bool started{};
public:
    double first()const{return moved.empty()?0:moved.front().t;}
    double last()const{return moved.empty()?0:moved.back().t;}
    double end()const{return out;}
    float value()const{return moved.empty()?base:moved.back().value;}
    size_t size()const{return moved.size();}
    bool owns(const Lane& l)const{return started&&l.enabled&&l.points.shares(published);}
    void start(const Lane&,float baseValue,double left,double right,double returnTime,float tolerance);
    bool write(double t,float value);
    bool render(Lane& target,double until,bool finish=false);
};
}
