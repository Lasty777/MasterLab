#pragma once
#include "model.hpp"
#include "meter.hpp"
#include "tap.hpp"
#include "motion.hpp"

namespace ml {
struct Coeff {
    double b0{1},b1{},b2{},a1{},a2{};
    static Coeff design(FilterType kind,float frequency,float db,float q,int rate);
    float response(float frequency,int rate)const;
};
struct Filter {
    struct Memory {
        double z1{},z2{};
        float next(float x,const Coeff& c){
            const auto y=c.b0*x+z1;
            z1=c.b1*x-c.a1*y+z2;z2=c.b2*x-c.a2*y;
            return float(y);
        }
    };
    Coeff c;
    Memory left,right;
    int mode{};
    Frame next(Frame in){
        if(!mode)return {left.next(in.l,c),right.next(in.r,c)};
        if(mode==3)return {left.next(in.l,c),in.r};
        if(mode==4)return {in.l,right.next(in.r,c)};
        auto mid=in.mid(),side=in.side();
        if(mode==1)mid=left.next(mid,c);else side=right.next(side,c);
        return {mid+side,mid-side};
    }
};
class DelayLine {
    vector<Frame> data;
    int write{};
public:
    explicit DelayLine(int capacity=0):data(size_t(capacity)){}
    void resize(int capacity){data.assign(size_t(capacity),Frame{});write=0;}
    void clear(){std::fill(data.begin(),data.end(),Frame{});write=0;}
    int size()const{return int(data.size());}
    Frame read(int delay)const {
        int i=write-clamp(delay,1,int(data.size()));
        return data[size_t(i<0?i+int(data.size()):i)];
    }
    Frame interpolated(float delay)const{
        int d=int(delay);auto a=read(d),b=read(d+1);return a+(b-a)*(delay-d);
    }
    void push(Frame x){data[write]=x;if(++write==int(data.size()))write=0;}
    Frame tick(Frame x){
        if(data.empty())return x;
        Frame y=data[write];push(x);return y;
    }
};
struct BandLevels {
    Id id{};
    std::array<float,4> levels{},changes{};
};
struct FirKernel;
struct BlockContext {
    int rate{48000};
    int64_t frame{};
    double bpm{120};
    const MidiBuffer& notes;
    bool offline{};
    const Frame* side{};
    std::span<const plug::Change> changes{};
    const shared_ptr<const FirKernel>* kernel{};
    BeatClock clock;
    int midiOffset{};
    ScopeBlock* scope{};
    const MotionEngine* motion{};
    const Timebase* timing{};
    void refresh(){
        if(!timing||!timing->tempoMap)return;
        double time=double(frame)/rate;
        auto segment=timing->segment(time);
        bpm=segment.speed(time);
        clock.meter=segment.meter;clock.mapped=1;
        clock.ppq=segment.quarter(time);clock.slope=segment.slope;
        clock.barStart=segment.position(clock.ppq).start;
    }
};
class Processor {
    struct State;
    std::unique_ptr<State> s;
public:
    Processor(const Slot&,int rate,shared_ptr<const FirKernel> kernel=nullptr);
    ~Processor();
    void reset();
    bool process(const Slot&,std::span<Frame>,const BlockContext&);
    float reduction()const;
    const BandLevels* meters()const;
    int latency()const;
    Fx type()const;
    bool matches(const Slot&,int rate)const;
};
int latencyOf(const Slot&,int rate);
float transferDb(float level,float threshold,float ratio,float knee);
float eqResponse(const Slot& m,float freq,int rate,int channel=0);
struct ParallelUnit;
struct Rack {
    struct Modulation {
        LaneCursor source;
        const MacroMap* macro{};
        int arg{};
        float read(const Slot& m,const Bus& bus,int64_t frame,int rate,const MotionEngine* motion){
            float value=source?source.read(double(frame)/rate):bus.macros.dials[macro->macro].value;
            if(!macro)return value;
            if(motion)value=motion->value(firstMacroTarget+macro->macro,value,frame);
            return macro->at(m,value,bool(source)||(motion&&motion->drives(firstMacroTarget+macro->macro)));
        }
    };
    struct Node {
        Id id;
        shared_ptr<Processor> proc;
        Id side{};
        shared_ptr<DelayLine> sideAlign;
        shared_ptr<const FirKernel> kernel;
        vector<Modulation> bindings;
        std::unique_ptr<Slot> active;
        float gainReduction{};
        vector<plug::Change> changes;
    };
    struct Step {
        Id id{};
        int slot{},node{-1};
        shared_ptr<ParallelUnit> group;
    };
    vector<Step> path;
    vector<Node> nodes;
    int latency{};
    bool instruments{};
    void build(const Bus&,int rate,const Rack* reuse=nullptr,int upstream=0,bool synthOnly=false,Id parent=0,int branch=0);
    void meters(std::span<BandLevels> result,int& filled)const;
    void reset();
    bool process(const Bus&,std::span<Frame>,BlockContext,
                 const vector<std::pair<Id,const Frame*>>* inputs=nullptr);
    float reduction()const;
};
}
