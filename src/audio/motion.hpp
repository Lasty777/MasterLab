#pragma once
#include "model.hpp"

namespace ml {
struct MotionMeters {
    struct Value {Id id{};float output{},peak{},phase{};};
    std::array<Value,maxModulators> values{};
    int count{};
// Sample the combined destination, including its original automation, in an
// isolated render. Replacement and bypass of the links are a single UI edit.
Lane printModulation(Project,Id channel,int target,const Paths&,const Progress& cb={});
void applyModulation(Bus&,Lane);
};
// Compile links before playback and share only delay/filter state across
// graph publications. Every consumer reads the value for its own audio age.
class MotionEngine {
    struct Memory;
    struct Unit {
        const Modulator* def{};
        shared_ptr<Memory> memory;
        LaneCursor cursor;
        float attack{},release{},slew{},hp{},lp{},peak{};
        int64_t next{};
        bool pending{};
        void emit(float value);
        float at(int64_t frame)const;
    };
    struct Link {
        const Unit* unit;
        const MotionLink* route;
    };
    struct Control {
        vector<Link> links;
        float low{},high{};
    };
    vector<Unit> units;
    std::array<Control,motionTargets> targets;
    int rate{},capacity{};
    int64_t frame{};
    int length{};
    bool following{};
public:
    using Sources=vector<std::pair<Id,const Frame*>>;
    MotionEngine(const Macros&,int rate,int delay,const MotionEngine* previous=nullptr);
    void reset();
    void begin(int64_t at,int n,const Timebase&);
    void listen(const Frame* self,int inputDelay,const Sources& sources);
    void meters(MotionMeters&,int delay)const;
    bool drives(int target)const{return !targets[target].links.empty();}
    float value(int target,float base,int64_t time)const{
        auto& control=targets[target];
        if(control.links.empty())return base;
        for(auto& link:control.links)base=link.route->apply(base,link.unit->at(time));
        return clamp(base,control.low,control.high);
    }
};
// Sample the combined destination, including its original automation, in an
// isolated render. Replacement and bypass of the links are a single UI edit.
Lane printModulation(Project,Id channel,int target,const Paths&,const Progress& cb={});
void applyModulation(Bus&,Lane);
}
