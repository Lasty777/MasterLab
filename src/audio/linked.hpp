#pragma once
#include "fades.hpp"
#include "recording.hpp"

namespace ml::linked {
enum class Scope {Clips,Edges,Levels,Takes};
int assign(Project&,EditGroup);
void release(Project&,int index);
const EditGroup* group(const Project&,Id track,Scope scope=Scope::Clips);
vector<Id> tracks(const Project&,Id track,Scope scope=Scope::Clips);
bool matched(const Clip&,const Clip&,int rate);
const Clip& matching(const Track&,const Clip&,int rate);
Edit expand(const Project&,const Edit&,Scope=Scope::Clips);
struct Member {
    Id track{};
    Clip original;
};
using Family=vector<Member>;
Family family(const Project&,Id track,const Clip&,Scope scope=Scope::Clips);
enum class Drag {Left,Right,Slip,Gain,BendIn,BendOut,FadeIn,FadeOut};
Scope scopeFor(Drag);
void adjust(Project&,const Family&,Drag,double delta,bool finish=true);
void commitFade(Project&,Id track,const Clip& original,const Clip& next,const fade::Options&,bool firstOnly=false);
void storeTake(Project&,Id track,Id clip);
void discardTake(Project&,Id track,int pass);
Id promote(Project&,Id track,int pass,double from,double to,double overlap);
void audition(Project&,Id track,int pass,bool mix);
}
