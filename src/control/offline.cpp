#include "offline.hpp"
#include "session.hpp"
#include "audio/converter.hpp"
#include "templates.hpp"
#include <SDL3/SDL.h>
#include <charconv>

namespace ml::ctl {
namespace {
struct SelectedItem {
    string_view filter;
    Id id{},owner{};
    size_t index{},total{};
    bool byNumber{},byId{};
    explicit SelectedItem(string_view s):filter(s){
        if(filter.starts_with("name:")){filter.remove_prefix(5);ensure(!filter.empty(),"Missing item name");return;}
        if(filter.starts_with('#')){
            auto end=s.data()+s.size();auto status=std::from_chars(s.data()+1,end,index);
            ensure(status.ec==std::errc{}&&status.ptr==end&&index>0,"Use # followed by a one-based position");
            byNumber=true;
        }else byId=s.find_first_not_of("0123456789")==string_view::npos;
    }
    void add(Id item,Id parent,string_view name){
        ++total;
        if(byNumber?total!=index:byId?uid(item)!=filter:name!=filter)return;
        ensure(!id,"Ambiguous selection. Use an ID or a one-based position");
        id=item;owner=parent;
    }
    Id resolve(string_view type)const{
        ensure(id,"No matching "+string(type)+" in this project");return id;
    }
};
void selectOffline(const Project& p,Context& c,const OfflineSelection& selection){
    if(!selection.track.empty()){
        SelectedItem pick(selection.track);
        for(auto& t:p.tracks)pick.add(t.id,0,t.name);
        c.track=pick.resolve("track");
    }
    if(!selection.clip.empty()){
        SelectedItem pick(selection.clip);
        ensure(!pick.byNumber||c.track,"A numbered clip needs --track");
        for(auto& t:p.tracks)if(!c.track||t.id==c.track)
            for(auto& clip:t.clips)pick.add(clip.id,t.id,clip.name);
        c.clip=pick.resolve("clip");c.track=pick.owner;
    }
    if(!selection.device.empty()){
        SelectedItem pick(selection.device);
        auto add=[&](const Bus& b){for(auto& fx:b.fx)pick.add(fx.id,b.id,fx.name());};
        if(!c.track&&pick.byId){
            for(auto& t:p.tracks)add(t);
            for(auto& g:p.groups)add(g);
            for(auto& r:p.returns)add(r);
            add(p.master);
        }else add(*p.bus(c.track));
        c.slot=pick.resolve("device");
    }
}
}
J offline(const string& project,const string& folder,J query,const OfflineSelection& selection){
    if(!SDL_Init(0))throw Error(SDL_GetError());
    struct Quit{~Quit(){SDL_Quit();}} shutdown;
    auto paths=Paths::discover();
    Preferences prefs;
    prefs.read(paths);
    Context context;
    context.paths=paths;context.version="offline";context.access=Access::Edit;
    context.plugins=prefs.plugins;context.allowVideo=prefs.videoImport;
    if(!folder.empty()){
        context.folder=fs::canonical(path(folder));
        auto root=utf8(context.folder);
        ensure(fs::is_directory(context.folder)&&!root.starts_with("//")&&!root.starts_with("\\\\"),"Choose an existing, local exchange folder");
        context.access=Access::Files;
    }
    LoadResult loaded;
    if(project!="new"){
        auto file=fs::absolute(path(project));
        ensure(ext(file)==".mlab"&&fs::is_regular_file(file),"Choose an existing .mlab file or use new");
        loaded=loadProject(file,paths,prefs);
    }
    auto& p=loaded.project;
    string action=word(query,"action");
    if(action=="batch"&&query.contains("starter")){
        ensure(project=="new","A starter template requires --project new");
        p=createStarter(Workspace(choice(query,"starter","master beat poly mix vocals live speech picture")),prefs);
    }
    selectOffline(p,context,selection);
    J chosen={{"track",uid(context.track)},{"clip",uid(context.clip)},{"device",uid(context.slot)}};
    if(action=="status"){
        keys(query,"action");
        return {{"ok",true},{"offline",true},{"selection",chosen},{"project",overview(p)},{"warnings",loaded.warnings},{"access",accessName(context.access)}};
    }
    if(action=="inspect"){
        auto data=inspectProject(p,context,query);data["warnings"]=loaded.warnings;
        data["offline"]=true;data["selection"]=chosen;return data;
    }
    if(!loaded.warnings.empty()){
        bool repair=!p.missingPlugins()&&query.contains("ops")&&query.at("ops").is_array()&&!query.at("ops").empty()&&
            (action=="check"||action=="save_copy"||(action=="batch"&&query.contains("save")&&
             !query.contains("measure")&&!query.contains("exports")));
        if(repair)for(auto& j:query.at("ops")){
            auto op=word(j,"op");
            if(op!="media.locate"&&op!="media.relink"){repair=false;break;}
        }
        if(!repair)throw Fault("Resolve missing media or plug-ins before processing this saved project. "+loaded.warnings.front(),"incomplete_project");
    }
    if(action!="batch"){
        ensure(action=="check"||action=="measure"||action=="save_copy"||action=="export","Offline processing accepts status, inspect, check, measure, save_copy, export or batch");
        query["version"]=context.version;
        auto result=run(p,context,query);
        result.data["offline"]=true;result.data["selection"]=chosen;
        return std::move(result.data);
    }
    keys(query,"action ops measure save exports label starter");
    ensure(query.contains("save")||query.contains("measure")||query.contains("exports"),"Batch requires at least one of measure, save or exports");
    // Parse and validate the shape of the entire batch before any output is opened.
    std::vector<J> actions;
    auto add=[&](J data,const char* task){
        ensure(data.is_object()&&!data.contains("action")&&!data.contains("version")&&!data.contains("ops"),
            "Batch outputs take plain settings objects");
        data["action"]=task;data["version"]=context.version;
        validateRequest(context,data);
        actions.push_back(std::move(data));
    };
    if(query.contains("measure"))add(query.at("measure"),"measure");
    if(query.contains("save"))add(query.at("save"),"save_copy");
    if(query.contains("exports"))for(auto& part:rows(query,"exports",1,23))add(part,"export");
    J result={{"ok",true},{"offline",true},{"selection",chosen},{"action","batch"},{"outputs",J::array()}};
    if(query.contains("ops")){
        auto applied=run(std::move(p),context,{{"action","apply"},{"version",context.version},{"ops",query.at("ops")}});
        p=std::move(*applied.project);
        result["changes"]=std::move(applied.data["changes"]);result["aliases"]=std::move(applied.data["aliases"]);
    }
    result["project"]=overview(p);
    for(auto& step:actions){
        for(auto key:{"bus","clip","track","anchor"})if(step.contains(key)&&result.contains("aliases")){
            auto s=word(step,key);
            if(result["aliases"].contains(s))step[key]=result["aliases"].at(s);
        }
        if(step.contains("automix")&&step.at("automix").is_object()&&step.at("automix").contains("clips")&&
           step.at("automix").at("clips").is_array()&&result.contains("aliases")){
            for(auto& x:step["automix"]["clips"])if(x.is_string()&&result.at("aliases").contains(x.get<string>()))
                x=result.at("aliases").at(x.get<string>());
        }
        if(step.contains("balance")&&step.at("balance").is_object()&&result.contains("aliases")){
            auto resolve=[&](J& item){
                if(item.is_string()&&result.at("aliases").contains(item.get<string>()))
                    item=result.at("aliases").at(item.get<string>());
            };
            auto& options=step["balance"];
            if(options.contains("focus"))resolve(options["focus"]);
            if(options.contains("exclude")&&options["exclude"].is_array())for(auto& x:options["exclude"])resolve(x);
            if(options.contains("fine")&&options["fine"].is_array())for(auto& x:options["fine"])
                if(x.is_object()&&x.contains("bus"))resolve(x["bus"]);
        }
        try{
            auto outcome=run(p,context,step);
            if(step.at("action")=="measure")result["measurements"]=std::move(outcome.data["measurements"]);
            else result["outputs"].push_back(std::move(outcome.data["output"]));
        }catch(const std::exception& e){
            auto error=failure(e);result.update(error);
            result["failed_action"]=step.at("action");
            break;
        }
    }
    return result;
}
}
