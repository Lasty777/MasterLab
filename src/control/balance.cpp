#include "session.hpp"
#include "audio/balance.hpp"

namespace ml::ctl {
J Script::mixBalance(const J& input,bool apply)const{
    const J empty=J::object();
    const auto& j=apply?input:input.contains("balance")?input.at("balance"):empty;
    if(!apply)keys(j,"mode scope focus exclude fine gap strength limit floor target headroom verify");
    BalanceConfig config;
    config.mode=BalanceMode(choice(j,"mode","relative absolute peak",0));
    config.scope=BalanceScope(choice(j,"scope","tracks top",0));
    config.strength=float(number(j,"strength",0,100,config.strength));
    config.floor=float(number(j,"floor",-70,-30,config.floor));
    config.limit=float(number(j,"limit",0,18,config.limit));
    config.gap=float(number(j,"gap",-12,18,config.gap));
    config.target=float(number(j,"target",-48,-8,config.target));
    config.headroom=float(number(j,"headroom",-24,0,config.headroom));
    ensure(config.mode==BalanceMode::Absolute||!j.contains("target"),"Use mode absolute to specify target");
    ensure(!j.contains("gap")||j.contains("focus"),"A gap requires a focus channel");
    auto channel=[&](Id id){
        ensure(p.track(id)||p.group(id),"Choose a track or group");
        return id;
    };
    if(j.contains("focus")){
        ensure(config.mode==BalanceMode::Relative,"Focus requires mode relative");
        config.focus=channel(id(j,"focus"));
    }
    if(j.contains("exclude"))for(auto& x:rows(j,"exclude",0,maxTracks+maxGroups)){
        ensure(x.is_string()&&x.get_ref<const string&>().size()<=80,"Every exclusion requires an ID string");
        config.exclude.insert(channel(resolve(x.get_ref<const string&>())));
    }
    if(j.contains("fine"))for(auto& x:rows(j,"fine",0,maxTracks+maxGroups)){
        keys(x,"bus db");
        Id id=channel(this->id(x,"bus"));
        ensure(config.fine.emplace(id,float(number(x,"db",-12,12))).second,"Repeated manual channel offset");
    }
    Range span;
    span.start=number(input,"from",0,p.duration(),0);
    span.end=number(input,"to",span.start,p.duration(),p.duration());
    span.tail=number(input,"tail",0,30,0);
    ensure(span.end>span.start,"Empty analysis range");
    bool verify=flag(j,"verify",false);
    auto split=verify?.65f:1.f;
    p.capturePlugins(true);
    auto scan=scanChannels(p,env.paths,span,[&](float v){ml::progress(progress,split*v);});
    if(config.focus){
        const auto* x=scan.find(config.focus);
        ensure(x&&x->audible&&x->sound.valid()&&x->sound.samplePeak>=config.floor,
            "The focus channel is inactive or below the threshold");
    }
    auto plan=suggestBalance(scan,config);
    J data={{"from",scan.from},{"to",scan.to},{"rate",p.rate},
        {"mode",optionAt(int(config.mode),"relative absolute peak")},{"scope",optionAt(int(config.scope),"tracks top")},
        {"adjustments",plan.count},{"target",plan.target},{"unit",config.mode==BalanceMode::Peak?"dBTP":"LUFS"},
        {"output",report(scan.master.wet)},{"input",report(scan.master.dry)},{"channels",J::array()}};
    if(!apply)data["band_edges_hz"]=mixBands;
    for(size_t i=0;i<scan.channels.size();++i){
        auto& m=plan.moves[i];auto& c=scan.channels[i];
        J item={{"id",uid(m.id)},{"name",c.name},{"role",optionAt(int(c.role),"track group return")},
            {"status",optionAt(int(m.block),"included inactive low_signal excluded focus trim_lane measure_only")},
            {"change_db",m.db},{"trim_db",c.trim},{"result_trim_db",c.trim+m.db},{"limited",m.capped}};
        if(!apply){
            item["destination"]=uid(c.output?c.output:p.master.id);
            item["active"]=c.audible;item["trim_lane"]=c.automatic;item["frozen"]=c.frozen;
            item["pan"]=c.pan;item["peak_time"]=c.peakPosition;item["active_fraction"]=c.activity;
            if(c.role==ChannelRole::Track)item["track_power_fraction"]=c.share;
            item["levels"]=report(c.sound);item["band_fractions"]=c.energy;
        }
        data["channels"].push_back(std::move(item));
    }
    if(apply)applyBalance(p,scan,plan);
    if(verify){
        if(!plan.count)data["after"]=data.at("output");
        else{
            auto next=p;
            if(!apply)applyBalance(next,scan,plan);
            data["after"]=report(analyze(std::move(next),env.paths,span,[&](float v){
                ml::progress(progress,split+(1-split)*v);
            }).wet);
        }
    }
    return data;
}
}
