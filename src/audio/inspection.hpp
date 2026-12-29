#pragma once
#include "render.hpp"

namespace ml {
enum class Issue:int {Peak,FullScale,Phase,Balance,DC,Quiet,Count};
struct InspectionRules {
    float ceiling{-1},phase{-.35f},balance{12},dc{.005f},quiet{-65};
    float duration{.6f};
    bool operator==(const InspectionRules&)const=default;
};
struct Finding {
    Issue kind{};
    double begin{},end{},focus{};
    float value{};
    uint64_t count{};
    string valueText()const;
};
struct Inspection {
    vector<Finding> list;
    std::array<int,int(Issue::Count)> counts{};
    InspectionRules rules;
};
Text findingName(Issue);
string findingHint(Issue,const InspectionRules&);
Inspection inspect(const Analysis&,InspectionRules={});
string diagnosticSummary(const Analysis&,const Inspection&,size_t limit=64);
void saveMeasurements(const Analysis&,const Path&,const Progress& cb={});
inline double peakTime(uint64_t quarter,int rate){return double(quarter)*.25/std::max(1,rate);}
}
