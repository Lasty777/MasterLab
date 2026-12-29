#pragma once
#include "common.hpp"
#include "series.hpp"
#include <array>

namespace ml {
struct Project;
struct Track;
struct Clip;
struct Timebase;
struct Note;
struct PatternStep {
    bool active{};
    int velocity{100},chance{100},gate{85},shift{},repeat{1};
    int pitch{},release{},deviation{};
    bool operator==(const PatternStep&)const=default;
    void constrain();
};
struct PatternRow {
    Id track{};
    int key{60},cycle{};
    bool mute{},solo{};
    string name;
    std::array<PatternStep,128> steps{};
    int span(int length)const{return cycle>0?std::min(cycle,length):length;}
    void rotate(int length,int by);
    void distribute(int length,int pulses,int offset=0);
    bool operator==(const PatternRow&)const=default;
};
struct Pattern {
    Id id{newId()};
    string name;
    int steps{16},grid{4},swing{},color{};
    Series<PatternRow> rows;
    double beats()const{return double(steps)/grid;}
    bool solo()const;
    vector<Id> destinations()const;
    void constrain();
};
namespace patterns {
constexpr int maxPatterns=64,maxRows=64,maxSteps=128,maxCopies=64;
struct Placement {
    vector<Id> clips;
    double start{},end{};
    int scene{-1};
};
Pattern* find(Project&,Id);
const Pattern* find(const Project&,Id);
Id linked(const Timebase&,Id track,const Clip&);
int linkedCount(const Project&,Id pattern);
void attach(Id pattern,Id track,Clip&,double beats,Id group=0,int ordinal=0);
void kit(Pattern&,Id track);
Pattern extract(const Timebase&,Id track,const Clip&,int grid=4);
Series<Note> notes(const Pattern&,Id track,Id clip);
void store(Project&,Pattern);
void remove(Project&,Id pattern);
int freeScene(const Project&,const Pattern&);
Placement place(Project&,const Pattern&,double start,int repeats=1,bool link=true,int scene=-1);
Id makeUnique(Project&,Id clip);
Project audition(const Project&,const Pattern&,double start);
}
}
