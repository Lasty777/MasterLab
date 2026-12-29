#include "model.hpp"

namespace ml {
Param MacroMap::range(const Slot& m)const{
    if(arg<0)return {{"Баланс","Dry / wet"},0,100,100,.1f,Unit::Percent};
    if(m.type==Fx::Plugin)return {{"VST","VST"},0,100,50,.01f,Unit::Percent};
    return device(m.type).args.at(size_t(arg));
}
float MacroMap::at(const Slot& m,float percent,bool continuous)const{
    auto p=range(m);
    if(continuous&&p.step<1.f)p.step=0;
    float u=clamp((percent-start)/std::max(.01f,end-start),0.f,1.f);
    if(curve!=0)u=std::pow(u,std::exp2(curve*.03f));
    return p.actual(std::lerp(p.normalized(low),p.normalized(high),u));
}
std::optional<float> MacroMap::position(const Slot& m,float value)const{
    auto p=range(m);
    float a=p.normalized(low),b=p.normalized(high);
    if(std::abs(a-b)<1.e-7f)return {};
    float u=clamp((p.normalized(value)-a)/(b-a),0.f,1.f);
    if(curve!=0)u=std::pow(u,std::exp2(-curve*.03f));
    return std::lerp(start,end,u);
}
string MacroMap::name(const Slot& m)const{
    if(arg>=0&&m.type==Fx::Plugin)return pluginName;
    string label=range(m).title.get();
    if(m.type==Fx::Eq&&arg>=0)label=std::to_string(1+arg/6)+" · "+label;
    if(m.type==Fx::FourBand&&arg>=4)label=std::to_string(1+(arg-4)/11)+" · "+label;
    return label;
}
bool MacroMap::valid(const Slot& m)const{
    if(macro<0||macro>=macroCount||slot!=m.id||arg< -1)return false;
    if(arg<0)return m.type!=Fx::Limiter&&m.type!=Fx::Arp;
    if(m.type==Fx::Plugin)return !pluginName.empty()&&arg<65536;
    return arg<int(device(m.type).args.size())&&!(m.type==Fx::Limiter&&arg==3)&&!(m.type==Fx::Eq&&arg%6>=3);
}
string Macros::name(int i)const{
    return dials[i].name.empty()?fmt(tr("Макро %d","Macro %d"),i+1):dials[i].name;
}
bool Macros::empty()const{
    if(!mappings.empty()||!modulators.empty())return false;
    for(auto& d:dials)if(!d.name.empty()||d.value!=50||d.protect)return false;
    for(auto& s:states)if(!s.name.empty())return false;
    return true;
}
int Macros::count(int i)const{
    return int(std::count_if(mappings.begin(),mappings.end(),[i](auto& map){return map.macro==i;}));
}
MacroMap* Macros::find(Id slot,int arg){
    for(auto& item:mappings)if(item.slot==slot&&item.arg==arg)return &item;
    return nullptr;
}
const MacroMap* Macros::find(Id slot,int arg)const{return const_cast<Macros*>(this)->find(slot,arg);}
void Macros::store(int index,string name){
    auto& out=states.at(index);
    if(!name.empty())out.name=std::move(name);
    if(out.name.empty())out.name=fmt(tr("Вариант %d","Variation %d"),index+1);
    for(int k=0;k<macroCount;++k)out.values[k]=dials[k].value;
}
void Macros::recall(int i){morph(i,i,0);}
void Macros::morph(int from,int to,float amount){
    auto& a=states.at(from);auto& b=states.at(to);
    if(a.name.empty()||b.name.empty())return;
    for(int i=0;i<macroCount;++i)
        if(!dials[i].protect)dials[i].value=std::lerp(a.values[i],b.values[i],clamp(amount,0.f,1.f));
}
void Macros::randomize(uint32_t seed,float amount){
    for(int i=0;i<macroCount;++i)if(!dials[i].protect&&count(i)){
        seed=seed*1664525u+1013904223u;
        dials[i].value=clamp(dials[i].value+clamp(amount,0.f,100.f)*((seed>>8)/8388608.f-1),0.f,100.f);
    }
}
MacroMap& Bus::mapMacro(int index,Id id,int arg,const plug::Parameter* p){
    auto* slot=findSlot(fx,id);
    if(!slot||index<0||index>=macroCount)throw Error(tr("Выберите устройство","Choose a device"));
    MacroMap link;link.macro=index;link.slot=id;link.arg=arg;
    if(slot->type==Fx::Plugin&&arg>=0){
        if(!p||p->index!=arg||p->flags&1)throw Error(tr("Параметр доступен только для чтения","This parameter is read-only"));
        link.pluginName=plug::str(p->name);
        if(link.pluginName.empty())link.pluginName="VST "+std::to_string(arg+1);
        link.pluginId=p->id;
    }
    if(!link.valid(*slot))throw Error(tr("Этот параметр нельзя связать с макросом","This control cannot be mapped"));
    auto param=link.range(*slot);
    auto value=arg<0?slot->mix*100:slot->type==Fx::Plugin?p->value*100:slot->p[arg];
    float pos=param.normalized(value);
    auto* existing=macros.find(id,arg);
    if(existing&&existing->macro==index)return *existing;
    if(!existing&&macros.mappings.size()>=maxMappings)throw Error(tr("На канале уже 256 связей","Channel already has 256 mappings"));
    // The first assignment places the dial at the current normalized value.
    // Additional assignments preserve the current sound by limiting both ends.
    if(!macros.count(index)){
        macros.dials[index].value=pos*100;
        link.low=param.min;link.high=param.max;
    }else{
        float dial=macros.dials[index].value*.01f;
        float reach=std::min(dial>0?pos/dial:1.f,dial<1?(1-pos)/(1-dial):1.f);
        link.low=param.actual(pos-dial*reach);
        link.high=param.actual(pos+(1-dial)*reach);
        // A second parameter already at an endpoint needs one flat region
        // to keep its original value without making the mapping constant.
        if(link.low==link.high||reach<1e-5f){
            if(dial<=.5f){
                link.start=dial*100;link.low=value;link.high=pos<=.5f?param.max:param.min;
            }else{
                link.end=dial*100;link.high=value;link.low=pos<=.5f?param.max:param.min;
            }
        }
    }
    if(!existing)existing=&macros.mappings.emplace_back();
    *existing=std::move(link);
    return *existing;
}
float Bus::macroAt(int index,double time)const{
    float value=macros.dials[index].value;
    if(time>=0)if(auto* l=lane(Target::Macro,0,index))value=l->at(time,value);
    return clamp(value,0.f,100.f);
}
bool Bus::directLane(Id slot,int arg)const{
    auto* l=lane(Target::Parameter,slot,arg);
    return l&&l->enabled&&!l->points.empty();
}
void Bus::applyMacros(double seconds){
    for(auto& map:macros.mappings)if(map.on){
        auto* m=findSlot(fx,map.slot);
        if(!m||!map.valid(*m)||(map.arg>=0&&m->type==Fx::Plugin))continue;
        float value=map.at(*m,macroAt(map.macro,seconds));
        if(map.arg<0)m->mix=value*.01f;
        else m->p[map.arg]=value;
    }
}
void Bus::pruneMacros(){
    std::erase_if(macros.mappings,[&](auto& map){
        auto* m=findSlot(fx,map.slot);
        return !m||!map.valid(*m);
    });
}
}