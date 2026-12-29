#include "session.hpp"
#include "plug_preset.hpp"
#include "audio/quality.hpp"

namespace ml::ctl {
namespace {
plug::Parameter writable(Slot& m,int index){
    ensure(!m.missing(),"This VST device is offline");
    auto list=m.plugin->parameters(index);
    ensure(!list.empty()&&list.front().index==index,"VST parameter not found");
    ensure(!(list.front().flags&1),"Read-only VST parameter");
    return list.front();
}
void checkMapping(Bus& b,Slot& m,int i){
    if(b.directLane(m.id,i))reject("Parameter "+std::to_string(i)+" is automated. Edit its automation points instead");
    if(auto* mapping=b.macros.find(m.id,i);mapping&&mapping->on)
        reject("Parameter "+std::to_string(i)+" is controlled by macro "+std::to_string(mapping->macro));
}
void checkSide(Slot& m){
    switch(m.type){
    case Fx::Spectral:case Fx::FourBand:case Fx::Comp:case Fx::Gate:case Fx::Echo:case Fx::Convolution:case Fx::Dynamic:case Fx::DeEss:return;
    case Fx::Plugin:if(m.plugin&&m.plugin->hasSidechain())return;break;
    default:break;
    }
    reject("This device has no sidechain input");
}
void automate(Bus& b,const LaneRef& ref,const J& j){
    float lo=0,hi=1;
    plug::Parameter parameter{};
    Slot* m=nullptr;
    switch(ref.type){
    case Target::Trim:lo=-24;hi=24;break;
    case Target::Volume:lo=-100;hi=24;break;
    case Target::Pan:case Target::Crossfade:lo=-1;break;
    case Target::Width:hi=2;break;
    case Target::Macro:hi=100;break;
    case Target::Parameter:{
        m=findSlot(b.fx,ref.slot);
        if(m->type==Fx::Plugin)parameter=writable(*m,ref.param);
        else{
            ensure(!(m->type==Fx::Limiter&&ref.param==3)&&!(m->type==Fx::Eq&&ref.param%eqStride>=3),"This control cannot be automated");
            const auto& spec=device(m->type).args.at(size_t(ref.param));lo=spec.min;hi=spec.max;
        }
        break;
    }
    default:break;
    }
    auto* existing=b.lane(ref.type,ref.slot,ref.param);
    ensure(existing||b.lanes.size()<4096,"Too many automation lanes");
    auto& l=*b.lane(ref.type,ref.slot,ref.param,true);
    if(m&&m->type==Fx::Plugin){l.pluginId=parameter.id;l.pluginName=plug::str(parameter.name);}
    l.enabled=flag(j,"enabled",true);
    if(!j.contains("points")){
        ensure(existing&&j.contains("enabled")&&!j.contains("replace"),"Supply at least one automation point");
        return;
    }
    if(flag(j,"replace",false))l.points.clear();
    auto& points=l.points.edit();
    for(auto& row:rows(j,"points",1,50000)){
        keys(row,"time value bend hold");
        points.push_back({number(row,"time",0,86400),float(number(row,"value",lo,hi)),
            float(number(row,"bend",-.985,.985,0)),flag(row,"hold",false)});
    }
    ensure(points.size()<=2000000,"Too many automation points");
    std::stable_sort(points.begin(),points.end(),[](auto& a,auto& b){return a.t<b.t;});
    auto end=std::unique(points.rbegin(),points.rend(),[](auto& a,auto& b){return a.t==b.t;});
    points.erase(points.begin(),end.base());
}
}
void Script::isolate(Slot& m){
    if(m.type!=Fx::Plugin||freshPlugins.contains(m.id))return;
    ensure(!m.missing(),"Cannot edit a plug-in that is offline");
    // Copies of Project share Bridge instances. Never change a live plug-in
    // while validating an edit, even if the request eventually fails.
    auto bytes=m.plugin->save();
    m.plugin=plug::Bridge::create(env.paths.binary,m.info,p.rate,bytes);
    ensure(!m.missing(),"Cannot prepare a private plug-in instance");
    freshPlugins.insert(m.id);
}
void Script::setDevice(Bus& b,Slot& m,const J& j){
    if(j.contains("mix")){
        checkMapping(b,m,-1);
        ensure(m.type!=Fx::Limiter&&m.type!=Fx::Arp&&!m.generator(),"This device is fully wet");
        m.mix=float(number(j,"mix",0,1));
    }
    if(j.contains("phase")){
        ensure(phaseChoice(m.type),"Only equalizers support phase modes");
        m.phase=whole(j,"phase",0,3);
    }
    if(j.contains("fft")){
        ensure(m.type==Fx::Spectral,"Only spectral dynamics has a variable FFT size");
        int size=whole(j,"fft",512,16384);
        ensure(!(size&(size-1)),"FFT length must be a power of two");
        m.resolution=size;
    }
    if(j.contains("oversampling")){
        ensure(rateChoice(m.type),"This device cannot be oversampled");
        auto multiple=whole(j,"oversampling",1,8);
        ensure(!(multiple&(multiple-1)),"Oversampling must be 1, 2, 4 or 8");m.oversampling=multiple;
    }
    if(j.contains("sidechain")){
        checkSide(m);
        m.sidechain=word(j,"sidechain")=="none"?0:track(j,"sidechain").id;
    }
    if(j.contains("params")){
        auto& v=j.at("params");
        ensure(v.is_object()&&!v.empty()&&v.size()<=512,"params must map parameter indices to numeric values");
        auto& args=device(m.type).args;
        if(m.type==Fx::Plugin)isolate(m);
        for(auto it=v.begin();it!=v.end();++it){
            auto i=stringIndex(it.key(),m.type==Fx::Plugin?m.plugin->parameterCount()-1:int(args.size())-1);
            checkMapping(b,m,i);
            if(m.type==Fx::Plugin){
                writable(m,i);
                ensure(m.plugin->set(i,float(number(v,it.key().c_str(),0,1))),"VST rejected a parameter");
            }else{
                auto& spec=args[i];
                auto value=float(number(v,it.key().c_str(),spec.min,spec.max));
                if(spec.unit==Unit::Plain&&spec.step>=1)ensure(std::trunc(value)==value,"Discrete control needs a whole number");
                m.p[i]=value;
            }
        }
        if(m.type==Fx::Plugin)m.state=make_shared<vector<uint8_t>>(m.plugin->save());
    }
    m.enabled=flag(j,"enabled",m.enabled);
    if(m.generator()||m.type==Fx::Arp)ensure(p.track(b.id),"Instruments and arpeggiators need a track");
    if(m.generator()){
        auto* t=p.track(b.id);
        if(m.enabled)t->activate(m.type==Fx::Poly?Instrument::Poly:Instrument::External,m.id);
        else t->syncInstrument();
    }
    m.assisted=false;
}
J Script::devices(const J& j,const string& op){
    if(op.starts_with("automation.")){
        auto& b=bus(j);LaneRef ref(*this,b,j);
        if(op=="automation.remove"){
            auto n=std::erase_if(b.lanes,[&](auto& l){return l.target==ref.type&&l.slot==ref.slot&&l.param==ref.param;});
            ensure(n>0,"No matching automation lane");
            return {{"bus",uid(b.id)},{"removed",n}};
        }
        automate(b,ref,j);
        auto& l=*b.lane(ref.type,ref.slot,ref.param);
        return {{"bus",uid(b.id)},{"target",j.at("target")},{"points",l.points.size()},{"enabled",l.enabled}};
    }
    if(op=="macro.set"){
        auto& b=bus(j);editable(b.id);
        int i=whole(j,"index",0,macroCount-1);
        auto& d=b.macros.dials[i];
        d.value=float(number(j,"value",0,100,d.value));
        d.name=word(j,"name",d.name);d.protect=flag(j,"protect",d.protect);
        b.applyMacros();
        return {{"bus",uid(b.id)},{"index",i},{"value",d.value},{"name",b.macros.name(i)},{"links",b.macros.count(i)}};
    }
    if(op=="effect.add"){
        auto& b=bus(j);editable(b.id);
        auto& chain=b.fx;
        ensure(chain.size()<maxSlots,"Rack is full");
        Slot m(Fx(choice(j,"kind",effects)));
        if(m.type==Fx::Plugin){
            if(env.access<Access::Edit)throw Fault("Creating a scanned VST device requires edit access","access");
            auto i=whole(j,"plugin",0,int(env.plugins.size())-1);
            m.info=env.plugins.at(i);m.plugin=plug::Bridge::create(env.paths.binary,m.info,p.rate);
            ensure(!m.missing(),"Could not create the scanned VST");
            freshPlugins.insert(m.id);
        }else ensure(!j.contains("plugin"),"Use kind plugin to insert a VST device");
        setDevice(b,m,j);alias(j,m.id);
        auto at=chain.size();
        if(m.generator()||m.type==Fx::Arp)
            at=size_t(std::find_if(chain.begin(),chain.end(),[](auto& f){return f.type!=Fx::Arp;})-chain.begin());
        else if(!chain.empty()&&!chain.back().parent&&chain.back().type==Fx::Limiter&&m.type!=Fx::Limiter)--at;
        at=size_t(whole(j,"index",0,int(chain.size()),int(at)));
        auto key=m.id;
        chain.insert(chain.begin()+at,std::move(m));split::order(chain);
        auto* result=findSlot(chain,key);
        auto v=slotInfo(*result);v["index"]=int(result-chain.data());v["bus"]=uid(b.id);return v;
    }
    auto [b,m]=deviceById(j);editable(b.id);auto& chain=b.fx;auto key=m.id;
    if(op=="effect.preset"){
        ensure(m.type==Fx::Plugin&&!m.missing(),"Select an online VST device");
        auto file=sourcePath(j);
        auto state=plug::loadPluginPreset(file,m.info);
        auto fresh=plug::Bridge::create(env.paths.binary,m.info,p.rate,*state);
        ensure(fresh->healthy(),"Could not restore this plug-in preset");
        m.state=make_shared<vector<uint8_t>>(fresh->save());
        m.plugin=std::move(fresh);freshPlugins.insert(m.id);
        auto view=slotInfo(m);
        view["preset"]=utf8(file.filename());
        view["automated"]=std::count_if(b.lanes.begin(),b.lanes.end(),[&](auto& l){return l.enabled&&l.slot==m.id;});
        return view;
    }
    if(op=="effect.set"){
        setDevice(b,m,j);auto result=slotInfo(m);
        if(j.contains("params")){
            J params=J::object();
            for(auto& [name,v]:j.at("params").items()){
                int i=stringIndex(name,65535);
                params[name]=m.type==Fx::Plugin?writable(m,i).value:m.p[i];
            }
            result["changed"]=std::move(params);
        }
        return result;
    }
    if(op=="effect.remove"){
        string label=m.name();
        std::erase_if(chain,[&](auto& f){return f.id==key;});
        std::erase_if(b.lanes,[&](auto& l){return l.slot==key;});
        b.pruneMacros();split::order(chain);
        if(auto* t=p.track(b.id))t->syncInstrument();
        return {{"id",uid(key)},{"removed",label}};
    }
    if(op=="effect.move"){
        ensure(!m.parent,"Use chain.assign to reroute this effect");
        auto at=whole(j,"index",0,int(chain.size())-1);
        auto before=&m-chain.data();
        auto moved=std::move(m);
        chain.erase(chain.begin()+before);chain.insert(chain.begin()+at,std::move(moved));split::order(chain);
        return {{"id",uid(key)},{"index",int(findSlot(chain,key)-chain.data())}};
    }
    if(op=="eq.band"){
        ensure(m.type==Fx::Eq,"Expected a parametric equalizer");
        auto band=whole(j,"band",0,bands-1);int base=band*eqStride;
        auto& args=device(m.type).args;
        auto* v=m.p.data()+base;
        const char* names[]={"hz","db","q"};
        for(int i=0;i<3;++i)if(j.contains(names[i])){
            checkMapping(b,m,base+i);auto& spec=args[base+i];
            v[i]=float(number(j,names[i],spec.min,spec.max));
        }
        v[3]=float(choice(j,"type","bell low_shelf high_shelf high_pass low_pass notch band_pass",int(v[3])));
        v[4]=float(choice(j,"channel","stereo mid side left right",int(v[4])));
        v[5]=flag(j,"enabled",v[5]>.5f)?1.f:0.f;m.assisted=false;
        return {{"id",uid(key)},{"band",band},{"hz",v[0]},{"db",v[1]},{"q",v[2]},{"enabled",v[5]!=0}};
    }
    if(op=="chain.set"){
        ensure(bool(m.split),"Expected a parallel device");
        auto layout=*m.split;
        layout.mode=SplitMode(choice(j,"mode",modes,int(layout.mode)));
        auto old=layout.count;
        layout.count=whole(j,"count",2,4,layout.count);layout.power=flag(j,"power",layout.power);
        ensure(!j.contains("count")||layout.count==layout.size(),"count conflicts with the selected mode");
        for(auto& child:chain)ensure(child.parent!=key||child.branch<layout.size(),"Move devices out of hidden branches first");
        if(j.contains("cuts")){
            ensure(layout.bands(),"Only a band split has crossover frequencies");
            auto& cuts=rows(j,"cuts",layout.size()-1,layout.size()-1);
            for(int i=0;i<layout.size()-1;++i){
                auto& c=cuts.at(i);ensure(c.is_number(),"Expected a crossover in Hz");layout.cuts[i]=c.get<float>();
            }
            auto check=layout;check.constrain(p.rate);
            for(int i=0;i<layout.size()-1;++i)ensure(check.cuts[i]==layout.cuts[i],"Crossover frequencies must increase and be in range");
        }
        layout.constrain(p.rate);
        if(j.contains("names")){
            auto& names=rows(j,"names",layout.size(),layout.size());
            for(int i=0;i<layout.size();++i)layout.names[i]=word(J{{"v",names.at(i)}},"v",128);
        }
        if(flag(j,"reset_zones",old!=layout.count))split::zones(m,layout.size());
        m.split=make_shared<Branches>(layout);return slotInfo(m);
    }
    if(op=="chain.assign"){
        auto parent=id(j,"parent");
        int lane=choice(j,"branch","A B C D before after");
        ensure(split::assign(chain,key,parent,lane>3?-1:lane,lane==4),"Cannot route this device into that chain");
        return slotInfo(*findSlot(chain,key));
    }
    int param=whole(j,"param",-1,m.type==Fx::Plugin?65535:int(device(m.type).args.size())-1);
    if(op=="macro.unmap"){
        auto n=std::erase_if(b.macros.mappings,[&](auto& map){return map.slot==key&&map.arg==param;});
        ensure(n,"Macro assignment not found");
        return {{"device",uid(key)},{"param",param},{"removed",true}};
    }
    ensure(op=="macro.map","Unknown device operation");
    auto index=whole(j,"index",0,macroCount-1);
    plug::Parameter def{};
    if(m.type==Fx::Plugin&&param>=0)def=writable(m,param);
    auto& link=b.mapMacro(index,key,param,&def);auto range=link.range(m);
    link.low=float(number(j,"low",range.min,range.max,link.low));
    link.high=float(number(j,"high",range.min,range.max,link.high));
    link.curve=float(number(j,"curve",-100,100,link.curve));
    link.start=float(number(j,"start",0,99.99,link.start));link.end=float(number(j,"end",.01,100,link.end));
    ensure(link.end-link.start>.009f,"Macro end must follow start");
    b.applyMacros();
    return {{"device",uid(key)},{"param",param},{"macro",index},{"low",link.low},{"high",link.high}};
}
}
