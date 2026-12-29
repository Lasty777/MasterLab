#include "session.hpp"
#include <charconv>
#include <cctype>
#include <sstream>

namespace ml::ctl {
int stringIndex(const string& s,int max){
    int i=-1;
    auto r=std::from_chars(s.data(),s.data()+s.size(),i);
    if(r.ec!=std::errc{}||r.ptr!=s.data()+s.size()||i<0||i>max||s!=std::to_string(i))reject("Invalid index '"+s+"'");
    return i;
}
Id Script::resolve(const string& s)const{
    if(s=="master")return p.master.id;
    if(s.starts_with("return_")&&s.size()==8){
        int k=s[7]-'a';
        ensure(k>=0&&k<int(p.returns.size()),"Unknown return bus");
        return p.returns[k].id;
    }
    if(s=="selected_track"&&env.track)return env.track;
    if(s=="selected_clip"&&env.clip)return env.clip;
    if(s=="selected_device"&&env.slot)return env.slot;
    if(auto it=aliases.find(s);it!=aliases.end())return it->second;
    Id value{};
    auto end=s.data()+s.size();
    auto result=std::from_chars(s.data(),end,value);
    if(!value||result.ec!=std::errc{}||result.ptr!=end)reject("Unknown ID, selection or alias '"+s+"'");
    return value;
}
Track& Script::track(const J& j,const char* key)const{
    auto* t=p.track(id(j,key));if(!t)reject("Track not found");
    return *t;
}
Bus& Script::bus(const J& j)const{
    auto* b=p.bus(id(j,"bus"));if(!b)reject("Bus not found");
    return *b;
}
std::pair<Track&,Clip&> Script::clip(const J& j)const{
    auto [t,c]=p.find(id(j,"clip"));if(!t||!c)reject("Clip not found");
    return {*t,*c};
}
std::pair<Bus&,Slot&> Script::deviceById(const J& j)const{
    auto slot=id(j,"device");
    Bus* bus=nullptr;Slot* target=nullptr;
    p.eachBus([&](Bus& b){if(auto* found=findSlot(b.fx,slot)){bus=&b;target=found;}});
    if(!bus)reject("Device not found");
    return {*bus,*target};
}
void Script::editable(Id id)const{
    if(auto* t=p.track(id);t&&t->frozen)reject("This track is frozen. Run track.unfreeze first");
}
void Script::alias(const J& j,Id id){
    if(!j.contains("as"))return;
    auto name=word(j,"as",64);
    if(!name.starts_with('$')||name.size()<2||name.find(' ')!=string::npos||!aliases.emplace(name,id).second)
        reject("Use a unique alias beginning with $, e.g. $lead");
}
LaneRef::LaneRef(const Script& s,Bus& bus,const J& j):type(Target(choice(j,"target",laneNames))){
    if(type==Target::Parameter){
        slot=s.id(j,"device");
        auto* m=findSlot(bus.fx,slot);if(!m)reject("Device does not belong to this bus");
        int count=m->type==Fx::Plugin?(m->plugin?m->plugin->parameterCount():65536):int(device(m->type).args.size());
        param=whole(j,"param",0,count-1);
    }else if(type==Target::Macro)param=whole(j,"param",0,macroCount-1);
    else if(j.contains("device")||j.contains("param"))reject("Only a device parameter or macro uses a parameter index");
    if(isSend(type))ensure((s.p.track(bus.id)||s.p.group(bus.id))&&sendIndex(type)<int(s.p.returns.size()),"Send not available on this bus");
    if(type==Target::Crossfade&&bus.id!=s.p.master.id)reject("Only master supports the crossfader lane");
}
void validateRequest(const Context& context,const J& request){
    auto& spec=authorize(request,context.access);
    if(spec.access>=Access::Edit||request.contains("version")){
        if(!request.contains("version")||word(request,"version",128)!=context.version)
            throw Fault("Project version changed or missing. Read status before trying again.","conflict");
    }
}
J inspectProject(Project& p,const Context& context,const J& r){
    validateRequest(context,r);
    auto a=word(r,"action");
    if(a=="describe")return language(word(r,"op",string{}));
    ensure(a=="inspect","Expected inspect");
    Script script(p,context,r);
    auto result=script.read();
    result["version"]=context.version;result["ok"]=true;
    return result;
}
J Script::apply(const J& j){
    auto op=word(j,"op");
    if(op=="track.copy"||op=="track.freeze"||op=="track.unfreeze"||op.starts_with("time.")||op=="clip.follow"||
       op=="notes.transform"||op=="notes.arp"||op=="macro.variation"||op=="scene.set")return arrange(j,op);
    if(op.starts_with("album.")||op=="marker.set"||op=="reference.edit")return albumCommand(j,op);
    if(op.starts_with("link.")||op.starts_with("take."))return links(j,op);
    if(op.starts_with("tempo."))return timing(j,op);
    if(op=="media.locate"||op=="media.relink")return mediaRepair(j,op);
    if(op.starts_with("pattern."))return patternEdit(j,op);
    if(op.starts_with("mod."))return motion(j,op);
    if(op.starts_with("envelope."))return clipAutomation(j,op);
    if(op.starts_with("layer."))return layers(j,op);
    if(op.starts_with("sample."))return samples(j,op);
    if(op=="track.align")return phase(j,true);
    if(op=="mix.balance")return mixBalance(j,true);
    if(op=="clip.stems"||op=="clip.repair"||op=="clip.warp"||op=="clip.unwarp"||op=="clip.tune"||
       op=="clip.untune"||op=="clip.to_midi"||op=="clip.slice")return advanced(j,op);
    if(op.starts_with("macro.")||op.starts_with("chain.")||op.starts_with("effect.")||op=="eq.band"||op.starts_with("automation."))
        return devices(j,op);
    if(op.starts_with("notes.")||op=="cc.write")return musical(j,op);
    if(op.starts_with("master.")||op.starts_with("reference.")||op=="media.import"||op=="automix"||op=="clip.stretch"||op.starts_with("mix."))
        return processing(j,op);
    return timeline(j,op);
}
Outcome run(Project copy,const Context& env,const J& r,const Progress& notify){
    validateRequest(env,r);
    auto action=word(r,"action");
    ensure(action=="stage"||action=="check"||action=="apply"||action=="measure"||action=="export"||action=="save_copy","This is not a worker command");
    if(r.contains("label"))word(r,"label",120);
    Outcome outcome;
    std::optional<Project> original;
    if(action=="stage")original.emplace(copy);
    auto& result=outcome.data;
    result={{"ok",true},{"action",action},{"version",env.version}};
    Script s(copy,env,r);
    auto progress=[&](float v){if(notify)notify(clamp(v,0.f,1.f));};
    progress(0);
    float fraction=action=="apply"||action=="check"?1.f:r.contains("ops")?.55f:0;
    if(r.contains("ops")){
        auto& ops=r.at("ops");
        int n=0;
        for(auto& row:ops){
            s.progress=[&](float part){progress(fraction*(n+clamp(part,0.f,1.f))/ops.size());};
            s.progress(0);
            try{
                J record=s.apply(row);
                record["op"]=row.at("op");
                if(row.contains("as"))record["as"]=row.at("as");
                s.changes.push_back(std::move(record));
            }catch(const Cancelled&){throw;}
            catch(const std::exception& e){throw Fault("Operation "+std::to_string(n+1)+" ("+word(row,"op")+"): "+e.what(),"operation");}
            ++n;
        }
        copy.validateRouting();
        ensure(copy.duration()<=86400.1,"Project exceeds 24 hours");
        result["changes"]=std::move(s.changes);
        J aliases=J::object();
        for(auto& [key,id]:s.aliases)aliases[key]=uid(id);
        result["aliases"]=std::move(aliases);
        result["candidate"]=overview(copy);
        result["committed"]=false;
    }
    s.progress=[&](float v){progress(fraction+v*(1-fraction));};
    if(original)outcome.prepare(std::move(*original),copy,env,r,s.progress);
    if(action=="measure")result["measurements"]=s.measurements();
    if(action=="export"||action=="save_copy")result["output"]=s.writeFiles();
    progress(1);
    if(encode(result).size()>maxReply-4096)reject("Result is too large. Use smaller transactions");
    if(action=="apply"||action=="stage"){
        outcome.project.emplace(std::move(copy));
        if((action=="stage"||env.deferCommit)&&!s.output.empty())
            outcome.pending=make_shared<PendingMedia>(env.folder,s.output);
    }
    if(action=="apply"||action=="stage"||action=="save_copy"||action=="export")s.commitFiles();
    return outcome;
}
}
