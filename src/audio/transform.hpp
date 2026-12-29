#pragma once
#include "model.hpp"

namespace ml {
enum class Transform:int {Scale,Chord,Arpeggio,Strum,Repeat,Euclidean,Velocity,Chance,Length,Groove,Time,Human,Count};
struct TransformSpec {
    Text title,summary;
    vector<Text> styles;
    vector<Param> args;
    bool grid{},random{};
};
const TransformSpec& transformSpec(Transform);
struct Recipe {
    Transform type{Transform::Scale};
    int style{},division{4};
    Tonality key;
    uint32_t seed{28};
    std::array<float,5> amount{};
    void select(Transform operation);
    bool operator==(const Recipe&)const=default;
};
struct Groove {
    struct Step{double offset{};int velocity{};};
    vector<Step> cells;
    double step{};
    void extract(const vector<Note>& notes,double interval,int beats);
    int matched()const;
};
vector<Note> transformNotes(vector<Note> notes,const Recipe& recipe,const vector<Note>& groove={});
}
