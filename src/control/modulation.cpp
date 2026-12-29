#include "session.hpp"

namespace ml::ctl {
namespace {
constexpr string_view waveNames="sine triangle pulse rise fall hold drift shape follower";
constexpr string_view detectorNames="peak rms mid side left right";
constexpr string_view destinations="volume pan width send_a send_b send_c send_d send_e send_f send_g send_h send_i send_j send_k send_l macro";
int destinationIndex(const J& j){
    int i=choice(j,"target",destinations);
    if(i==firstMacroTarget)return i+whole(j,"param",0,macroCount-1);
    ensure(!j.contains("param"),"param selects a macro only");
    return i;
}
J motionLink(const MotionLink& l){
    J x={{"target",optionAt(std::min(l.target,firstMacroTarget),destinations)},{"relative",l.relative},
         {"low",l.low},{"high",l.high},{"active",l.enabled}};
    if(l.target>=firstMacroTarget)x["param"]=l.target-firstMacroTarget;
    return x;
}
}
J describeMotion(const Modulator& d){
    J result={{"id",uid(d.id)},{"wave",optionAt(int(d.wave),waveNames)},{"name",d.name},
        {"enabled",d.enabled},{"sync",d.sync},{"seed",d.seed},{"source",d.source?uid(d.source):"self"},
        {"detector",optionAt(d.detector,detectorNames)},{"links",J::array()},{"curve",J::array()}};
    result["frequency"]=d.frequency;
    result["beats"]=d.beats;
    result["phase"]=d.phase;
    result["skew"]=d.skew;
    result["smooth"]=d.smooth;
    result["restart"]=d.restart;
    result["steps"]=d.steps;
    result["gain"]=d.gain;
    result["attack"]=d.attack;
    result["release"]=d.release;
    result["highpass"]=d.highpass;
    result["lowpass"]=d.lowpass;
    result["floor"]=d.floor;
    result["ceiling"]=d.ceiling;
    for(auto& q:d.curve.points)result["curve"].push_back({{"x",q.t},{"y",q.value},{"bend",q.bend},{"hold",q.hold}});
    for(auto& l:d.links)result["links"].push_back(motionLink(l));
    return result;
}
J Script::motion(const J& j,const string& op){
    auto& b=bus(j);
    editable(b.id);
    if(op=="mod.print"){
        auto t=destinationIndex(j);
        auto lane=printModulation(p,b.id,t,env.paths,progress);
        auto count=lane.points.size();
        applyModulation(b,std::move(lane));
        return {{"bus",uid(b.id)},{"target",word(j,"target")},{"points",count}};
    }
    auto& mods=b.macros.modulators;
    int pos=int(mods.size());
    if(op=="mod.add"){
        ensure(pos<maxModulators,"Maximum of 8 modulators per bus");
        mods.emplace_back();
        alias(j,mods.back().id);
    }else{
        Id key=id(j,"mod");
        auto it=std::find_if(mods.begin(),mods.end(),[&](auto& d){return d.id==key;});
        ensure(it!=mods.end(),"Modulator not found on this bus");
        pos=int(it-mods.begin());
    }
    auto& d=mods[pos];
    auto result=J{{"bus",uid(b.id)},{"mod",uid(d.id)}};
    if(op=="mod.remove"){
        mods.erase(mods.begin()+pos);
        return result;
    }
    if(op=="mod.add"||op=="mod.set"){
        if(j.contains("name"))d.name=j.at("name").is_null()?string{}:word(j,"name",128);
        d.wave=ModWave(choice(j,"wave",waveNames,int(d.wave)));
        d.enabled=flag(j,"enabled",d.enabled);
        d.sync=flag(j,"sync",d.sync);
        d.detector=choice(j,"detector",detectorNames,d.detector);
        if(j.contains("seed")){
            auto n=number(j,"seed",0,4294967295.);
            ensure(n==std::trunc(n),"seed must be an integer");
            d.seed=uint32_t(n);
        }
        if(j.contains("source")){
            auto key=word(j,"source");
            d.source=key=="self"?0:resolve(key);
            ensure(!d.source||p.track(d.source),"Expected a track ID or self for source");
            if(d.source==b.id)d.source=0;
        }
        d.frequency=float(number(j,"frequency",0.01,40,d.frequency));
        d.beats=float(number(j,"beats",0.015625,128,d.beats));
        d.phase=float(number(j,"phase",0,360,d.phase));
        d.skew=float(number(j,"skew",-98,98,d.skew));
        d.smooth=float(number(j,"smooth",0,2000,d.smooth));
        d.restart=float(number(j,"restart",0,256,d.restart));
        d.steps=float(whole(j,"steps",0,64,int(d.steps)));
        d.gain=float(number(j,"gain",-36,48,d.gain));
        d.attack=float(number(j,"attack",0,2000,d.attack));
        d.release=float(number(j,"release",0,5000,d.release));
        d.highpass=float(number(j,"highpass",0,18000,d.highpass));
        d.lowpass=float(number(j,"lowpass",20,20000,d.lowpass));
        d.floor=float(number(j,"floor",-96,6,d.floor));
        d.ceiling=float(number(j,"ceiling",-95,12,d.ceiling));
        ensure(d.ceiling>=d.floor+1,"ceiling must be at least 1 dB above floor");
        ensure(d.highpass<d.lowpass,"highpass must be below lowpass");
        if(j.contains("curve")){
            d.curve.points.clear();
            for(auto& q:rows(j,"curve",2,256)){
                keys(q,"x y bend hold");
                double x=number(q,"x",0,1);
                ensure(d.curve.points.empty()?x==0:x>d.curve.points.back().t,"Curve must start at 0 and increase");
                d.curve.points.push_back({x,float(number(q,"y",0,1)),float(number(q,"bend",-.99,.99,0)),flag(q,"hold",false)});
            }
            ensure(d.curve.points.back().t==1,"Curve must end at 1");
        }
        d.constrain();
    }
    if(op=="mod.unmap"){
        int t=destinationIndex(j);
        ensure(std::erase_if(d.links,[&](auto& l){return l.target==t;})!=0,"Modulator link not found");
    }else if(op=="mod.map"||j.contains("target")){
        int t=destinationIndex(j);
        if(isSend(Target(t)))ensure((p.track(b.id)||p.group(b.id))&&sendIndex(Target(t))<int(p.returns.size()),"Send not available on this bus");
        auto& link=d.connect(t);
        link.relative=flag(j,"relative",link.relative);
        link.enabled=flag(j,"active",link.enabled);
        auto limits=modRange(t,link.relative);
        link.low=float(number(j,"low",limits.min,limits.max,link.low));
        link.high=float(number(j,"high",limits.min,limits.max,link.high));
        link.constrain();result["link"]=motionLink(link);
    }else for(auto field:{"param","low","high","relative","active"})
        ensure(!j.contains(field),"Set target to connect a modulator");
    result["links"]=d.links.size();
    int to=whole(j,"position",0,int(mods.size())-1,pos);
    if(to<pos)std::rotate(mods.begin()+to,mods.begin()+pos,mods.begin()+pos+1);
    if(to>pos)std::rotate(mods.begin()+pos,mods.begin()+pos+1,mods.begin()+to+1);
    result["position"]=to;
    return result;
}
}
