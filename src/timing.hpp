#pragma once
#include "common.hpp"
#include <memory>

namespace ml {
// Tempo nodes live in quarter notes. The outgoing interval can either
// hold its starting tempo or interpolate BPM linearly in real time.
struct TempoPoint {
    double beat{},bpm{120};
    Signature meter{0,0}; // zero inherits the preceding time signature
    bool ramp{};
    bool operator==(const TempoPoint&)const=default;
};
struct BarPosition {
    Signature meter{};
    int64_t bar{}; // zero based
    double start{},origin{}; // in quarter notes
    double next{};
    int pulse(double q)const{return clamp(int(std::floor((q-start)/meter.unit()+1e-7)),0,meter.numerator-1);}
    string text(double q)const{return fmt("%lld.%d",(long long)bar+1,pulse(q)+1);}
};
struct TempoSegment {
    double start{},time{},bpm{120},slope{}; // quarter position, seconds, BPM, BPM/s
    Signature meter{};
    double origin{},nextMeter{1e15};
    int64_t firstBar{};
    double quarter(double s)const{
        double dt=s-time;
        return start+dt*(bpm+.5*slope*dt)/60.;
    }
    double seconds(double q)const{
        double dq=q-start;
        if(!slope)return time+dq*60./bpm;
        // Solve the quadratic using the positive, cancellation-free root.
        return time+120.*dq/(bpm+std::sqrt(std::max(0.,bpm*bpm+120.*slope*dq)));
    }
    double speed(double seconds)const{return bpm+slope*(seconds-time);}
    BarPosition position(double q)const{
        double n=meter.quarters();
        auto bars=int64_t(std::floor((q-origin)/n+1.e-10));
        return {meter,firstBar+bars,origin+bars*n,origin,std::min(nextMeter,origin+(bars+1)*n)};
    }
};
class TempoMap {
public:
    vector<TempoPoint> marks;
    vector<TempoSegment> parts;
    explicit TempoMap(vector<TempoPoint> points);
    size_t indexTime(double s)const;
    size_t indexQuarter(double q)const;
};
struct Timebase {
    static constexpr int maxTempoPoints=32768;
    double bpm{120};
    Signature signature{};
    shared_ptr<const TempoMap> tempoMap;
    Timebase()=default;
    Timebase(double value,Signature sig={}):bpm(value),signature(sig){}
    static Timebase build(vector<TempoPoint>);
    Timebase rebased(double bpm,Signature)const;
    Timebase window(double start,double quarters)const;
    vector<TempoPoint> tempoPoints()const;
    bool sameTiming(const Timebase& o)const{
        return bpm==o.bpm&&signature==o.signature&&(tempoMap==o.tempoMap||
            (tempoMap&&o.tempoMap&&tempoMap->marks==o.tempoMap->marks));
    }
    double beat()const{return 60./bpm;}
    double bar()const{return beat()*signature.quarters();}
    TempoSegment segment(double time)const{
        if(!tempoMap||time<0)return {0,0,bpm,0,signature};
        return tempoMap->parts[tempoMap->indexTime(time)];
    }
    TempoSegment segmentAtBeat(double q)const{
        if(!tempoMap||q<0)return {0,0,bpm,0,signature};
        return tempoMap->parts[tempoMap->indexQuarter(q)];
    }
    double tempoAt(double time)const{return tempoMap?segment(time).speed(time):bpm;}
    Signature meterAt(double time)const{return tempoMap?segment(time).meter:signature;}
    double quarter(double time)const{return tempoMap?segment(time).quarter(time):time*bpm/60.;}
    double seconds(double q)const{return tempoMap?segmentAtBeat(q).seconds(q):q*60./bpm;}
    double between(double a,double b)const{return tempoMap?quarter(b)-quarter(a):(b-a)*bpm/60.;}
    double spanBeats(double a,double duration)const{return between(a,a+duration);}
    double advance(double time,double dq)const{return tempoMap?seconds(quarter(time)+dq):time+dq*60./bpm;}
    double spanTime(double time,double dq)const{return tempoMap?advance(time,dq)-time:dq*60./bpm;}
    BarPosition barAt(double q)const{return segmentAtBeat(q).position(q);}
    string location(double time)const{auto q=quarter(time);return barAt(q).text(q);}
    double snapTime(double time,double divisions,bool forward=false)const;
    double nextBar(double time,bool include=false)const;
    double atBar(int64_t index)const;
    double convert(double time,const Timebase& target)const{return target.seconds(quarter(time));}
};
}
