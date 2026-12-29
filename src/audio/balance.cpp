#include "balance.hpp"

namespace ml {
const char* balanceReason(BalanceBlock reason){
    switch(reason){
        case BalanceBlock::None:return tr("В работе","Included");
        case BalanceBlock::Inactive:return tr("Отключён","Inactive");
        case BalanceBlock::Silent:return tr("Мало сигнала","Low signal");
        case BalanceBlock::Excluded:return tr("Пропустить","Excluded");
        case BalanceBlock::Focus:return tr("Ориентир","Focus");
        case BalanceBlock::Automation:return tr("Кривая Trim","Trim lane");
        case BalanceBlock::Scope:return tr("Только замер","Measure only");
    }
    return "";
}
void BalanceConfig::constrain(){
    target=clamp(finite(target),-48.f,-8.f);headroom=clamp(finite(headroom),-24.f,0.f);
    strength=clamp(finite(strength),0.f,100.f);gap=clamp(finite(gap),-12.f,18.f);
    limit=clamp(finite(limit),0.f,18.f);floor=clamp(finite(floor),-70.f,-30.f);
    for(auto& [key,v]:fine)v=clamp(finite(v),-12.f,12.f);
}
BalancePlan suggestBalance(const MixStats& study,BalanceConfig cfg){
    cfg.constrain();
    BalancePlan plan;
    bool relative=cfg.mode==BalanceMode::Relative,peak=cfg.mode==BalanceMode::Peak;
    vector<float> levels;
    auto ready=[&](const ChannelStats& c){
        if(!c.audible||c.sound.samplePeak<cfg.floor)return false;
        return peak||c.sound.valid();
    };
    auto included=[&](const ChannelStats& c){
        if(c.role==ChannelRole::Return)return false;
        if(cfg.scope==BalanceScope::Tracks)return c.role==ChannelRole::Track;
        return c.output==0;
    };
    const auto* focus=relative&&cfg.focus?study.find(cfg.focus):nullptr;
    if(focus&&!ready(*focus))focus=nullptr;
    for(auto& c:study.channels)
        if(ready(c)&&included(c)&&!cfg.exclude.contains(c.id))levels.push_back(c.sound.integrated);
    plan.target=peak?cfg.headroom:cfg.target;
    if(relative){
        if(focus)plan.target=focus->sound.integrated-cfg.gap;
        else if(!levels.empty()){
            std::sort(levels.begin(),levels.end());
            plan.target=.5f*(levels[(levels.size()-1)/2]+levels[levels.size()/2]);
        }
    }
    plan.moves.reserve(study.channels.size());
    for(const auto& c:study.channels){
        auto& move=plan.moves.emplace_back();
        move.id=c.id;
        if(!c.audible)move.block=BalanceBlock::Inactive;
        else if(!ready(c))move.block=BalanceBlock::Silent;
        else if(focus==&c)move.block=BalanceBlock::Focus;
        else if(!included(c))move.block=BalanceBlock::Scope;
        else if(c.automatic)move.block=BalanceBlock::Automation;
        else if(cfg.exclude.contains(c.id))move.block=BalanceBlock::Excluded;
        else{
            float diff=(plan.target-(peak?c.sound.truePeak:c.sound.integrated))*cfg.strength*.01f;
            if(auto it=cfg.fine.find(c.id);it!=cfg.fine.end())diff+=it->second;
            // Do not increase an already hot channel. At zero strength the
            // automatic suggestion is neutral even above the ceiling.
            float safe=std::max(0.f,cfg.headroom-c.sound.truePeak);
            if(!peak&&c.sound.truePeak>cfg.headroom)
                safe=(cfg.headroom-c.sound.truePeak)*cfg.strength*.01f;
            float target=std::min(diff,safe);
            float bounded=clamp(target,-cfg.limit,cfg.limit);
            move.db=clamp(c.trim+bounded,-24.f,24.f)-c.trim;
            move.capped=std::abs(move.db-diff)>.005f;
            if(move.change())++plan.count;else move.db=0;
        }
        if(included(c))plan.maxPeak=std::max(plan.maxPeak,c.sound.truePeak+move.db);
    }
    return plan;
}
void applyBalance(Project& p,const MixStats& study,const BalancePlan& plan){
    auto stale=[](){throw Error(tr("Изменилась схема микшера. Повторите замер","Mixer changed. Analyze again"));};
    if(study.channels.size()!=plan.moves.size())stale();
    for(size_t i=0;i<plan.moves.size();++i){
        auto& move=plan.moves[i];
        if(!move.change())continue;
        auto& m=study.channels[i];
        auto* b=p.bus(m.id);
        if(!b||m.id!=move.id||m.output!=b->output||m.trim!=b->trim||!std::isfinite(move.db))stale();
        auto* lane=b->lane(Target::Trim);
        if(lane&&lane->enabled&&!lane->points.empty())stale();
    }
    for(auto& move:plan.moves)if(move.change()){
        auto& bus=*p.bus(move.id);
        bus.trim=clamp(bus.trim+move.db,-24.f,24.f);
    }
}
namespace {
string quoteCell(string s){
    string out="\"";
    auto visible=s.find_first_not_of(" \t\r\n");
    if(visible!=string::npos&&string_view("=+-@").find(s[visible])!=string_view::npos)out+='\'';
    for(auto c:s){
        if(c=='"')out+='"';
        out+=(c=='\t'||c=='\r'||c=='\n')?' ':c;
    }
    return out+'"';
}
}
void writeBalanceTable(const MixStats& study,const BalancePlan& plan,const Path& file){
    string s="\xEF\xBB\xBFtype,index,name,active,LUFS_I,dBTP,peak_s,RMS_dBFS,crest_dB,correlation,active_pct,track_power_pct,trim_dB,add_dB,limited,reason";
    for(size_t i=1;i<mixBands.size();++i)s+=fmt(",%d-%d_Hz_pct",mixBands[i-1],mixBands[i]);
    s+="\r\n";
    for(size_t i=0;i<study.channels.size();++i){
        auto& c=study.channels[i];auto& r=c.sound;auto& m=plan.moves.at(i);
        auto type=c.role==ChannelRole::Track?"track":c.role==ChannelRole::Group?"group":"return";
        s+=fmt("%s,%d,",type,c.index+1)+quoteCell(c.name)+fmt(",%d,",int(c.audible));
        if(r.valid())s+=fmt("%.3f",r.integrated);
        s+=fmt(",%.3f,%.6f,%.3f,%.3f,%.5f,%.3f,%.3f,%.3f,%.3f,%d,",r.truePeak,c.peakPosition,r.rms,r.crest,
           r.correlation,c.activity*100,c.share*100,c.trim,m.db,int(m.capped))+quoteCell(balanceReason(m.block));
        for(auto v:c.energy)s+=fmt(",%.3f",v*100);
        s+="\r\n";
    }
    saveText(file,s);
}
}
