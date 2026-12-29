#include "control_state.hpp"
#include <sstream>

namespace ml::ui {
using ctl::J;
void Studio::verifyControl(const std::function<void()>& tick,string& log){
    auto require=[&](bool ok,const char* label){
        if(!ok)throw Error(string("Control check failed: ")+label);
        log+="OK  "+string(label)+"\n";
    };
    auto host=testControlLink();
    require(controller&&controller->access==ctl::Access::Read&&host.starts_with("test-"),"Enable local read mode on an isolated test endpoint");
    auto exe=utf8(controller->binary);
    auto client=[&,exe,host](string input,bool mcp=false,bool wait=true){
        auto child=std::async(std::launch::async,[=]{
            const char* args[]={exe.c_str(),"--instance",host.c_str(),mcp?"--mcp":wait?"--wait":"--compact",mcp?nullptr:"run",nullptr};
#ifdef _WIN32
            // A GUI test must not create transient terminal windows. Background
            // stdio uses CREATE_NO_WINDOW and SDL masks the child exit status.
            auto props=SDL_CreateProperties();
            SDL_SetPointerProperty(props,SDL_PROP_PROCESS_CREATE_ARGS_POINTER,args);
            SDL_SetBooleanProperty(props,SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN,true);
            SDL_SetNumberProperty(props,SDL_PROP_PROCESS_CREATE_STDIN_NUMBER,SDL_PROCESS_STDIO_APP);
            SDL_SetNumberProperty(props,SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER,SDL_PROCESS_STDIO_APP);
            auto* client=SDL_CreateProcessWithProperties(props);
            SDL_DestroyProperties(props);
#else
            auto* client=SDL_CreateProcess(args,true);
#endif
            if(!client)throw Error(exe+" / "+SDL_GetError());
            auto* pipe=SDL_GetProcessInput(client);
            auto written=pipe?SDL_WriteIO(pipe,input.data(),input.size()):0;
            if(pipe)SDL_CloseIO(pipe);
            int exit=-1;size_t bytes=0;
            auto raw=SDL_ReadProcess(client,&bytes,&exit);
            string output=raw?string(static_cast<char*>(raw),bytes):"";
            string error=SDL_GetError();
            SDL_free(raw);SDL_DestroyProcess(client);
            if(written!=input.size()||output.empty())throw Error(fmt("No response from MasterLabCtl, exit %d, input %zu/%zu, result %zu. ",exit,written,input.size(),output.size())+error+" / "+input.substr(0,200));
            if(mcp)return output;
            auto payload=ctl::parse(output,ctl::maxReply);
#ifndef _WIN32
            if((exit==0)!=payload.value("ok",false))throw Error("Invalid CLI exit code");
#else
            if(!payload.contains("ok"))throw Error("Missing CLI result");
#endif
            return output;
        });
        double latest=now()+25;
        while(child.wait_for(std::chrono::milliseconds(0))!=std::future_status::ready){
            tick();if(now()>latest)throw Error("Control process timed out");
        }
        return child.get();
    };
    auto call=[&](const J& j){return ctl::parse(client(ctl::encode(j)),ctl::maxReply);};
    auto status=call({{"action","status"}});
    require(status.at("ok")&&status.at("project").at("title")==doc.title&&status.at("access")=="read","Native CLI queries a live project and preserves Unicode");
    require(status.at("performance").contains("frame_p95_ms")&&status.at("performance").contains("underruns"),
        "Read live DSP and UI load without changing renderer settings");
    auto liveScope=call({{"action","inspect"},{"view","meters"}});
    require(liveScope.at("ok")&&liveScope.at("scope").at("fft_size")==meters.analyzer.size()&&
        liveScope.at("scope").at("output_peaks").is_array()&&liveScope.at("scope").at("rate")==doc.rate,
        "Read live spectrum and scope settings with read-only access");
    auto script=ctl::parse(R"({"action":"apply","ops":[{"op":"track.add","as":"$t","name":"Канал Ж"},{"op":"bus.set","bus":"$t","volume":-3},{"op":"effect.add","kind":"compressor","bus":"$t"}]})");
    script["version"]=status.at("version");
    auto count=doc.tracks.size();
    require(call(script).at("code")=="access"&&doc.tracks.size()==count,"Refuse writes in a read-only session");
    controller->updateAccess(ctl::Access::Edit);
    require(call(script).at("code")=="conflict","Reject edits prepared before a permission change");
    auto version=[&]{return call({{"action","status"}}).at("version").get<string>();};
    script["version"]=version();script["action"]="check";
    auto checked=call(script);
    require(checked.at("ok")&&checked.at("state")=="done"&&doc.tracks.size()==count&&modal==Window::Control,"Dry run in the actual event loop");
    script["action"]="apply";
    auto failed=script;
    failed["ops"].push_back({{"op","bus.set"},{"bus","$t"},{"pan",200}});
    auto invalid=call(failed);
    require(!invalid.at("ok").get<bool>()&&invalid.at("state")=="failed"&&doc.tracks.size()==count,"Failed script leaves the entire project intact");
    auto result=call(script);
    require(result.at("committed")&&doc.tracks.size()==count+1&&doc.tracks.back().volume==-3&&doc.tracks.back().name=="Канал Ж",
        "Commit one multi-edit script through the native companion");
    require(call(script).at("code")=="conflict"&&doc.tracks.size()==count+1,"Duplicate stale submission rejected");
    auto trackId=ctl::uid(doc.tracks.back().id);
    auto effectId=ctl::uid(doc.tracks.back().fx.back().id);
    auto focus=call({{"action","focus"},{"device",effectId},{"tab","devices"},{"version",version()}});
    require(focus.at("selection").at("bus")==trackId&&ctl::uid(selectedSlot)==effectId,"Bring a device into view by stable ID");
    auto revert=call({{"action","history"},{"command","undo"},{"version",version()}});
    require(revert.at("ok")&&doc.tracks.size()==count,"Undo entire script once");
    auto wire=client(R"({"jsonrpc":"2.0","id":11,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"check","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":12,"method":"tools/list"}
{"jsonrpc":"2.0","id":13,"method":"tools/call","params":{"name":"masterlab_inspect","arguments":{"view":"tracks"}}}
)",true);
    std::istringstream responses(wire);
    int seen=0;
    for(string line;std::getline(responses,line);){
        auto rpc=ctl::parse(line,ctl::maxReply);
        if(rpc.at("id")==11&&rpc.at("result").at("serverInfo").at("name")=="masterlab")++seen;
        if(rpc.at("id")==12&&rpc.at("result").at("tools").size()==ctl::actions().size())++seen;
        if(rpc.at("id")==13){
            auto view=ctl::parse(rpc.at("result").at("content").at(0).at("text").get<string>());
            if(view.at("ok")&&view.at("items").at(0).at("name")==doc.tracks.front().name)++seen;
        }
    }
    require(seen==3,"MCP stdio handshake, tools/list and tools/call against the desktop studio");
    auto previousVolume=doc.master.volume;
    auto staging=ctl::parse(R"({"action":"stage","label":"A/B","from":0,"to":0.65,"ops":[{"op":"bus.set","bus":"master","volume":-7}]})");
    staging["version"]=version();
    auto staged=call(staging);
    if(!staged.value("ok",false))throw Error(ctl::encode(staged));
    auto reviewId=staged["proposal"];
    auto compare=[&](string command){return call({{"action","review"},{"command",command},{"id",reviewId},{"version",version()}});};
    require(controller->tab==3&&staged["preview"]["before"].contains("true_peak_dbtp")&&doc.master.volume==previousVolume&&
        call({{"action","status"}}).at("proposal").at("id")==reviewId,"Prepare a mix proposal without touching the live master");
    require(compare("a").at("ok")&&cuePlay&&compare("b").at("ok")&&compare("difference").at("ok")&&compare("stop").at("ok")&&!cuePlay,
        "Audition original, proposed mix and null signal in a dummy audio session");
    require(compare("accept").at("committed")&&doc.master.volume==-7&&!controller->draft.outcome,
        "Accept the exact rendered proposal");
    require(call({{"action","history"},{"command","undo"},{"version",version()}}).at("ok")&&doc.master.volume==previousVolume,
        "Undo approved proposal as one edit");
    staging["version"]=version();
    reviewId=call(staging).at("proposal");
    auto previousSelection=edit.track;edit.track=0;
    if(previousSelection==0)edit.track=doc.tracks.front().id;
    require(compare("accept").at("code")=="conflict"&&doc.master.volume==previousVolume,"Decline proposal if the user changed selection");
    edit.track=previousSelection;
    require(compare("discard").at("ok")&&!controller->draft.outcome&&doc.master.volume==previousVolume,"Discard proposal without editing");
    controller->runEditor("check");
    auto last=now()+20;
    while(busy()&&now()<last)tick();
    auto manualId=controller->latest;
    require(!manualId.empty()&&call({{"action","status"}}).at("last_job")==""&&
        call({{"action","job"},{"id",manualId}}).at("code")=="not_found","Keep manual script results private from local clients");
    controller->updateAccess(ctl::Access::Files);
    auto saved=call({{"action","save_copy"},{"version",version()},{"collect",true},{"name","ИИ"}});
    if(!saved.at("ok").get<bool>())throw Error(ctl::encode(saved));
    auto file=path(saved.at("output").at("project").get<string>());
    require(fs::is_regular_file(file)&&file!=document&&loadProject(file,paths,{}).project.tracks.size()==count,"Save an independent interchange copy through the CLI");
    auto wave=call({{"action","export"},{"version",version()},{"from",0},{"to",.65},{"format",1},{"verify",true},{"name","Фрагмент"}});
    require(wave.at("output").at("verified")&&fs::is_regular_file(path(wave.at("output").at("file").get<string>())),
        "Render and independently verify a short WAV through live control");
    controller->updateAccess(ctl::Access::Off);
    auto disconnected=call({{"action","status"}});
    require(!disconnected.at("ok").get<bool>()&&!controller->endpoint,"Refuse requests immediately after disconnect");
    controller->tab=1;controller->sample(0);
}
}
