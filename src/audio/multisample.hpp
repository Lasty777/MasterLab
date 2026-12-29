#pragma once
#include "model.hpp"

namespace ml::multisample {
enum class Layout {Auto,Root,Chromatic,Velocity,Alternate,Stack};
struct Bank {
    vector<SampleLayer> layers;
    vector<string> messages;
};
int pitch(string_view note,bool numeric=true);
int guessRoot(string_view label);
SampleLayer create(Pad pad,int root=60);
void arrange(vector<SampleLayer>&,Layout,int first=60);
void spread(vector<SampleLayer>&,int width=0,bool velocity=false);
Bank loadSfz(const Path&,const Paths&,const Progress& cb={});
Bank import(const vector<Path>&,Layout,int first,const Paths&,const Progress& cb={});
}
