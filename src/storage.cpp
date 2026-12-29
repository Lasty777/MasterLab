#include "storage.hpp"
#include "project_media.hpp"
#include "audio/expression.hpp"
#include "audio/artwork.hpp"
#include "audio/tuning.hpp"
#include <nlohmann/json.hpp>
#include <map>
#include <set>

namespace ml {
namespace {
using Json=nlohmann::json;
string encode(const Json& v){return v.dump(1,' ',false,Json::error_handler_t::replace);}
Json jsonFrom(const Path& file,size_t max=128*1024*1024) {
    auto root=Json::parse(readText(file,max));
    if(!root.is_object())throw Error(tr("Повреждён файл проекта","Invalid project document"));
    return root;
}
void identify(Json& root,string_view expected){
    if(root.value("type","")!=expected||root.value("version",0)!=2)throw Error(tr("Неизвестный формат документа","Unsupported document format"));
}
template<class T>T num(const Json& j,const char* key,T val,T low,T high) {
    if(!j.contains(key)||!j.at(key).is_number())return val;
    double v=j.at(key).get<double>();
    return std::isfinite(v)?T(clamp(v,double(low),double(high))):val;
}
bool flag(const Json& j,const char* k,bool def=false){return j.contains(k)&&j.at(k).is_boolean()?j.at(k).get<bool>():def;}
string label(const Json& j,const char* k,string fallback={}) {
    string s=j.value(k,fallback);
    if(s.size()>32768||s.find('\0')!=string::npos)throw Error(tr("Некорректное имя","Invalid name"));
    return s;
}
Json saveTiming(const TempoMap& timing){
    Json list=Json::array();
    for(auto& m:timing.marks)list.push_back({m.beat,m.bpm,m.meter.numerator,m.meter.denominator,m.ramp});
    return list;
}
Timebase loadTiming(const Json& list){
    if(!list.is_array()||list.empty()||list.size()>Timebase::maxTempoPoints)throw Error(tr("Некорректная карта темпа","Invalid tempo map"));
    vector<TempoPoint> points;points.reserve(list.size());
    for(auto& x:list)points.push_back({x.at(0).get<double>(),x.at(1).get<double>(),
        {x.at(2).get<int>(),x.at(3).get<int>()},x.at(4).get<bool>()});
    return Timebase::build(std::move(points));
}
Json savePatterns(const Project& p){
    Json list=Json::array();
    for(auto& x:p.patterns){
        auto& j=list.emplace_back(Json{{"id",x.id},{"name",x.name},{"length",x.steps},{"grid",x.grid},
            {"swing",x.swing},{"color",x.color},{"rows",Json::array()}});
        for(auto& r:x.rows){
            auto& channel=j["rows"].emplace_back(Json{{"name",r.name},{"track",r.track},{"key",r.key},{"cycle",r.cycle},
                {"mute",r.mute},{"solo",r.solo},{"cells",Json::array()}});
            for(int i=0;i<patterns::maxSteps;++i){
                auto& s=r.steps[i];if(s==PatternStep{})continue;
                channel["cells"].push_back({i,s.active,s.velocity,s.chance,s.gate,s.shift,s.repeat,s.pitch,s.release,s.deviation});
            }
        }
    }
    return list;
}
void loadPatterns(Project& p,const Json& list,std::set<Id>& seen){
    auto require=[](bool ok){if(!ok)throw Error(tr("Повреждён паттерн","Invalid pattern data"));};
    require(list.is_array()&&list.size()<=patterns::maxPatterns);
    for(auto& j:list){
        auto& x=p.patterns.emplace_back();
        x.id=j.at("id").get<Id>();require(x.id&&seen.insert(x.id).second);x.name=label(j,"name");
        x.steps=num(j,"length",16,1,128);x.grid=num(j,"grid",4,1,16);x.swing=num(j,"swing",0,-49,49);
        x.color=num(j,"color",0,0,7);
        auto& rows=j.at("rows");require(rows.is_array()&&rows.size()<=patterns::maxRows);
        for(auto& row:rows){
            auto& r=x.rows.edit().emplace_back();
            r.track=row.value("track",Id{});if(!p.track(r.track))r.track=0;
            r.name=label(row,"name");r.key=num(row,"key",60,0,127);r.cycle=num(row,"cycle",0,0,128);
            r.mute=flag(row,"mute");r.solo=flag(row,"solo");
            auto& cells=row.at("cells");require(cells.is_array()&&cells.size()<=patterns::maxSteps);
            for(auto& c:cells){
                require(c.is_array()&&c.size()==10);
                int i=c.at(0).get<int>();require(i>=0&&i<patterns::maxSteps);
                r.steps[i]={c.at(1).get<bool>(),c.at(2).get<int>(),c.at(3).get<int>(),c.at(4).get<int>(),
                    c.at(5).get<int>(),c.at(6).get<int>(),c.at(7).get<int>(),c.at(8).get<int>(),c.at(9).get<int>()};
            }
        }
        x.constrain();
    }
    // Preserve hand-edited note data if an external editor modified a
    // project. Regenerate each template just once, without trusting flags.
    for(auto& t:p.tracks){
        std::map<Id,Series<Note>> cache;
        for(auto& c:t.clips)if(c.origin){
            auto* x=patterns::find(p,patterns::linked(p,t.id,c));
            if(!x||std::abs(x->beats()-c.origin->beats)>.000001){c.origin.reset();continue;}
            if(!cache.contains(x->id))cache.emplace(x->id,patterns::notes(*x,t.id,c.id));
            auto& generated=cache.at(x->id);
            if(generated.size()!=c.notes.size()||!std::equal(generated.begin(),generated.end(),c.notes.begin(),
                [](Note expected,const Note& actual){expected.id=actual.id;return expected==actual;}))c.origin.reset();
        }
    }
}
Json saveClipLanes(const ClipEnvelopes& env){
    Json rows=Json::array();
    int index=0;
    for(auto& line:env.lanes){
        if(!line.curve.points.empty()){
            Json item={{"target",index},{"period",line.period},{"offset",line.offset},{"loop",line.loop},
                       {"restart",line.restart},{"enabled",line.curve.enabled},{"points",Json::array()}};
            for(auto& pt:line.curve.points)item["points"].push_back({pt.t,pt.value,pt.bend,pt.hold});
            rows.push_back(std::move(item));
        }
        ++index;
    }
    return rows;
}
void loadClipLanes(Clip& c,const Json& rows){
    auto invalid=[](){throw Error(tr("Повреждена огибающая клипа","Invalid clip envelope"));};
    if(!rows.is_array()||rows.size()>clipTargets)invalid();
    ClipEnvelopes env;
    for(auto& item:rows){
        int target=item.at("target").get<int>();
        if(target<0||target>=clipTargets)invalid();
        auto& line=env.lanes[target];
        if(!line.curve.points.empty())invalid();
        line.period=num(item,"period",0.,0.,864000.);
        line.offset=num(item,"offset",0.,-864000.,864000.);
        line.loop=flag(item,"loop",true);line.restart=flag(item,"restart");
        line.curve.enabled=flag(item,"enabled",true);
        auto& pts=item.at("points");
        if(!pts.is_array()||pts.empty()||pts.size()>65536)invalid();
        auto def=clipRange(c.midi,target);
        auto& data=line.curve.points.edit();
        data.reserve(pts.size());
        for(auto& v:pts){
            double t=v.at(0).get<double>();
            auto value=v.at(1).get<float>(),bend=v.at(2).get<float>();
            if(!std::isfinite(t+value+bend)||t<0||t>1||(!data.empty()&&t<=data.back().t))invalid();
            data.push_back({t,clamp(value,def.min,def.max),clamp(bend,-.985f,.985f),v.at(3).get<bool>()});
        }
    }
    env.assign(c);
}
Json serializeFollow(const Follow& f){
    return {{"action",int(f.kind)},{"after",f.repeats},{"jump",f.target},{"chance",f.chance},{"beats",f.beats}};
}
Follow parseFollow(const Json& j){
    return {FollowKind(num(j,"action",0,0,int(FollowKind::Restart))),num(j,"after",1,1,128),
        num(j,"jump",0,0,63),num(j,"chance",100,0,100),num(j,"beats",0.,0.,256.)};
}
Json describe(const plug::Info& x){
    return {{"file",utf8(x.file)},{"name",x.name},{"vendor",x.vendor},{"class",x.uid},{"type",int(x.kind)},{"instrument",x.instrument},{"bits",x.bits}};
}
plug::Info pluginFrom(const Json& j){
    plug::Info r;
    r.file=path(label(j,"file"));r.name=label(j,"name");r.vendor=label(j,"vendor");r.uid=label(j,"class");
    r.instrument=flag(j,"instrument");r.kind=num(j,"type",3,2,3)==2?plug::Kind::Vst2:plug::Kind::Vst3;
    r.bits=j.value("bits",64)==32?32:64;
    return r;
}
int sampleRate(int v){
    for(auto x:{8000,11025,16000,22050,24000,32000,44100,48000,88200,96000,176400,192000})if(v==x)return v;
    return 48000;
}
Path resolved(const Path& root,const string& name);
string localPath(const Path& base,const Path& file);
Json chainTo(const Chain& fx,const Path& base) {
    auto array=Json::array();
    for(auto& d:fx){
        int n=int(device(d.type).args.size());
        Json j={{"id",d.id},{"device",storedDevice(d.type)},{"on",d.enabled},{"mix",d.mix},{"key",d.sidechain},
                {"phase",d.phase},{"oversampling",d.oversampling},{"assisted",d.assisted},
                {"values",vector<float>(d.p.begin(),d.p.begin()+n)}};
        if(d.parent){j["parent"]=d.parent;j["branch"]=d.branch;}
        if(d.type==Fx::Spectral)j["fft"]=d.resolution;
        if(d.type==Fx::Parallel&&d.split){
            auto& v=*d.split;
            j["split"]={{"mode",int(v.mode)},{"count",v.count},{"frequencies",v.cuts},{"labels",v.names},{"power",v.power}};
        }
        if(d.type==Fx::Convolution&&d.impulse){
            auto& ir=*d.impulse;
            j["impulse"]={{"file",localPath(base,ir.file)},{"preset",ir.preset},{"start",ir.start},{"end",ir.end},
                {"size",ir.size},{"attack",ir.attack},{"slope",ir.slope},{"normalize",ir.normalize},{"reverse",ir.reverse}};
        }
        if(d.type==Fx::Plugin) {
            j["plugin"]=describe(d.info);
            if(d.state)j["state"]=hex(*d.state);
        }
        array.push_back(std::move(j));
    }
    return array;
}
Chain chainFrom(const Json& arr) {
    Chain chain;
    if(!arr.is_array()||arr.size()>maxSlots)throw Error(tr("Повреждена цепочка эффектов","Invalid effect chain"));
    for(auto& item:arr) {
        int type=item.at("device").get<int>();
        if(type<0||type>=int(Fx::Count))throw Error(tr("Неизвестный тип эффекта","Unsupported processor"));
        auto& m=chain.emplace_back(loadDevice(type));
        m.id=item.value("id",m.id);m.enabled=flag(item,"on",true);m.mix=num(item,"mix",m.mix,0.f,1.f);
        m.sidechain=item.value("key",Id{});m.assisted=m.type!=Fx::Plugin&&flag(item,"assisted");
        if(m.branchable()){m.parent=item.value("parent",Id{});m.branch=num(item,"branch",0,0,3);}
        if(m.type==Fx::Parallel&&item.contains("split")){
            const auto& d=item.at("split");
            auto layout=make_shared<Branches>();
            layout->mode=SplitMode(num(d,"mode",0,0,int(SplitMode::Count)-1));
            layout->count=num(d,"count",2,2,4);layout->power=flag(d,"power");
            if(d.contains("frequencies"))layout->cuts=d.at("frequencies").get<decltype(layout->cuts)>();
            if(d.contains("labels"))layout->names=d.at("labels").get<decltype(layout->names)>();
            for(auto& label:layout->names)if(label.size()>256)label.clear();
            layout->constrain(192000);
            m.split=std::move(layout);
        }
        m.phase=num(item,"phase",0,0,3);
        if(m.type==Fx::Spectral){
            auto n=num(item,"fft",2048,512,16384);
            if(!(n&(n-1)))m.resolution=n;
        }
        int os=num(item,"oversampling",1,1,8);
        m.oversampling=(os==2||os==4||os==8)?os:1;
        auto& def=device(m.type);
        if(item.contains("values")){
            auto& args=item.at("values");
            if(m.type==Fx::Limiter&&args.size()<=5)m.p[5]=0;
            for(size_t i=0;i<std::min(def.args.size(),args.size());++i){
                auto& spec=def.args[i];
                auto v=spec.safe(args[i].get<float>());
                m.p[i]=spec.step>=1?clamp(std::round(v/spec.step)*spec.step,spec.min,spec.max):v;
            }
        }
        if(m.type==Fx::Convolution&&item.contains("impulse")){
            const auto& v=item.at("impulse");
            auto ir=make_shared<Impulse>();
            ir->preset=num(v,"preset",0,-1,Impulse::spaces-1);
            if(ir->preset<0)ir->file=path(label(v,"file"));
            ir->start=num(v,"start",0.,0.,86400.);ir->end=num(v,"end",0.,0.,86400.);
            ir->size=num(v,"size",100.f,25.f,200.f);ir->attack=num(v,"attack",0.f,0.f,500.f);
            ir->slope=num(v,"slope",0.f,-60.f,12.f);ir->normalize=flag(v,"normalize",true);
            ir->reverse=flag(v,"reverse");m.impulse=std::move(ir);
        }
        if(m.type==Fx::Plugin) {
            m.info=pluginFrom(item.at("plugin"));
            if(item.contains("state")){
                auto& value=item.at("state").get_ref<const string&>();
                if(value.size()>2*plug::maxState)throw Error(tr("Состояние плагина превышает 8 МБ","Plug-in state exceeds 8 MB"));
                m.state=make_shared<vector<uint8_t>>(unhex(value));
            }
        }
    }
    std::set<Id> distinct;
    for(auto& m:chain)if(!m.id||!distinct.insert(m.id).second)throw Error(tr("Повторяющийся ID в цепочке","Duplicate chain ID"));
    split::order(chain);
    return chain;
}
// The first two sends keep the original file IDs. Additional sends follow
// all the original destinations, including macros and the crossfader.
constexpr int storedTarget(int target,int legacySize){
    return target<5?target:target<firstMacroTarget?legacySize+target-5:target-(maxReturns-2);
}
constexpr int loadedTarget(int target,int legacySize){
    return target<5?target:target<legacySize?target+(maxReturns-2):5+target-legacySize;
}
Json saveMotion(const Modulator& d){
    Json j={{"id",d.id},{"name",d.name},{"source",d.source},{"wave",int(d.wave)},{"sync",d.sync},{"enabled",d.enabled},
        {"detector",d.detector},{"seed",d.seed},{"curve",Json::array()},{"links",Json::array()}};
    j["frequency"]=d.frequency;
    j["beats"]=d.beats;
    j["phase"]=d.phase;
    j["skew"]=d.skew;
    j["smooth"]=d.smooth;
    j["restart"]=d.restart;
    j["steps"]=d.steps;
    j["gain"]=d.gain;
    j["attack"]=d.attack;
    j["release"]=d.release;
    j["highpass"]=d.highpass;
    j["lowpass"]=d.lowpass;
    j["floor"]=d.floor;
    j["ceiling"]=d.ceiling;
    for(auto& q:d.curve.points)j["curve"].push_back({q.t,q.value,q.bend,q.hold});
    for(auto& l:d.links)j["links"].push_back({{"target",storedTarget(l.target,5+macroCount)},{"low",l.low},{"high",l.high},{"relative",l.relative},{"enabled",l.enabled}});
    return j;
}
Modulator loadMotion(const Json& j){
    Modulator d;
    d.id=j.value("id",d.id);if(!d.id)d.id=newId();
    d.name=label(j,"name");d.source=j.value("source",Id{});
    d.wave=ModWave(num(j,"wave",0,0,int(ModWave::Count)-1));
    d.detector=num(j,"detector",0,0,5);d.seed=j.value("seed",d.seed);
    d.sync=flag(j,"sync",true);d.enabled=flag(j,"enabled",true);
    d.frequency=num(j,"frequency",d.frequency,0.01f,40.f);
    d.beats=num(j,"beats",d.beats,0.015625f,128.f);
    d.phase=num(j,"phase",d.phase,0.f,360.f);
    d.skew=num(j,"skew",d.skew,-98.f,98.f);
    d.smooth=num(j,"smooth",d.smooth,0.f,2000.f);
    d.restart=num(j,"restart",d.restart,0.f,256.f);
    d.steps=num(j,"steps",d.steps,0.f,64.f);
    d.gain=num(j,"gain",d.gain,-36.f,48.f);
    d.attack=num(j,"attack",d.attack,0.f,2000.f);
    d.release=num(j,"release",d.release,0.f,5000.f);
    d.highpass=num(j,"highpass",d.highpass,0.f,18000.f);
    d.lowpass=num(j,"lowpass",d.lowpass,20.f,20000.f);
    d.floor=num(j,"floor",d.floor,-96.f,6.f);
    d.ceiling=num(j,"ceiling",d.ceiling,-95.f,12.f);
    if(j.at("links").size()>motionTargets||j.at("curve").size()>256)
        throw Error(tr("Слишком много назначений или точек","Too many modulator destinations or points"));
    for(auto& it:j.at("links")){
        auto t=loadedTarget(num(it,"target",-1,0,motionTargets-1),5+macroCount);
        if(t<0||d.link(t))continue;
        auto& l=d.connect(t);l.enabled=flag(it,"enabled",true);l.relative=flag(it,"relative",true);
        auto p=modRange(t,l.relative);
        l.low=num(it,"low",l.low,p.min,p.max);l.high=num(it,"high",l.high,p.min,p.max);
    }
    for(auto& q:j.at("curve")){
        double t=clamp(q.at(0).get<double>(),0.,1.);
        if(!d.curve.points.empty()&&t<=d.curve.points.back().t)continue;
        d.curve.points.push_back({t,clamp(finite(q.at(1).get<float>()),0.f,1.f),
            clamp(finite(q.at(2).get<float>()),-.99f,.99f),q.at(3).get<bool>()});
    }
    d.constrain();return d;
}
Json saveMacros(const Macros& data){
    Json j={{"dials",Json::array()},{"mappings",Json::array()},{"states",Json::array()}};
    for(auto& d:data.modulators)j["modulators"].push_back(saveMotion(d));
    for(auto& d:data.dials)j["dials"].push_back({{"name",d.name},{"protect",d.protect},{"value",d.value}});
    for(auto& m:data.mappings)j["mappings"].push_back({{"macro",m.macro},{"slot",m.slot},{"arg",m.arg},
        {"plugin",m.pluginName},{"pluginId",m.pluginId},{"low",m.low},{"high",m.high},{"curve",m.curve},{"enabled",m.on},{"start",m.start},{"end",m.end}});
    for(auto& s:data.states)j["states"].push_back({{"name",s.name},{"values",s.values}});
    return j;
}
void loadMacros(Macros& data,const Json& j,Chain& fx){
    auto& dials=j.at("dials");auto& states=j.at("states");
    if(dials.size()>macroCount||states.size()>macroVariants||j.at("mappings").size()>maxMappings)
        throw Error(tr("Слишком много макросов","Too many macro assignments"));
    data={};
    if(j.contains("modulators")){
        if(j.at("modulators").size()>maxModulators)throw Error(tr("Слишком много модуляторов","Too many modulators"));
        std::set<Id> ids;
        for(auto& item:j.at("modulators")){
            auto d=loadMotion(item);
            if(!ids.insert(d.id).second)throw Error(tr("Повторяющийся ID модулятора","Duplicate modulator ID"));
            data.modulators.push_back(std::move(d));
        }
    }
    for(size_t i=0;i<dials.size();++i){
        auto& d=dials.at(i);
        data.dials[i]={label(d,"name"),num(d,"value",50.f,0.f,100.f),flag(d,"protect")};
    }
    for(auto& m:j.at("mappings")){
        MacroMap link;link.macro=num(m,"macro",0,0,macroCount-1);link.slot=m.value("slot",Id{});
        link.arg=num(m,"arg",0,-1,65535);link.pluginName=label(m,"plugin");link.pluginId=m.value("pluginId",uint32_t{});
        auto* slot=findSlot(fx,link.slot);
        if(!slot||!link.valid(*slot)||data.find(link.slot,link.arg))continue;
        auto def=link.range(*slot);
        link.low=num(m,"low",def.min,def.min,def.max);link.high=num(m,"high",def.max,def.min,def.max);
        link.curve=num(m,"curve",0.f,-100.f,100.f);link.on=flag(m,"enabled",true);
        link.start=num(m,"start",0.f,0.f,99.f);link.end=num(m,"end",100.f,link.start+1.f,100.f);
        data.mappings.push_back(std::move(link));
    }
    for(size_t i=0;i<states.size();++i){
        auto& s=data.states[i];auto& row=states.at(i);
        s.name=label(row,"name");
        auto& values=row.at("values");
        for(size_t k=0;k<std::min(values.size(),s.values.size());++k)
            s.values[k]=clamp(finite(values.at(k).get<float>()),0.f,100.f);
    }
}
Json serializeBus(const Bus& b,const Path& base) {
    Json j={{"id",b.id},{"name",b.name},{"output",b.output},{"volume",b.volume},{"pan",b.pan},{"width",b.width},{"a",b.sends[0].amount},{"b",b.sends[1].amount},
        {"preA",b.sends[0].pre},{"preB",b.sends[1].pre},{"trackDelay",b.trackDelay},{"xf",b.crossfade},{"xfGroup",b.crossGroup},{"xfLaw",int(b.crossLaw)},
        {"mute",b.mute},{"solo",b.solo},{"mono",b.mono},{"invert",b.invert},{"bypass",b.bypass},{"chain",chainTo(b.fx,base)},{"automation",Json::array()}};
    if(b.trim)j["trim"]=b.trim;
    if(!b.macros.empty())j["macros"]=saveMacros(b.macros);
    for(int k=0;k<maxReturns;++k){
        auto& send=b.sends[k];
        if(send==Send{}||(k<2&&!send.mute&&send.pan==0))continue;
        j["sends"].push_back({{"index",k},{"amount",send.amount},{"pre",send.pre},{"pan",send.pan},{"mute",send.mute}});
    }
    for(auto& l:b.lanes){
        Json a={{"target",l.target==Target::Trim?int(l.target):storedTarget(int(l.target),8)},{"slot",l.slot},{"index",l.param},{"on",l.enabled},{"points",Json::array()}};
        if(l.midiCC>=0){a["cc"]=l.midiCC;a["channel"]=l.midiChannel;}
        if(!l.pluginName.empty()){a["pluginId"]=l.pluginId;a["pluginName"]=l.pluginName;}
        for(auto& q:l.points){
            if(q.bend||q.hold)a["points"].push_back({q.t,q.value,q.bend,q.hold});
            else a["points"].push_back({q.t,q.value});
        }
        j["automation"].push_back(std::move(a));
    }
    return j;
}
void getBus(Bus& b,const Json& j) {
    b.id=j.value("id",b.id);b.name=label(j,"name");b.output=j.value("output",Id{});b.volume=num(j,"volume",0.f,-100.f,24.f);
    b.pan=num(j,"pan",0.f,-1.f,1.f);b.width=num(j,"width",1.f,0.f,2.f);
    b.sends[0].amount=num(j,"a",0.f,0.f,1.f);b.sends[1].amount=num(j,"b",0.f,0.f,1.f);
    b.trim=num(j,"trim",0.f,-24.f,24.f);
    b.trackDelay=num(j,"trackDelay",0.,-250.,250.);
    b.sends[0].pre=flag(j,"preA");b.sends[1].pre=flag(j,"preB");
    if(j.contains("sends")){
        const auto& taps=j.at("sends");
        auto invalid=[](){throw Error(tr("Повреждён посыл","Invalid send"));};
        if(!taps.is_array()||taps.size()>maxReturns)invalid();
        std::array<bool,maxReturns> used{};
        for(auto& x:taps){
            int k=x.at("index").get<int>();
            if(k<0||k>=maxReturns||used[k])invalid();
            used[k]=true;
            b.sends[k]={num(x,"amount",0.f,0.f,1.f),num(x,"pan",0.f,-1.f,1.f),flag(x,"pre"),flag(x,"mute")};
        }
    }
    b.crossfade=num(j,"xf",0.f,-1.f,1.f);b.crossGroup=num(j,"xfGroup",0,-1,1);
    b.crossLaw=CrossLaw(num(j,"xfLaw",0,0,int(CrossLaw::Count)-1));
    b.mute=flag(j,"mute");b.solo=flag(j,"solo");b.mono=flag(j,"mono");b.invert=flag(j,"invert");b.bypass=flag(j,"bypass");
    b.fx=chainFrom(j.at("chain"));
    if(j.contains("macros"))loadMacros(b.macros,j.at("macros"),b.fx);
    if(!j.contains("automation"))return;
    if(j.at("automation").size()>512)throw Error(tr("Слишком много дорожек автоматизации","Too many automation lanes"));
    for(auto& a:j.at("automation")){
        int encoded=num(a,"target",0,0,int(Target::Trim));
        Lane l;l.target=encoded==int(Target::Trim)?Target::Trim:Target(loadedTarget(encoded,8));l.slot=a.value("slot",Id{});
        l.param=num(a,"index",0,0,65535);l.enabled=flag(a,"on",true);
        if(l.target==Target::Macro&&(l.slot||l.param>=macroCount))continue;
        if((l.target==Target::Crossfade||l.target==Target::Trim)&&(l.slot||l.param))continue;
        l.pluginId=a.value("pluginId",uint32_t{});
        l.pluginName=label(a,"pluginName");
        l.midiCC=num(a,"cc",-1,-1,127);l.midiChannel=num(a,"channel",0,0,16);
        float lo=0,hi=1;
        switch(l.target){case Target::Trim:lo=-24;hi=24;break;case Target::Volume:lo=-100;hi=24;break;case Target::Pan:case Target::Crossfade:lo=-1;break;
            case Target::Width:hi=2;break;case Target::Parameter:lo=-100;hi=24000;break;case Target::Macro:hi=100;break;default:break;}
        for(auto& pair:a.at("points")){
            double time=clamp(pair.at(0).get<double>(),0.,86400.);
            float v=clamp(pair.at(1).get<float>(),lo,hi);
            float bend=pair.size()>2?clamp(finite(pair.at(2).get<float>()),-.985f,.985f):0;
            l.points.push_back({time,v,bend,pair.size()>3&&pair.at(3).get<bool>()});
        }
        auto& lanePoints=l.points.edit();
        std::sort(lanePoints.begin(),lanePoints.end(),[](Point a,Point b){return a.t<b.t;});
        b.lanes.push_back(std::move(l));
    }
}
Path resolved(const Path& root,const string& name){
    if(name.empty())return {};
    auto file=path(name);
    if(!file.is_absolute())file=root/file;
    return file.lexically_normal();
}
string localPath(const Path& base,const Path& file) {
    if(file.empty())return {};
    auto rel=file.lexically_relative(base);
    if(!rel.empty()&&*rel.begin()!="..")return utf8(rel);
    return utf8(file);
}
}
bool samePlugin(const plug::Info& a,const plug::Info& b){return plug::compatible(a,b);}
void reconnect(Chain& chain,int rate,const Paths& paths,const Preferences& prefs,vector<string>& warnings){
    for(auto& m:chain)if(m.missing()){
        auto candidate=plug::resolvePlugin(m.info,prefs.plugins,prefs.relinkVst);
        if(!candidate){warnings.push_back(m.info.name+tr(" — добавьте плагин в каталог"," — add the plug-in to your library"));continue;}
        try{
            auto instance=plug::Bridge::create(paths.binary,*candidate,rate,m.state?std::span<const uint8_t>(*m.state):std::span<const uint8_t>{});
            m.info=std::move(*candidate);
            m.plugin=std::move(instance);
        }catch(const std::exception& e){warnings.push_back(m.info.name+" — "+e.what());}
    }
}
void Preferences::read(const Paths& paths){
    // Preview builds wrote "english":false even if the user never picked a language.
    // Use English on first launch or migration, then honour the saved locale.
    ml::english=english=true;
    auto file=paths.data/"settings.json";
    if(!fs::is_regular_file(file))return;
    auto j=jsonFrom(file,16*1024*1024);
    ml::english=english=!j.contains("uiLanguage")||j.at("uiLanguage")!="ru";
    eco=flag(j,"eco");follow=flag(j,"follow",true);showHints=flag(j,"hints",true);
    confirmExit=flag(j,"confirm",true);autosave=flag(j,"autosave",true);videoImport=flag(j,"video",true);
    relinkVst=flag(j,"relink",true);dither=flag(j,"dither",true);shaped=flag(j,"shaped");verify=flag(j,"verify",true);guard=flag(j,"guard");
    colors=flag(j,"colors",true);showSeconds=flag(j,"seconds",true);askRate=flag(j,"sourceRate");snap=flag(j,"snap",true);
    software=flag(j,"software");adaptive=flag(j,"adaptive",true);
    startupView=num(j,"startupView",0,0,2);archiveSlots=num(j,"archiveSlots",10,0,20);
    navigator=num(j,"navigator",1,0,2);theme=num(j,"theme",0,0,3);fps=num(j,"fps",60,20,240);scale=num(j,"scale",100,75,175);
    rate=sampleRate(j.value("rate",48000));format=num(j,"format",1,0,int(formats.size()-1));
    historyMinutes=num(j,"minutes",2,1,30);tail=num(j,"tail",0,0,30);
    launchGrid=num(j,"launchGrid",4,0,16);defaultGrid=num(j,"grid",4,1,32);
    volume=num(j,"monitor",-6.f,-80.f,6.f);target=num(j,"target",-14.f,-36.f,-5.f);ceiling=num(j,"ceiling",-1.f,-12.f,0.f);
    audio.output=label(j,"output");audio.input=label(j,"input");
    audio.cueOutput=label(j,"cueOutput");
    audio.mainPair=num(j,"mainPair",0,0,3);audio.cuePair=num(j,"cuePair",-1,-1,3);
    audio.inputPair=num(j,"inputPair",-1,-1,3);
    audio.asio={};
#ifdef _WIN64
    if(auto it=j.find("asio");it!=j.end()&&it->is_object()){
        auto& card=audio.asio;
        card.name=label(*it,"name");card.rate=num(*it,"rate",48000,8000,384000);
        card.block=num(*it,"buffer",256,1,8192);card.minimum=num(*it,"min",0,0,8192);
        card.maximum=num(*it,"max",8192,0,1048576);card.granularity=num(*it,"step",0,-1,8192);
        card.inputs=num(*it,"inputs",0,0,maxInputs);card.outputs=num(*it,"outputs",2,2,8);
        card.inputLatency=num(*it,"inLatency",0,0,768000);card.outputLatency=num(*it,"outLatency",0,0,768000);
        audio.nativeBuffer=flag(*it,"native",true);audio.compensateIO=flag(*it,"compensate",true);
        for(int i=0;i<8;++i){
            auto a=fmt("in%d",i),b=fmt("out%d",i);
            card.inputNames[i]=label(*it,a.c_str());card.outputNames[i]=label(*it,b.c_str());
        }
    }
#endif
    if((!audio.asio&&audio.output.empty())||(audio.mainPair==audio.cuePair&&!audio.separate()))audio.cuePair=-1;
    auto& room=audio.room;
    room.profile=ListenProfile(num(j,"listenProfile",0,0,int(ListenProfile::Count)-1));
    room.cueDb=num(j,"cueGain",-12.f,-72.f,0.f);room.mix=num(j,"cueMix",0.f,0.f,100.f);
    room.crossfeed=num(j,"crossfeed",38.f,0.f,100.f);room.privateClick=flag(j,"privateClick",true);
    audio.threads=num(j,"dspThreads",0,0,8);
    audio.block=num(j,"block",512,64,blockMax);audio.periods=num(j,"periods",3,audio.asio?1:2,8);
    scopeSize=num(j,"fftSize",2,0,6);scopeWindow=num(j,"fftWindow",0,0,3);
    scopeSpeed=num(j,"fftSpeed",1,0,3);scopeRange=num(j,"fftRange",2,0,4);scopeTilt=num(j,"fftSlope",0,0,4);
    scopeStereo=flag(j,"fftField",true);scopeOverlap=flag(j,"fftOverlap",true);
    audio.recordOffset=num(j,"offset",0.,-500.,500.);
    record.source=RecordSource(num(j,"recordSource",0,0,4));
    record.channels=RecordChannels(num(j,"recordChannels",0,0,3));
    record.range=RecordSpan(num(j,"recordSpan",0,0,2));
    record.gain=num(j,"recordGain",0.f,-36.f,24.f);record.bars=num(j,"countIn",0,0,4);
    record.replace=flag(j,"recordReplace");record.monitor=false;
    midiOutputs={};
    if(j.contains("midiOut")&&j["midiOut"].is_array()){
        size_t i=0;
        for(auto& d:j["midiOut"]){
            if(i>=midiOutputs.size())break;
            auto& out=midiOutputs[i++];if(!d.is_object())continue;
            out.name=label(d,"device");out.sync=SyncMode(num(d,"sync",0,0,3));
            out.shift=num(d,"shift",0.f,-200.f,200.f);
        }
    }
    controls={};
    if(auto it=j.find("surface");it!=j.end()&&it->is_object()){
        const auto& layout=*it;
        if(auto rows=layout.find("links");rows!=layout.end()&&rows->is_array()){
            for(auto& row:*rows){
                if(controls.items.size()>=surface::capacity)break;
                if(!row.is_object())continue;
                using namespace surface;
                Mapping m;
                auto code=[&](const char* key,int value=-1){return num(row,key,value,-1,4097);};
                m.command=Command(code("command"));
                m.source={Kind(code("source")),code("number"),code("channel")};
                m.place=Place(code("place",0));m.index=code("index",0);m.argument=code("argument",0);
                m.mode=Mode(code("response",1));m.steps=code("steps",127);
                m.low=num(row,"low",0.f,0.f,1.f);m.high=num(row,"high",1.f,0.f,1.f);
                controls.set(m);
            }
        }
        controls.enabled=!controls.items.empty()&&flag(layout,"enabled");
    }
    midiInput=label(j,"midiInput");midiChannel=num(j,"midiChannel",0,0,17);
    midiTranspose=num(j,"midiTranspose",0,-48,48);midiCurve=num(j,"midiCurve",0,0,3);
    midiSustain=flag(j,"midiSustain",true);midiWrite=flag(j,"midiWrite",true);
    mediaPath=path(label(j,"library"));renderPath=path(label(j,"destination"));
    queueWorkers=num(j,"renderWorkers",1,1,4);
    if(j.contains("renderPresets")){
        renderPresets.clear();
        for(const auto& item:j["renderPresets"]){
            if(renderPresets.size()>=64)break;
            if(!item.is_object())continue;
            RenderPreset p;
            p.name=label(item,"name");
            if(p.name.empty())continue;
            p.mask=num(item,"mask",2u,1u,(1u<<formats.size())-1u);
            p.target=num(item,"target",-14.f,-36.f,-5.f);p.ceiling=num(item,"ceiling",-1.f,-12.f,0.f);
            auto& opt=p.settings;
            opt.rate=num(item,"rate",0,0,192000);opt.span.tail=num(item,"tail",0.,0.,30.);
            opt.normalize=flag(item,"level");opt.guard=flag(item,"guard");
            opt.dither=flag(item,"dither",true);opt.shaped=flag(item,"shaped");
            opt.verify=flag(item,"verify",true);opt.report=flag(item,"report");
            p.validate();
            renderPresets.push_back(std::move(p));
        }
    }
    if(auto it=j.find("browser");it!=j.end()&&it->is_object()){
        browser={};
        browser.autoplay=flag(*it,"autoplay");browser.repeat=flag(*it,"repeat");
        browser.volume=num(*it,"volume",-12.f,-48.f,0.f);
        if(it->contains("colors")&&(*it)["colors"].is_array()){
            int i=0;
            for(auto& value:(*it)["colors"])if(i<8&&value.is_string())browser.names[i++]=value.get<string>();
        }
        if(it->contains("labels")&&(*it)["labels"].is_array())for(auto& x:(*it)["labels"]){
            if(browser.labels.size()>=2048)break;
            if(!x.is_object()||!x.contains("key")||!x["key"].is_string())continue;
            browser.assign(x["key"].get<string>(),num(x,"color",1,1,8),label(x,"tags"));
        }
    }
    if(j.contains("folders")){folders.clear();for(auto& x:j["folders"])folders.push_back(path(x.get<string>()));}
    if(j.contains("recent")){recent.clear();for(auto& x:j["recent"])recent.push_back(path(x.get<string>()));}
    if(j.contains("plugins")){plugins.clear();for(auto& x:j["plugins"])plugins.push_back(pluginFrom(x));}
    pluginCache={};
    if(auto it=j.find("vstCatalog");it!=j.end()&&it->is_object()){
        pluginCache.timeout=num(*it,"timeout",15,3,120);
        if(it->contains("stars")&&it->at("stars").is_array())for(auto& x:it->at("stars"))
            if(x.is_string()&&x.get_ref<const string&>().size()<512)pluginCache.favorites.insert(x.get<string>());
        if(it->contains("files")&&it->at("files").is_array())for(auto& x:it->at("files")){
            if(!x.is_object()||pluginCache.records.size()>=65536)continue;
            auto file=path(label(x,"file"));
            if(!file.is_absolute()||!plug::isPlugin(file))continue;
            auto& target=pluginCache.records[file];
            target.binary=path(label(x,"binary"));target.error=label(x,"error");
            if(x.contains("bytes")&&x["bytes"].is_number_integer())target.bytes=x["bytes"].get<int64_t>();
            if(x.contains("modified")&&x["modified"].is_number_integer())target.modified=x["modified"].get<int64_t>();
            target.pinned=flag(x,"pin");target.ignored=flag(x,"ignore");
        }
        std::erase_if(plugins,[&](auto& p){return pluginCache.disabled(p.file);});
    }
}
void Preferences::save(const Paths& paths)const{
    Json j={{"software",software},{"adaptive",adaptive},{"uiLanguage",english?"en":"ru"},{"english",english},{"eco",eco},{"follow",follow},{"hints",showHints},{"confirm",confirmExit},{"autosave",autosave},
        {"video",videoImport},{"relink",relinkVst},{"dither",dither},{"shaped",shaped},{"verify",verify},{"guard",guard},{"colors",colors},
        {"seconds",showSeconds},{"navigator",navigator},{"startupView",startupView},{"archiveSlots",archiveSlots},{"sourceRate",askRate},{"snap",snap},{"theme",theme},{"fps",fps},{"scale",scale},{"rate",rate},
        {"format",format},{"minutes",historyMinutes},{"tail",tail},{"launchGrid",launchGrid},{"grid",defaultGrid},{"monitor",volume},
        {"fftSize",scopeSize},{"fftWindow",scopeWindow},{"fftSpeed",scopeSpeed},{"fftRange",scopeRange},
        {"fftSlope",scopeTilt},{"fftField",scopeStereo},{"fftOverlap",scopeOverlap},
        {"cueOutput",audio.cueOutput},{"mainPair",audio.mainPair},{"cuePair",audio.cuePair},{"inputPair",audio.inputPair},
        {"listenProfile",int(audio.room.profile)},{"cueGain",audio.room.cueDb},{"cueMix",audio.room.mix},
        {"crossfeed",audio.room.crossfeed},{"privateClick",audio.room.privateClick},
        {"target",target},{"ceiling",ceiling},{"input",audio.input},{"output",audio.output},{"block",audio.block},{"periods",audio.periods},{"dspThreads",audio.threads},
        {"midiInput",midiInput},{"midiChannel",midiChannel},{"midiTranspose",midiTranspose},{"midiCurve",midiCurve},
        {"midiSustain",midiSustain},{"midiWrite",midiWrite},
        {"recordSource",int(record.source)},{"recordChannels",int(record.channels)},{"recordSpan",int(record.range)},
        {"recordGain",record.gain},{"countIn",record.bars},{"recordReplace",record.replace},
        {"offset",audio.recordOffset},{"library",utf8(mediaPath)},{"destination",utf8(renderPath)},
        {"folders",Json::array()},{"recent",Json::array()},{"plugins",Json::array()}};
    for(auto& out:midiOutputs)
        j["midiOut"].push_back({{"device",out.name},{"sync",int(out.sync)},{"shift",out.shift}});
    auto& layout=j["surface"];
    layout={{"enabled",controls.enabled},{"links",Json::array()}};
    for(auto& binding:controls.items){
        if(!binding.valid())continue;
        layout["links"].push_back({{"command",int(binding.command)},{"source",int(binding.source.kind)},
            {"number",binding.source.number},{"channel",binding.source.channel},{"place",int(binding.place)},
            {"index",binding.index},{"argument",binding.argument},{"response",int(binding.mode)},
            {"low",binding.low},{"high",binding.high},{"steps",binding.steps}});
    }
    auto& library=j["browser"];
    library={{"autoplay",browser.autoplay},{"repeat",browser.repeat},{"volume",browser.volume},
        {"colors",browser.names},{"labels",Json::array()}};
    for(auto& [key,mark]:browser.labels)
        library["labels"].push_back({{"key",key},{"color",mark.color},{"tags",mark.tags}});
    j["renderWorkers"]=queueWorkers;
    j["renderPresets"]=Json::array();
    for(auto& p:renderPresets){
        auto& opt=p.settings;
        j["renderPresets"].push_back({{"name",p.name},{"mask",p.mask},{"rate",opt.rate},{"target",p.target},{"ceiling",p.ceiling},
            {"level",opt.normalize},{"guard",opt.guard},{"dither",opt.dither},{"shaped",opt.shaped},{"verify",opt.verify},
            {"report",opt.report},{"tail",opt.span.tail}});
    }
    for(auto& f:folders)j["folders"].push_back(utf8(f));
    for(auto& f:recent)j["recent"].push_back(utf8(f));
    for(auto& p:plugins)if(!pluginCache.disabled(p.file))j["plugins"].push_back(describe(p));
    auto& database=j["vstCatalog"];
    database={{"timeout",pluginCache.timeout},{"stars",pluginCache.favorites},{"files",Json::array()}};
    for(auto& [file,d]:pluginCache.records){
        database["files"].push_back({{"file",utf8(file)},{"binary",utf8(d.binary)},{"bytes",d.bytes},{"modified",d.modified},
            {"error",d.error},{"pin",d.pinned},{"ignore",d.ignored}});
    }
    if(audio.asio){
        auto& d=audio.asio;
        auto& a=j["asio"];
        a={{"name",d.name},{"rate",d.rate},{"buffer",d.block},{"min",d.minimum},{"max",d.maximum},{"step",d.granularity},
           {"inputs",d.inputs},{"outputs",d.outputs},{"inLatency",d.inputLatency},{"outLatency",d.outputLatency},
           {"native",audio.nativeBuffer},{"compensate",audio.compensateIO}};
        for(int i=0;i<8;++i){
            a[fmt("in%d",i)]=d.inputNames[i];a[fmt("out%d",i)]=d.outputNames[i];
        }
    }
    saveText(paths.data/"settings.json",encode(j));
}
void Preferences::remember(Path file){
    std::erase(recent,file);recent.insert(recent.begin(),std::move(file));
    if(recent.size()>10)recent.resize(10);
}

namespace {
Json saveRegion(const SampleZone& z){
    return {{"start",z.start},
        {"end",z.end},
        {"loopStart",z.loopStart},
        {"loopEnd",z.loopEnd},
        {"crossfade",z.crossfade},
        {"gain",z.gain},
        {"pan",z.pan},
        {"tune",z.tune},
        {"root",z.root},
        {"attack",z.attack},
        {"decay",z.decay},
        {"sustain",z.sustain},
        {"release",z.release},
        {"cutoff",z.cutoff},
        {"resonance",z.resonance},
        {"velocity",z.velocity},
        {"fadeIn",z.fadeIn},
        {"fadeOut",z.fadeOut},
        {"speed",z.speed},
        {"choke",z.choke},
        {"stream",z.stream},
        {"reverse",z.reverse},{"mode",int(z.mode)},{"filter",int(z.filter)}};
}
void loadRegion(const Json& j,SampleZone& z){
    z.start=j.value("start",z.start);
    z.end=j.value("end",z.end);
    z.loopStart=j.value("loopStart",z.loopStart);
    z.loopEnd=j.value("loopEnd",z.loopEnd);
    z.crossfade=j.value("crossfade",z.crossfade);
    z.gain=j.value("gain",z.gain);
    z.pan=j.value("pan",z.pan);
    z.tune=j.value("tune",z.tune);
    z.root=j.value("root",z.root);
    z.attack=j.value("attack",z.attack);
    z.decay=j.value("decay",z.decay);
    z.sustain=j.value("sustain",z.sustain);
    z.release=j.value("release",z.release);
    z.cutoff=j.value("cutoff",z.cutoff);
    z.resonance=j.value("resonance",z.resonance);
    z.velocity=j.value("velocity",z.velocity);
    z.fadeIn=j.value("fadeIn",z.fadeIn);
    z.fadeOut=j.value("fadeOut",z.fadeOut);
    z.speed=j.value("speed",z.speed);
    z.choke=j.value("choke",z.choke);
    z.stream=j.value("stream",z.stream);
    z.reverse=j.value("reverse",z.reverse);
    z.mode=SampleMode(num(j,"mode",int(z.mode),0,3));z.filter=SampleFilter(num(j,"filter",0,0,3));
    z.constrain();
}
}
string encodeProject(Project p,const Path& dest,bool snapshotPlugins){
    if(snapshotPlugins)p.capturePlugins(true);
    auto base=fs::absolute(dest).parent_path();
    Json root={{"type","MasterLab"},{"version",2},{"title",p.title},{"rate",p.rate},{"bpm",p.bpm},{"numerator",p.signature.numerator},{"denominator",p.signature.denominator},
        {"root",p.key.root},{"scale",p.key.scale},{"scaleFold",p.key.fold},{"scaleSnap",p.key.snap},{"ghostNotes",p.key.ghost},
        {"target",p.target},{"ceiling",p.ceiling},
        {"loop",p.loop},{"loopStart",p.loopStart},{"loopEnd",p.loopEnd},{"master",serializeBus(p.master,base)},
        {"returns",Json::array()},{"tracks",Json::array()},{"markers",Json::array()},
        {"reference",localPath(base,p.ref().file)},{"refGain",p.ref().gain},{"refOffset",p.ref().offset},
        {"refIndex",p.referenceIndex},{"references",Json::array()}};
    for(auto& asset:media::inventory(p))if(asset.stamp.code){
        auto& m=asset.stamp;
        if(asset.src&&asset.src->file!=asset.key.file){
            std::error_code ec;
            auto size=fs::file_size(asset.key.file,ec);
            m.bytes=ec?0:size;
        }
        root["media"].push_back({{"file",localPath(base,asset.key.file)},{"stream",asset.key.stream},
            {"cover",asset.key.cover},{"pcm",m.code},{"bytes",m.bytes},{"frames",m.count},{"rate",m.rate},{"channels",m.channels}});
    }
    for(auto& channel:p.returns)root["returns"].push_back(serializeBus(channel,base));
    if(p.tempoMap)root["tempoMap"]=saveTiming(*p.tempoMap);
    if(!p.patterns.empty())root["patterns"]=savePatterns(p);
    if(!p.editGroups.empty()){
        root["editGroups"]=Json::array();
        for(auto& g:p.editGroups)root["editGroups"].push_back({{"index",g.index},{"name",g.name},{"members",g.tracks},
            {"active",g.enabled},{"edges",g.edges},{"levels",g.levels},{"takes",g.takes}});
    }
    for(auto& ref:p.references)root["references"].push_back({{"source",localPath(base,ref.file)},
        {"gain",ref.gain},{"offset",ref.offset},{"start",ref.start},{"end",ref.end},{"weight",ref.weight}});
    root["scenes"]=Json::array();
    for(auto& s:p.scenes)root["scenes"].push_back({{"name",s.name},{"color",s.color},{"stopEmpty",s.stopEmpty},{"follow",serializeFollow(s.follow)}});
    root["groups"]=Json::array();
    for(auto& g:p.groups)root["groups"].push_back(serializeBus(g,base));
    for(auto& t:p.tracks) {
        auto j=serializeBus(t,base);j["color"]=t.color;j["instrument"]=int(t.instrument);j["midiChannel"]=t.midiChannel;
        if(t.mpeMode)j["mpeMode"]=true;
        if(t.midiOut.enabled())j["midiOut"]={{"port",t.midiOut.port},{"channel",t.midiOut.channel},
            {"transpose",t.midiOut.transpose},{"hardwareOnly",t.midiOut.hardwareOnly},{"mpe",t.midiOut.mpe}};
        j["sampler"]=localPath(base,t.sampleFile);
        j["zone"]=saveRegion(t.sample);j["pads"]=Json::array();
        for(auto& [key,pad]:t.pads)j["pads"].push_back({{"note",key},{"name",pad.name},
            {"file",localPath(base,pad.file)},{"zone",saveRegion(pad.zone)}});
        if(!t.layers.empty()){
            j["layers"]=Json::array();
            auto range=[](const LayerRange& a)->Json{
                return {{"lo",a.lo},{"hi",a.hi},{"in",a.fadeIn},{"out",a.fadeOut},{"linear",a.linear}};
            };
            for(auto& row:t.layers)j["layers"].push_back({{"file",localPath(base,row.file)},
                {"name",row.name},{"zone",saveRegion(row.zone)},{"keys",range(row.keys)},{"vel",range(row.vel)},
                {"tracking",row.tracking},{"sequence",row.sequence},{"step",row.step},{"group",row.group},
                {"offBy",row.offBy},{"mute",row.muted},{"onRelease",row.releaseKey},
                {"sustainLoop",row.sustainLoop},{"quadratic",row.quadratic}});
        }
        j["frozen"]=localPath(base,t.frozenFile);j["attack"]=t.attack;j["release"]=t.release;j["tune"]=t.tune;
        j["clips"]=Json::array();j["takes"]=Json::array();
        for(auto* items:{&t.clips,&t.takes})for(auto& c:*items){
            Json v={{"id",c.id},{"name",c.name},{"source",localPath(base,c.file)},{"stream",c.stream},{"start",c.start},{"length",c.duration},
              {"offset",c.offset},{"speed",c.speed},{"volume",c.gain},{"in",c.fadeIn},{"out",c.fadeOut},{"curve",int(c.curve)},
              {"reverse",c.reverse},{"mute",c.muted},{"midi",c.midi},{"scene",c.scene},{"sessionOnly",c.sessionOnly},{"notes",Json::array()}};
            if(auto id=patterns::linked(p,t.id,c);id&&items==&t.clips&&patterns::find(p,id))
                v["pattern"]={{"id",id},{"beats",c.origin->beats},{"group",c.origin->group},{"ordinal",c.origin->ordinal}};
            auto saveFade=[&](const char* name,const FadeShape& s){
                if(s.custom())v[name]={{"law",int(s.law)},{"bend",s.bend},{"from",s.from},{"to",s.to}};
            };
            saveFade("inShape",c.inShape);saveFade("outShape",c.outShape);
            if(c.envelopes)v["envelopes"]=saveClipLanes(*c.envelopes);
            if(c.follow.kind!=FollowKind::Loop)v["follow"]=serializeFollow(c.follow);
            if(c.tuning&&(!c.src||c.tuning->fits(c))){
                const auto& w=*c.tuning;const auto& a=w.opt;
                Json map={{"input",localPath(base,w.file)},{"stream",w.stream},{"in",w.offset},{"duration",w.duration},
                          {"speed",w.speed},{"reverse",w.reverse},{"key",a.key.root},{"scale",a.key.scale},
                          {"strength",a.strength},{"flatten",a.flatten},{"glide",a.glide},{"transpose",a.transpose},
                          {"reference",a.reference},{"preserve",a.preserve},{"formants",a.formants},{"gate",a.gate},
                          {"certainty",a.certainty},{"minimum",a.minimum},{"range",a.range},{"channel",a.channel},{"notes",Json::array()}};
                for(auto& n:w.notes)map["notes"].push_back({n.first,n.last,n.center,n.target,n.level,n.confidence,n.manual,n.bypass});
                v["tuning"]=std::move(map);
            }
            if(c.warp){
                const auto& w=*c.warp;
                Json map={{"input",localPath(base,w.file)},{"stream",w.stream},{"in",w.offset},{"duration",w.duration},
                          {"beats",w.beats},{"bpm",w.tempo},{"reverse",w.reverse},{"formant",w.formant},
                          {"transpose",w.transpose},{"follow",w.follow},{"points",Json::array()}};
                if(w.rendered)map["rendered"]=saveTiming(*w.rendered);
                for(auto& m:w.markers)map["points"].push_back({m.source,m.beat});
                v["warp"]=std::move(map);
            }
            if(!c.controllers.empty()){
                v["controllers"]=Json::array();
                for(auto& [control,points]:c.controllers)for(auto& pt:points)
                    v["controllers"].push_back({control,pt.beat,pt.value});
            }
            for(auto& n:c.notes){
                auto& row=v["notes"].emplace_back(Json::array({n.beat,n.length,n.key,n.velocity,n.chance,n.muted,n.id}));
                if(n.release||n.deviation||n.gesture){row.push_back(int(n.deviation));row.push_back(int(n.release));}
                if(n.gesture){
                    auto& data=row.emplace_back(Json::array());
                    for(auto& line:n.gesture->lines){
                        auto& lane=data.emplace_back(Json::array());
                        for(auto& pt:line)lane.push_back({pt.phase,pt.value,pt.bend});
                    }
                }
            }
            j[items==&t.takes?"takes":"clips"].push_back(std::move(v));
        }
        root["tracks"].push_back(std::move(j));
    }
    auto& a=p.album;
    root["album"]={{"title",a.title},{"artist",a.artist},{"genre",a.genre},{"date",a.date},{"barcode",a.barcode},{"artwork",localPath(base,a.artFile)}};
    if(p.inputs!=defaultInputs()){
        root["inputs"]=Json::array();
        for(auto& input:p.inputs)root["inputs"].push_back({{"track",p.track(input.track)?input.track:0},
            {"channel",input.channel},{"gain",input.gain},{"stereo",input.stereo},{"armed",input.armed}});
    }
    for(auto& marker:p.markers)root["markers"].push_back({marker.time,marker.title,marker.artist,marker.isrc});
    root["versions"]=Json::array();
    for(auto& entry:p.versions){
        if(!entry){root["versions"].push_back(nullptr);continue;}
        Json version={{"name",entry->name},{"mix",Json::array()},{"target",entry->target},{"ceiling",entry->ceiling}};
        for(auto& b:entry->mix)version["mix"].push_back(serializeBus(b,base));
        root["versions"].push_back(std::move(version));
    }
    auto data=encode(root);
    if(data.size()>128*1024*1024)throw Error(tr("Проект превышает 128 МБ. Удалите ненужные варианты микса или крупные состояния VST.",
                                               "Project exceeds 128 MB. Remove unused mix snapshots or large VST states."));
    return data;
}
void saveProject(Project p,const Path& dest,bool snapshotPlugins){
    saveText(dest,encodeProject(std::move(p),dest,snapshotPlugins));
}
void collectProject(Project p,const Path& file,const Progress& cb) {
    const auto folder=fs::absolute(file).parent_path()/"Media";
    fs::create_directories(folder);
    std::map<const Source*,Path> collected;
    auto keep=[&](Path& f,const shared_ptr<Source>& src){
        if(!src){if(f.empty())return;throw Error(tr("Отсутствует исходный файл","Source file is missing"));}
        if(!collected.contains(src.get())){
            auto name=availableName(folder,utf8(f.stem()),".wav");
            Writer w(name,{Format::Float32,src->rate,false},src->count);
            for(int64_t i=0;i<src->count;i+=65536)w.write({src->samples+i,size_t(std::min<int64_t>(65536,src->count-i))});
            w.finish();collected[src.get()]=name;
        }
        f=collected[src.get()];
    };
    if(!p.album.artFile.empty()){
        if(!p.album.artwork)throw Error(tr("Укажите обложку альбома заново","Relink the album artwork"));
        p.album.artFile=availableName(folder,"Cover",p.album.artwork->suffix());
        saveText(p.album.artFile,p.album.artwork->encoded);
    }
    auto keepImpulses=[&](Bus& bus){
        for(auto& s:bus.fx)if(s.impulse&&s.impulse->preset<0){
            auto ir=make_shared<Impulse>(*s.impulse);
            if(!ir->src)throw Error(tr("Укажите файл импульса IR заново","Relink the impulse file"));
            keep(ir->file,ir->src);s.impulse=std::move(ir);
        }
    };
    p.eachBus(keepImpulses);
    for(auto& slot:p.versions)if(slot){
        auto copy=make_shared<MixVersion>(*slot);
        for(auto& b:copy->mix)keepImpulses(b);
        slot=std::move(copy);
    }
    for(auto& ref:p.references)keep(ref.file,ref.src);
    for(size_t i=0;i<p.tracks.size();++i){
        auto& t=p.tracks[i];keep(t.sampleFile,t.sampler);t.sample.stream=0;keep(t.frozenFile,t.frozen);
        for(auto& [key,pad]:t.pads){keep(pad.file,pad.src);pad.zone.stream=0;}
        if(!t.layers.empty())for(auto& row:t.layers.edit()){keep(row.file,row.src);row.zone.stream=0;}
        for(auto* items:{&t.clips,&t.takes})for(auto& c:*items)if(!c.midi){
            keep(c.file,c.src);c.stream=0;
            if(c.tuning&&(!c.src||c.tuning->fits(c))){
                auto view=make_shared<TuneMap>(*c.tuning);
                keep(view->file,view->src);view->stream=0;c.tuning=std::move(view);
            }
            if(c.warp){
                auto w=make_shared<WarpMap>(*c.warp);
                keep(w->file,w->src);w->stream=0;c.warp=std::move(w);
            }
        }
        progress(cb,float(i+1)/(p.tracks.size()+1));
    }
    saveProject(std::move(p),file,false);progress(cb,1);
}
LoadResult loadProject(const Path& file,const Paths& paths,const Preferences& prefs,const Progress& cb){
    auto root=jsonFrom(file);identify(root,"MasterLab");
    LoadResult r;auto& p=r.project;
    auto base=fs::absolute(file).parent_path();
    auto index=make_shared<media::Index>();
    if(auto it=root.find("media");it!=root.end()){
        if(!it->is_array()||it->size()>300000)throw Error(tr("Повреждён список файлов","Invalid media index"));
        for(auto& a:*it)if(a.is_object()&&a.contains("pcm")&&a["pcm"].is_number_unsigned()){
            media::Key key{resolved(base,label(a,"file")),num(a,"stream",0,0,127),flag(a,"cover")};
            if(key.file.empty())continue;
            media::Stamp stamp{a["pcm"].get<uint64_t>(),a.value("bytes",uint64_t{}),
                num<int64_t>(a,"frames",0,0,1000000000000ll),num(a,"rate",0,0,384000),num(a,"channels",0,0,128)};
            if(stamp.code&&(key.cover||(stamp.rate>=8000&&stamp.count)))index->saved.emplace(std::move(key),stamp);
        }
    }
    p.mediaIndex=index;
    std::map<std::pair<Path,int>,shared_ptr<Source>> cache;
    auto source=[&](Path f,int stream=0){
        auto [it,first]=cache.try_emplace({f,stream});
        auto& s=it->second;
        if(first&&!f.empty()){
            try{
                s=importMedia(f,paths,{},stream);
                auto known=index->saved.find({f,stream});
                if(known!=index->saved.end()&&!known->second.matches(media::identify(*s))){
                    // Preserve all timing edits until the user accepts a changed source.
                    s.reset();
                    r.warnings.push_back(utf8(f.filename())+tr(" — аудио изменилось, подтвердите замену"," — audio changed, review replacement"));
                }
            }
            catch(const std::exception& e){r.warnings.push_back(utf8(f.filename())+" — "+e.what());}
        }
        return s;
    };
    auto loadIR=[&](Bus& b){
        for(auto& s:b.fx)if(s.impulse&&s.impulse->preset<0){
            auto ir=make_shared<Impulse>(*s.impulse);
            ir->file=resolved(base,utf8(ir->file));ir->src=source(ir->file);
            if(ir->file.empty())r.warnings.push_back(tr("Отсутствует импульс IR","Missing impulse response"));
            s.impulse=std::move(ir);
        }
    };
    p.title=label(root,"title",utf8(file.stem()));p.rate=sampleRate(root.value("rate",48000));
    p.key.root=num(root,"root",0,0,11);p.key.scale=num(root,"scale",0,0,scaleCount-1);
    p.key.snap=flag(root,"scaleSnap",true);p.key.fold=flag(root,"scaleFold");p.key.ghost=flag(root,"ghostNotes");
    p.signature={num(root,"numerator",4,1,32),num(root,"denominator",4,1,32)};
    if(!p.signature.valid())p.signature={};
    p.bpm=num(root,"bpm",120.,30.,320.);
    if(root.contains("tempoMap"))static_cast<Timebase&>(p)=loadTiming(root.at("tempoMap"));
    p.target=num(root,"target",-14.f,-36.f,-5.f);
    p.ceiling=num(root,"ceiling",-1.f,-12.f,0.f);p.loop=flag(root,"loop");
    p.loopStart=num(root,"loopStart",0.,0.,86400.);p.loopEnd=num(root,"loopEnd",0.,0.,86400.);
    if(root.contains("references")){
        auto& refs=root.at("references");int i=0;
        p.referenceIndex=num(root,"refIndex",0,0,referenceCount-1);
        for(auto& v:refs){
            if(i>=referenceCount)break;
            auto& ref=p.references[i++];
            ref.file=resolved(base,label(v,"source"));ref.src=source(ref.file);
            ref.gain=num(v,"gain",0.f,-48.f,24.f);ref.offset=num(v,"offset",0.,-86400.,86400.);
            ref.start=num(v,"start",0.,0.,86400.);ref.end=num(v,"end",0.,0.,86400.);
            ref.weight=num(v,"weight",1.f,0.f,1.f);ref.constrain();
        }
    }else{
        auto& ref=p.ref();
        ref.file=resolved(base,label(root,"reference"));ref.src=source(ref.file);
        ref.gain=num(root,"refGain",0.f,-48.f,24.f);ref.offset=num(root,"refOffset",0.,-86400.,86400.);
    }
    getBus(p.master,root.at("master"));
    auto& returns=root.at("returns");
    if(!returns.is_array()||returns.size()<2||returns.size()>maxReturns)
        throw Error(tr("Неверное число возвратов","Invalid return count"));
    p.returns.resize(returns.size());
    for(size_t i=0;i<returns.size();++i)getBus(p.returns[i],returns.at(i));
    if(root.contains("scenes")){
        const auto& scenes=root.at("scenes");
        if(!scenes.is_array()||scenes.size()>p.scenes.size())throw Error(tr("Некорректное число сцен","Invalid scenes"));
        for(size_t i=0;i<scenes.size();++i){
            auto& in=scenes[i];auto& to=p.scenes[i];
            to.name=label(in,"name");to.color=num(in,"color",-1,-1,7);to.stopEmpty=flag(in,"stopEmpty",true);
            if(in.contains("follow"))to.follow=parseFollow(in.at("follow"));
        }
    }
    if(root.contains("groups")){
        const auto& groups=root.at("groups");
        if(!groups.is_array()||groups.size()>maxGroups)throw Error(tr("Некорректное число групп","Invalid group count"));
        for(auto& item:groups)getBus(p.groups.emplace_back(),item);
    }
    if(!root.at("tracks").is_array()||root.at("tracks").size()>maxTracks)throw Error(tr("Недопустимое количество дорожек","Invalid track count"));
    for(auto& j:root.at("tracks")){
        auto& t=p.tracks.emplace_back();getBus(t,j);
        t.midiChannel=num(j,"midiChannel",-1,-1,15);t.mpeMode=flag(j,"mpeMode",false);
        if(j.contains("midiOut")&&j["midiOut"].is_object()){
            auto& o=j["midiOut"];
            t.midiOut={num(o,"port",-1,-1,midiOutputCount-1),num(o,"channel",0,0,15),
                num(o,"transpose",0,-48,48),flag(o,"hardwareOnly",false),flag(o,"mpe",false)};
            if(t.midiOut.mpe)t.midiOut.channel=0;
            for(auto& other:p.tracks)if(&t!=&other&&t.midiOut.conflicts(other.midiOut)){
                t.midiOut={};
                break;
            }
        }
        t.color=num(j,"color",0,0,7);t.instrument=Instrument(num(j,"instrument",4,0,int(Instrument::Multi)));
        t.attack=num(j,"attack",4.f,.1f,4000.f);t.release=num(j,"release",110.f,1.f,8000.f);t.tune=num(j,"tune",0.f,-48.f,48.f);
        if(j.contains("zone"))loadRegion(j.at("zone"),t.sample);
        t.sampleFile=resolved(base,label(j,"sampler"));t.sampler=source(t.sampleFile,t.sample.stream);
        if(j.contains("pads")){
            auto& pads=j.at("pads");
            if(!pads.is_array()||pads.size()>128)throw Error(tr("Повреждён набор пэдов","Invalid pad bank"));
            for(auto& item:pads){
                int note=num(item,"note",36,0,127);
                auto& pad=t.pads[note];
                pad.name=label(item,"name");pad.file=resolved(base,label(item,"file"));
                loadRegion(item.at("zone"),pad.zone);pad.src=source(pad.file,pad.zone.stream);
            }
        }
        if(j.contains("layers")){
            auto& layers=j.at("layers");
            if(!layers.is_array()||layers.size()>maxLayers)throw Error(tr("Повреждён мультисэмплер","Invalid multisampler"));
            auto range=[](const Json& j,LayerRange& a){
                a.lo=num(j,"lo",a.lo,0,127);a.hi=num(j,"hi",a.hi,0,127);
                a.fadeIn=num(j,"in",0,0,127);a.fadeOut=num(j,"out",0,0,127);a.linear=j.value("linear",false);
            };
            t.layers.reserve(layers.size());
            for(auto& v:layers){
                SampleLayer layer;
                layer.name=label(v,"name");layer.file=resolved(base,label(v,"file"));
                loadRegion(v.at("zone"),layer.zone);
                range(v.at("keys"),layer.keys);range(v.at("vel"),layer.vel);
                layer.tracking=num(v,"tracking",100.f,-200.f,200.f);
                layer.sequence=num(v,"sequence",1,1,128);layer.step=num(v,"step",1,1,128);
                layer.group=num(v,"group",0,0,2147483647);layer.offBy=num(v,"offBy",0,0,2147483647);
                layer.muted=v.value("mute",false);layer.releaseKey=v.value("onRelease",false);
                layer.sustainLoop=v.value("sustainLoop",false);layer.quadratic=v.value("quadratic",false);
                layer.constrain();layer.src=source(layer.file,layer.zone.stream);
                t.layers.push_back(std::move(layer));
            }
        }
        t.frozenFile=resolved(base,label(j,"frozen"));t.frozen=source(t.frozenFile);
        if(!t.frozen)t.frozenFile.clear();
        if(j.at("clips").size()>50000)throw Error(tr("Слишком много клипов","Too many clips"));
        if(j.contains("takes")&&(!j.at("takes").is_array()||j.at("takes").size()>takeLimit))
            throw Error(tr("Слишком много дублей","Too many takes"));
        for(auto* items:{&t.clips,&t.takes}){
        if(items==&t.takes&&!j.contains("takes"))continue;
        for(auto& v:j.at(items==&t.takes?"takes":"clips")){
            Clip c;c.id=v.value("id",c.id);c.name=label(v,"name");
            c.file=resolved(base,label(v,"source"));c.stream=num(v,"stream",0,0,127);
            c.start=num(v,"start",0.,0.,86400.);c.duration=num(v,"length",0.,0.,86400.);
            c.offset=num(v,"offset",0.,0.,86400.);c.speed=num(v,"speed",1.,.0625,16.);
            c.gain=num(v,"volume",0.f,-96.f,36.f);c.fadeIn=num(v,"in",0.f,0.f,86400.f);c.fadeOut=num(v,"out",0.f,0.f,86400.f);
            c.curve=Curve(num(v,"curve",2,0,fadeCurves-1));c.reverse=flag(v,"reverse");c.muted=flag(v,"mute");
            auto readFade=[&](const char* name,FadeShape& s){
                if(!v.contains(name)||!v.at(name).is_object())return;
                auto& f=v.at(name);
                s.law=Curve(num(f,"law",-1,-1,fadeCurves-1));s.bend=num(f,"bend",0.f,-.98f,.98f);
                s.from=num(f,"from",0.,0.,1.);s.to=num(f,"to",1.,s.from,1.);
            };
            readFade("inShape",c.inShape);readFade("outShape",c.outShape);
            c.scene=num(v,"scene",-1,-1,63);c.midi=flag(v,"midi");c.sessionOnly=c.scene>=0&&flag(v,"sessionOnly");
            if(v.contains("follow"))c.follow=parseFollow(v.at("follow"));
            if(v.contains("envelopes"))loadClipLanes(c,v.at("envelopes"));
            if(!c.midi)c.src=source(c.file,c.stream);
            if(!c.midi&&v.contains("tuning")){
                const auto& a=v.at("tuning");
                auto m=make_shared<TuneMap>();
                m->file=resolved(base,label(a,"input"));m->stream=num(a,"stream",0,0,127);
                m->offset=num(a,"in",0.,0.,86400.);m->duration=num(a,"duration",0.,0.,86400.);
                m->speed=num(a,"speed",1.,.0625,16.);m->reverse=flag(a,"reverse");
                m->src=source(m->file,m->stream);
                auto& o=m->opt;
                o.key.root=num(a,"key",0,0,11);o.key.scale=num(a,"scale",0,0,scaleCount-1);
                o.strength=num(a,"strength",100.f,0.f,100.f);o.flatten=num(a,"flatten",15.f,0.f,100.f);
                o.glide=num(a,"glide",45.f,0.f,300.f);o.transpose=num(a,"transpose",0.f,-12.f,12.f);
                o.reference=num(a,"reference",440.f,400.f,480.f);o.preserve=flag(a,"preserve",true);
                o.formants=num(a,"formants",0.f,-12.f,12.f);o.gate=num(a,"gate",-54.f,-84.f,-18.f);
                o.certainty=num(a,"certainty",70.f,50.f,95.f);o.minimum=num(a,"minimum",70.f,30.f,350.f);
                o.range=num(a,"range",0,0,3);o.channel=num(a,"channel",0,0,3);
                auto& notes=a.at("notes");
                if(!notes.is_array()||notes.size()>2000000)throw Error(tr("Слишком много нот коррекции","Too many tuning notes"));
                for(auto& n:notes)m->notes.push_back({n.at(0).get<int>(),n.at(1).get<int>(),n.at(2).get<float>(),n.at(3).get<float>(),
                    n.at(4).get<float>(),n.at(5).get<float>(),n.at(6).get<bool>(),n.at(7).get<bool>()});
                if(m->src&&!m->valid())throw Error(tr("Некорректные данные коррекции высоты","Invalid tuning data"));
                if(!c.src||m->fits(c))c.tuning=std::move(m);
            }
            if(!c.midi&&v.contains("warp")){
                const auto& data=v.at("warp");
                auto w=make_shared<WarpMap>();
                w->file=resolved(base,label(data,"input"));w->stream=num(data,"stream",0,0,127);
                w->offset=num(data,"in",0.,0.,86400.);w->duration=num(data,"duration",0.,0.,86400.);
                w->beats=num(data,"beats",0.,0.,864000.);w->tempo=num(data,"bpm",p.bpm,30.,320.);
                w->transpose=num(data,"transpose",0.f,-24.f,24.f);w->reverse=flag(data,"reverse");
                w->formant=flag(data,"formant");w->follow=flag(data,"follow",true);
                if(data.contains("rendered")){
                    auto timing=loadTiming(data.at("rendered"));
                    w->tempo=timing.bpm;w->rendered=timing.tempoMap;
                }
                auto& pts=data.at("points");
                if(!pts.is_array()||pts.size()>4096)throw Error(tr("Слишком много меток Warp","Too many warp markers"));
                for(auto& m:pts)w->markers.push_back({m.at(0).get<double>(),m.at(1).get<double>()});
                w->src=source(w->file,w->stream);
                if(w->src&&!w->valid())throw Error(tr("Повреждены метки Warp","Invalid warp markers"));
                c.warp=std::move(w);
            }
            if(v.contains("controllers")){
                auto& points=v.at("controllers");
                if(!points.is_array()||points.size()>2000000)throw Error(tr("Слишком много событий MIDI","Too many MIDI events"));
                for(auto& a:points){
                    int kind=clamp(a.at(0).get<int>(),0,polyPressure+127);
                    auto time=clamp(a.at(1).get<double>(),0.,864000.);
                    auto value=clamp(a.at(2).get<int>(),0,controlMax(kind));
                    c.controllers[kind].push_back({time,value});
                }
                for(auto& [kind,pts]:c.controllers){
                    auto& sequence=pts.edit();
                    std::stable_sort(sequence.begin(),sequence.end(),[](auto& a,auto& b){return a.beat<b.beat;});
                }
            }
            if(v.contains("notes"))for(auto& a:v.at("notes")){
                Note n;n.beat=clamp(a.at(0).get<double>(),0.,864000.);n.length=clamp(a.at(1).get<double>(),.0001,864000.);
                n.key=clamp(a.at(2).get<int>(),0,127);n.velocity=clamp(a.at(3).get<int>(),1,127);
                n.chance=clamp(a.at(4).get<float>(),0.f,1.f);n.muted=a.at(5).get<bool>();
                if(a.size()>6)n.id=a.at(6).get<Id>();
                if(a.size()>7)n.deviation=int8_t(clamp(a.at(7).get<int>(),-126,126));
                if(a.size()>8)n.release=uint8_t(clamp(a.at(8).get<int>(),0,127));
                if(a.size()>9){
                    auto& expression=a.at(9);
                    if(!expression.is_array()||expression.size()!=mpe::Count)
                        throw Error(tr("Повреждены кривые ноты","Invalid note expression"));
                    mpe::Gesture g;
                    int axis=0;
                    for(auto& line:expression){
                        if(!line.is_array()||line.size()>mpe::maxPoints)
                            throw Error(tr("Повреждена кривая ноты","Invalid note expression lane"));
                        for(auto& pt:line)g.lines[axis].push_back({pt.at(0).get<double>(),pt.at(1).get<float>(),pt.at(2).get<float>()});
                        ++axis;
                    }
                    mpe::replace(n,std::move(g));
                }
                c.notes.push_back(n);
            }
            c.constrain();
            if(items==&t.takes){c.scene=-1;c.sessionOnly=false;}
            else if(c.midi&&v.contains("pattern")&&v.at("pattern").is_object()){
                auto& a=v.at("pattern");
                patterns::attach(a.value("id",Id{}),t.id,c,num(a,"beats",0.,0.,128.),a.value("group",c.id),
                    num(a,"ordinal",0,0,patterns::maxCopies-1));
            }
            if(c.duration>0)items->push_back(std::move(c));
        }
        }
        t.sort();progress(cb,float(p.tracks.size())/(root["tracks"].size()+1));
    }
    if(root.contains("album")){
        auto& a=root.at("album");
        p.album={label(a,"title"),label(a,"artist"),label(a,"genre"),label(a,"date"),label(a,"barcode")};
        p.album.artFile=resolved(base,label(a,"artwork"));
        if(!p.album.artFile.empty()){
            try{
                p.album.artwork=readArtwork(p.album.artFile);
                auto known=index->saved.find({p.album.artFile,0,true});
                if(known!=index->saved.end()&&!known->second.matches(media::identify(*p.album.artwork))){
                    p.album.artwork.reset();
                    r.warnings.push_back(utf8(p.album.artFile.filename())+tr(" — обложка изменилась"," — artwork changed"));
                }
            }
            catch(const std::exception& e){r.warnings.push_back(utf8(p.album.artFile.filename())+" — "+e.what());}
        }
    }
    if(auto it=root.find("inputs");it!=root.end()&&it->is_array()){
        p.inputs={};
        for(size_t i=0;i<p.inputs.size()&&i<it->size();++i){
            auto& in=p.inputs[i];auto& row=it->at(i);if(!row.is_object())continue;
            in.track=row.value("track",Id{});
            if(!p.track(in.track))in.track=0;
            in.channel=num(row,"channel",int(i),0,maxInputs-1);
            in.stereo=flag(row,"stereo")&&in.channel+1<maxInputs;
            in.gain=num(row,"gain",0.f,-36.f,24.f);in.armed=flag(row,"armed");
        }
    }
    if(root.contains("markers"))for(auto& a:root.at("markers"))
        p.markers.push_back({clamp(a.at(0).get<double>(),0.,86400.),a.at(1).get<string>(),
            a.size()>2?a.at(2).get<string>():"",a.size()>3?a.at(3).get<string>():""});
    auto checkId=[](auto& ids,Id id){
        if(!id||!ids.insert(id).second)throw Error(tr("В проекте совпадают идентификаторы объектов","Duplicate object identifiers in project"));
    };
    std::set<Id> ids;
    auto checkBus=[&](auto& seen,const Bus& b){
        checkId(seen,b.id);for(auto& m:b.fx)checkId(seen,m.id);
        for(auto& d:b.macros.modulators)checkId(seen,d.id);
    };
    p.eachBus([&](Bus& b){checkBus(ids,b);});
    p.validateRouting();
    if(root.contains("editGroups")&&root.at("editGroups").is_array()){
        std::set<Id> assigned;
        for(auto& j:root.at("editGroups")){
            if(!j.is_object()||!j.contains("members")||!j.at("members").is_array())continue;
            EditGroup g;g.index=num(j,"index",0,0,maxTracks/2);
            if(!g.index||p.linkNumber(g.index))continue;
            g.name=label(j,"name");g.enabled=flag(j,"active",true);g.edges=flag(j,"edges",true);
            g.levels=flag(j,"levels");g.takes=flag(j,"takes",true);
            for(auto& member:j.at("members")){
                if(!member.is_number_unsigned())continue;
                auto id=member.get<Id>();
                if(p.track(id)&&!assigned.contains(id)&&!g.contains(id))g.tracks.push_back(id);
            }
            if(g.tracks.size()<2)continue;
            assigned.insert(g.tracks.begin(),g.tracks.end());
            p.editGroups.push_back(std::move(g));
        }
    }
    for(auto& t:p.tracks)for(auto* items:{&t.clips,&t.takes})for(auto& c:*items){
        checkId(ids,c.id);
        std::set<Id> notes;
        for(auto& n:c.notes)checkId(notes,n.id);
    }
    if(root.contains("patterns"))loadPatterns(p,root.at("patterns"),ids);
    if(root.contains("versions")){
        auto& all=root.at("versions");
        if(!all.is_array()||all.size()>p.versions.size())throw Error(tr("Некорректный список вариантов","Invalid mix snapshots"));
        for(size_t i=0;i<all.size();++i){
            auto& j=all.at(i);if(j.is_null())continue;
            auto& items=j.at("mix");
            if(!items.is_array()||items.size()>maxTracks+maxGroups+maxReturns+1)throw Error(tr("Повреждён вариант микса","Invalid mix snapshot"));
            auto mix=make_shared<MixVersion>();
            mix->name=label(j,"name");mix->target=num(j,"target",p.target,-36.f,-5.f);mix->ceiling=num(j,"ceiling",p.ceiling,-12.f,0.f);
            std::set<Id> seen;
            for(auto& src:items){
                auto& b=mix->mix.emplace_back();getBus(b,src);
                checkBus(seen,b);loadIR(b);
            }
            p.versions[i]=mix;
        }
    }
    p.eachBus([&](Bus& b){loadIR(b);reconnect(b.fx,p.rate,paths,prefs,r.warnings);});
    progress(cb,1);return r;
}
void savePreset(const Chain& fx,const Path& file,const Macros& data){
    Project p;p.master.fx=fx;p.capturePlugins(true);
    Json j={{"type","MasterLab preset"},{"version",2},{"chain",chainTo(p.master.fx,fs::absolute(file).parent_path())}};
    if(!data.empty())j["macros"]=saveMacros(data);
    saveText(file,encode(j));
}
Chain loadPreset(const Path& file,const Paths& paths,const Preferences& prefs,Macros* macros){
    auto j=jsonFrom(file);identify(j,"MasterLab preset");
    auto fx=chainFrom(j.at("chain"));
    Macros data;
    if(j.contains("macros"))loadMacros(data,j.at("macros"),fx);
    for(auto& m:fx){
        if(m.impulse&&m.impulse->preset<0){
            auto ir=make_shared<Impulse>(*m.impulse);
            ir->file=resolved(fs::absolute(file).parent_path(),utf8(ir->file));
            std::error_code ec;
            if(fs::is_regular_file(ir->file,ec))ir->src=importMedia(ir->file,paths);
            m.impulse=std::move(ir);
        }
        Id old=m.id;m.id=newId();m.sidechain=0;
        if(m.type==Fx::Parallel)for(auto& child:fx)if(child.parent==old)child.parent=m.id;
        for(auto& link:data.mappings)if(link.slot==old)link.slot=m.id;
    }
    for(auto& d:data.modulators){
        d.id=newId();
        if(d.source&&d.wave==ModWave::Follower)d.enabled=false;
        d.source=0;
    }
    if(macros)*macros=std::move(data);
    vector<string> messages;reconnect(fx,prefs.rate,paths,prefs,messages);
    return fx;
}
}
