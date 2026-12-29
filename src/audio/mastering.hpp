#pragma once
#include "render.hpp"

namespace ml {
enum class MasterStyle:int {Natural,Warm,Presence,Punch,Speech,Level,Reference,Combined,Count};
Text masterStyleName(MasterStyle);
struct MasterConfig {
    MasterStyle style{MasterStyle::Natural};
    float target{-14},ceiling{-1},tone{45},compression{35},center{45},width{100},budget{4};
    bool cleanDC{true};
    void preset(MasterStyle);
    bool operator==(const MasterConfig&)const=default;
};
struct MasterStudy {
    Project tail;
    shared_ptr<const Project> full;
    int keep{};
    vector<Id> previous;
    Analysis raw,original;
    std::optional<Analysis> reference,combined;
    shared_ptr<Source> before;
    float bassSide{},bassCorrelation{},typicalPeak{};
    double loudest{};
    bool reuseLimiter{},refresh{};
};
struct MasterResult {
    MasterConfig options;
    Chain rack;
    Analysis report;
    shared_ptr<Source> after;
    float maxReduction{},drive{};
    bool limited{},over{};
    int iterations{};
};
MasterStudy measureMaster(Project,const Paths&,const Progress& cb={});
MasterResult makeMaster(const MasterStudy&,MasterConfig,const Paths&,const Progress& cb={});
void applyMaster(Project&,const MasterStudy&,const MasterResult&);
}
