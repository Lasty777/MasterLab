#pragma once
#include "render.hpp"

namespace ml {
enum class BalanceMode {Relative,Absolute,Peak};
enum class BalanceScope {Tracks,Top};
enum class ChannelRole {Track,Group,Return};
enum class BalanceBlock {None,Inactive,Silent,Excluded,Focus,Automation,Scope};
constexpr std::array<int,11> mixBands={20,60,120,240,480,950,1900,3800,7600,15000,22000};
struct ChannelStats {
    Id id{},output{};
    string name;
    ChannelRole role{};
    int color{},index{};
    bool audible{},automatic{},frozen{};
    float trim{},pan{},activity{};
    Report sound;
    // Relative power in ten frequency regions. Peaks are binned in 128
    // equal slices of the selected time interval, before the parent bus.
    std::array<float,10> energy{};
    std::array<float,128> envelope{};
    float share{};
    double peakPosition{};
};
struct MixStats {
    vector<ChannelStats> channels;
    double from{},to{};
    Analysis master;
    const ChannelStats* find(Id id)const;
};
struct BalanceConfig {
    BalanceMode mode{BalanceMode::Relative};
    BalanceScope scope{BalanceScope::Tracks};
    Id focus{};
    float target{-22},headroom{-3},strength{55},limit{6},gap{3},floor{-55};
    std::set<Id> exclude;
    std::map<Id,float> fine;
    void constrain();
    bool operator==(const BalanceConfig&)const=default;
};
struct BalanceMove {
    Id id{};
    float db{};
    BalanceBlock block{};
    bool capped{};
    bool change()const{return block==BalanceBlock::None&&std::abs(db)>.005f;}
};
struct BalancePlan {
    vector<BalanceMove> moves;
    int count{};
    float target{-22},maxPeak{-160};
};
MixStats scanChannels(Project,const Paths&,Range span={},const Progress& cb={});
BalancePlan suggestBalance(const MixStats&,BalanceConfig);
void applyBalance(Project&,const MixStats&,const BalancePlan&);
void writeBalanceTable(const MixStats&,const BalancePlan&,const Path&);
const char* balanceReason(BalanceBlock why);
}
