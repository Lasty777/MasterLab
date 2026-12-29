#pragma once
#include "render.hpp"
#include <bitset>

namespace ml {
struct TrackRange {
    int first{},last{-1};
    std::bitset<maxTracks> omitted{};
    int span()const{return std::max(0,last-first+1);}
    int count()const{return span()-int(omitted.count());}
    bool contains(int row)const{return row>=first&&row<=last&&row<maxTracks&&!omitted[row];}
};
TrackRange rowsFor(const Project&,const Edit&);
int rowOf(const Project&,Id);
struct PlacedClip {int row{};Clip clip;};
struct LanePart {int row{};Id track{};Lane lane;};
struct ArrangementCopy {
    Timebase timing;
    vector<PlacedClip> clips;
    vector<LanePart> lanes;
    int first{},rows{};
    int anchor{};
    Id anchoredTrack{};
    double origin{},length{};
    bool empty()const{return clips.empty()&&lanes.empty();}
};
ArrangementCopy selectedMaterial(const Project&,const Edit&,bool session=false);
void pasteMaterial(Project&,Edit&,const ArrangementCopy&,double at,int first,bool session=false);
void removeMaterial(Project&,Edit&,bool ripple);
enum class TimeEdit {Insert,Erase,Repeat,Paste};
void editTime(Project&,Edit&,TimeEdit,const ArrangementCopy* clipboard=nullptr);
struct MovedClip {
    int row{};
    Id clip{};
    double start{};
};
vector<MovedClip> beginMove(Project&,Edit&,bool duplicate);
void moveGroup(Project&,Edit&,const vector<MovedClip>&,double shift,int rows,bool drop);
void consolidate(Project&,Edit&,const Paths&,const Progress& cb={});
}
