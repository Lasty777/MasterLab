#include "timing.hpp"

namespace ml {
TempoMap::TempoMap(vector<TempoPoint> points):marks(std::move(points)){
    if(marks.empty()||marks.size()>Timebase::maxTempoPoints||marks.front().beat!=0)
        throw Error(tr("Первый темп должен стоять на нулевой доле. Разрешено до 32 768 точек.",
                       "Start the tempo map at quarter zero and use up to 32,768 points."));
    if(marks[0].meter==Signature{0,0})marks[0].meter={};
    marks.back().ramp=false;
    parts.reserve(marks.size());
    TempoSegment segment;
    for(size_t i=0;i<marks.size();++i){
        auto& m=marks[i];
        if(!std::isfinite(m.beat)||m.beat<0||m.beat>500000||!std::isfinite(m.bpm)||m.bpm<30||m.bpm>320||
           (m.meter!=Signature{0,0}&&!m.meter.valid())||(i&&m.beat-marks[i-1].beat<1e-7))
            throw Error(tr("Проверьте размер и темп от 30 до 320 BPM. Доли должны идти по возрастанию.",
                           "Check the meter, tempo (30 to 320 BPM) and increasing quarter positions."));
        if(i){
            auto& prev=marks[i-1];
            double average=prev.ramp?(prev.bpm+m.bpm)*.5:prev.bpm;
            double length=(m.beat-prev.beat)*60/average;
            parts.back().slope=prev.ramp?(m.bpm-prev.bpm)/length:0;
            segment.time+=length;
        }
        segment.start=m.beat;segment.bpm=m.bpm;
        if(m.meter.valid()){
            // A signature marker can terminate a partial bar.
            segment.firstBar+=int64_t(std::ceil((m.beat-segment.origin)/segment.meter.quarters()-1e-9));
            segment.origin=m.beat;segment.meter=m.meter;
        }
        parts.push_back(segment);
    }
    double next=1e15;
    for(int i=int(parts.size())-1;i>=0;--i){
        parts[i].nextMeter=next;
        if(marks[i].meter.valid())next=marks[i].beat;
    }
}
size_t TempoMap::indexTime(double t)const{
    auto it=std::upper_bound(parts.begin(),parts.end(),t,[](double s,const TempoSegment& p){return s<p.time;});
    return it==parts.begin()?0:size_t(it-parts.begin()-1);
}
size_t TempoMap::indexQuarter(double q)const{
    auto it=std::upper_bound(parts.begin(),parts.end(),q,[](double q,const TempoSegment& p){return q<p.start;});
    return it==parts.begin()?0:size_t(it-parts.begin()-1);
}
Timebase Timebase::build(vector<TempoPoint> markers){
    auto map=make_shared<const TempoMap>(std::move(markers));
    Timebase t(map->marks.front().bpm,map->marks.front().meter);
    if(map->parts.size()>1)t.tempoMap=std::move(map);
    return t;
}
vector<TempoPoint> Timebase::tempoPoints()const{
    if(tempoMap)return tempoMap->marks;
    return {{0,bpm,signature,false}};
}
Timebase Timebase::rebased(double first,Signature sig)const{
    auto points=tempoPoints();
    for(auto& p:points)p.bpm=clamp(p.bpm*first/bpm,30.,320.);
    points.front().meter=sig;points.front().bpm=clamp(first,30.,320.);
    return build(std::move(points));
}
Timebase Timebase::window(double at,double count)const{
    if(!tempoMap||count<1.e-7)return Timebase(tempoAt(at),meterAt(at));
    double start=quarter(at),end=start+count;
    size_t i=tempoMap->indexTime(at);
    auto& all=tempoMap->marks;
    vector<TempoPoint> local={{0,clamp(tempoAt(at),30.,320.),meterAt(at),all[i].ramp}};
    for(++i;i<all.size()&&all[i].beat-start<count-1.e-7;++i){
        auto& m=all[i];
        if(m.beat-start>=1.e-7)local.push_back({m.beat-start,m.bpm,{0,0},m.ramp});
        else{local[0].bpm=m.bpm;local[0].ramp=m.ramp;}
    }
    if(local.back().ramp){
        double bpm=i<all.size()&&std::abs(end-all[i].beat)<1.e-7?all[i].bpm:tempoAt(seconds(end));
        local.push_back({count,clamp(bpm,30.,320.),{0,0},false});
    }
    return build(std::move(local));
}
double Timebase::snapTime(double time,double divisions,bool forward)const{
    if(divisions<=0)return time;
    auto q=quarter(time);
    auto bar=barAt(q);
    double snap=(q-bar.start)*divisions;
    double k=forward?std::ceil(snap-1.e-7):std::round(snap);
    return seconds(std::min(bar.next,bar.start+k/divisions));
}
double Timebase::nextBar(double time,bool include)const{
    auto q=quarter(time);
    auto b=barAt(q);
    return seconds(include&&q-b.start<1e-7?b.start:b.next);
}
double Timebase::atBar(int64_t index)const{
    if(!tempoMap||index<0)return index*bar();
    auto& parts=tempoMap->parts;
    auto it=std::upper_bound(parts.begin(),parts.end(),index,[](int64_t k,const TempoSegment& p){return k<p.firstBar;});
    auto& s=*(it-1);
    return seconds(s.origin+(index-s.firstBar)*s.meter.quarters());
}
}
