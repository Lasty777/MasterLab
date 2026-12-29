#include "check.hpp"
#include "control/session.hpp"
#include <iostream>

using namespace ml;
using namespace ml::ctl;
namespace {
template<class Fn> bool denied(Fn&& f){
    try{f();}catch(const std::exception&){return true;}return false;
}
void protocol(){
    CHECK(denied([]{parse(R"({"action":"status","action":"apply"})");}));
    CHECK(denied([]{parse(R"({"x":{"a":2,"a":4}})");}));
    CHECK(denied([]{parse(string(35,'[')+string(35,']'));}));
    CHECK(denied([]{parse(R"({"key":"abc\u0000c"})");}));
    CHECK(denied([]{authorize(parse(R"({"action":"inspect","extra":false})"),Access::Read);}));
    CHECK(denied([]{authorize(parse(R"({"action":"apply","ops":[{"op":"track.add"}]})"),Access::Read);}));
    CHECK(denied([]{authorize(parse(R"({"action":"check","ops":[{"op":"media.import"}]})"),Access::Read);}));
    CHECK(denied([]{authorize(parse(R"({"action":"check","ops":[{"op":"unknown"}]})"),Access::Files);}));
    CHECK(denied([]{authorize(parse(R"({"action":"inspect"})"),Access::Off);}));
    CHECK(parse(R"({"x":[{"v":1},{"v":2}]})").at("x").size()==2);
    MCP mcp;
    int count=0;
    auto reply=[&](const J& j){++count;return J{{"ok",true},{"action",j.at("action")}};};
    auto call=[&](string method,J params=J::object()){
        auto response=mcp.handle({{"id","42"},{"jsonrpc","2.0"},{"method",method},{"params",params}},reply);
        CHECK(response&&response->at("id")=="42");
        return *response;
    };
    CHECK(call("tools/list").contains("error"));
    auto meta=parse(R"({"_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28","io.modelcontextprotocol/clientInfo":{"name":"qa","version":"1"},"io.modelcontextprotocol/clientCapabilities":{}}})");
    CHECK(call("server/discover",meta)["result"]["supportedVersions"][0]=="2026-07-28");
    CHECK(call("tools/list",meta)["result"]["tools"].size()==actions().size());
    meta["_meta"]["io.modelcontextprotocol/protocolVersion"]="2999-01-01";
    CHECK(call("tools/list",meta)["error"]["code"]==-32022);
    CHECK(call("initialize",{{"protocolVersion","2025-11-25"}})["result"]["protocolVersion"]=="2025-11-25");
    CHECK(!mcp.handle(parse(R"({"jsonrpc":"2.0","method":"notifications/initialized"})"),reply));
    auto all=call("tools/list");
    CHECK(all["result"]["tools"].size()==actions().size());
    auto one=call("tools/call",{{"name","masterlab_status"}});
    CHECK(!one["result"]["isError"].get<bool>()&&count==1);
    auto wrong=call("tools/call",{{"name","masterlab_status"},{"arguments",{{"action","export"}}}});
    CHECK(wrong.contains("error")&&count==1);
    CHECK(call("tools/call",{{"name","masterlab_describe"}})["result"]["content"].size()==1&&count==1);
    CHECK(call("tools/call",{{"name","other"}}).contains("error"));
    CHECK(call("tools/call",{{"name","masterlab_apply"},{"arguments",{{"ops",J::array()}}}})["result"]["isError"]==true&&count==1);
    std::cout<<"JSON, version negotiation, "<<actions().size()<<" MCP tools, "<<operations().size()<<" edit operations and permission boundaries OK\n";
}
void testScripts(Context env){
    auto j=parse(R"({"action":"apply","version":"qa-7","ops":[
        {"op":"project.set","bpm":130,"title":"Контроль","numerator":7,"denominator":8,"loop":true,"loop_start":0,"loop_end":1.5},
        {"op":"group.add","as":"$group","name":"Group"},
        {"op":"track.add","as":"$track","name":"Test","output":"$group"},
        {"op":"clip.add","as":"$clip","track":"$track","beats":16},
        {"op":"notes.write","clip":"$clip","notes":[{"key":49,"beat":1.1,"length":0.07,"mute":true},{"key":59,"beat":2.4,"length":0.08,"mute":true}]},
        {"op":"notes.adjust","clip":"$clip","quantize":1,"transpose":1},
        {"op":"cc.write","clip":"$clip","controller":128,"points":[{"beat":0.2,"value":8250},{"beat":0.1,"value":8192},{"beat":0.2,"value":9871}]},
        {"op":"bus.set","bus":"$track","volume":-4,"pan":0.1,"send_a":0.32},
        {"op":"automation.write","bus":"$track","target":"volume","points":[{"time":0,"value":-6},{"time":1,"value":-3,"bend":0.25},{"time":1,"value":-4}]},
        {"op":"effect.add","bus":"$track","kind":"eq","as":"$filter"},
        {"op":"eq.band","device":"$filter","band":2,"hz":312,"db":-2.3,"q":1.4,"channel":"mid"},
        {"op":"effect.add","bus":"$track","kind":"parallel","as":"$rack"},
        {"op":"chain.set","device":"$rack","mode":"bands3","cuts":[170,3800]},
        {"op":"chain.assign","device":"$filter","parent":"$rack","branch":"B"},
        {"op":"macro.map","index":1,"device":"$filter","param":13,"low":-10,"high":10},
        {"op":"macro.set","index":1,"bus":"$track","value":70},
        {"op":"marker.add","time":0.4,"title":"Part"},
        {"op":"scene.set","index":0,"name":"Сцена"},
        {"op":"mix.store","name":"First","index":0}
    ]})");
    Project original;
    auto bad=j;bad["version"]="wrong";
    CHECK(denied([&]{run(original,env,bad);}));
    bad=j;bad["ops"].push_back({{"op","bus.set"},{"bus","$group"},{"output","$group"}});
    CHECK(denied([&]{run(original,env,bad);})&&original.tracks.empty());
    bad=j;bad["ops"][6]["controller"]=380;
    CHECK(denied([&]{run(original,env,bad);}));
    auto dry=j;dry["action"]="check";
    auto checked=run(original,env,dry);CHECK(!checked.project&&checked.data["changes"].size()==19);
    auto result=run(original,env,j);
    CHECK(result.project&&original.tracks.empty());
    auto& p=*result.project;auto& t=p.tracks[0];auto& c=t.clips[0];
    CHECK(p.signature.numerator==7&&p.loop&&t.output==p.groups[0].id);
    CHECK(t.lanes[0].points.size()==2&&t.lanes[0].points.back().value==-4);
    CHECK(c.notes.size()==2&&c.notes[0].key==50&&c.notes[0].beat==1&&c.notes[1].beat==2);
    CHECK(c.controllers[128].size()==2&&c.controllers[128].back().value==9871);
    CHECK(t.fx[0].type==Fx::Parallel&&t.fx[1].branch==1&&t.fx[1].parent==t.fx[0].id);
    CHECK(t.fx[1].p[12]==312&&std::abs(t.fx[1].p[13]-4)<.001f);
    CHECK(t.macros.count(1)==1&&p.versions[0]&&p.markers[0].title=="Part");
    env.clip=c.id;env.track=t.id;env.slot=t.fx[1].id;
    auto view=[&](string which,J query=J::object()){
        query["action"]="inspect";query["view"]=which;return inspectProject(p,env,query);
    };
    for(auto which:{"catalog","plugins","tracks","clips","overview","markers","versions","scenes","references","formats","files"})CHECK(view(which)["ok"]);
    {
        auto script=parse(R"({"action":"apply","version":"qa-7","ops":[
            {"op":"effect.add","kind":"spectral","bus":"master","fft":8192,"as":"$duck"},
            {"op":"effect.set","device":"$duck","sidechain":"selected_track","fft":4096,
             "params":{"0":1,"2":-39,"3":4.5,"6":200,"7":7900}},
            {"op":"automation.write","bus":"master","target":"parameter","device":"$duck","param":1,
             "points":[{"time":0,"value":65},{"time":1,"value":45}]}
        ]})");
        auto result=run(p,env,script);
        auto& fx=result.project->master.fx;
        auto found=std::find_if(fx.begin(),fx.end(),[](auto& m){return m.type==Fx::Spectral;});
        CHECK(found!=fx.end()&&found->sidechain==t.id&&found->resolution==4096&&found->p[3]==4.5f);
        script["ops"][1]["fft"]=2000;
        CHECK(denied([&]{run(p,env,script);}));
        script["ops"][0]["kind"]="eq";
        CHECK(denied([&]{run(p,env,script);}));
    }
    auto args=view("params",{{"device","selected_device"}});
    CHECK(args["total"]==48&&args["items"][12]["value"]==312);
    CHECK(view("notes",{{"clip","selected_clip"},{"limit",1}})["next"]==1);
    CHECK(view("notes",{{"clip","selected_clip"},{"offset",1}})["items"][0]["id"]==uid(c.notes[1].id));
    CHECK(view("cc",{{"clip","selected_clip"}})["total"]==2);
    CHECK(view("macros",{{"bus","selected_track"}})["items"][1]["links"].size()==1);
    CHECK(view("points",{{"bus","selected_track"},{"target","volume"}})["items"][1]["value"]==-4);
    auto other=parse(R"({"action":"apply","version":"qa-7","ops":[
        {"op":"clip.split","clip":"selected_clip","as":"$right","at":1.2},
        {"op":"clip.copy","clip":"$right","as":"$copy","start":10},
        {"op":"clip.trim","clip":"$copy","from":11,"to":12},
        {"op":"clip.set","clip":"$copy","name":"Копия","gain":-2},
        {"op":"effect.remove","device":"selected_device"},
        {"op":"mix.recall","index":0}
    ]})");
    auto change=run(p,env,other);
    auto& t2=change.project->tracks[0];
    CHECK(t2.clips.size()==3&&t2.clips.back().start==11&&t2.clips.back().name=="Копия"&&t2.fx.size()==2);
    CHECK(t.clips.size()==1&&c.notes.size()==2);
    std::cout<<"Atomic edits, MIDI, CC, aliases, rack routing, automation, macros, snapshots, clipping, ID paging and rollback OK\n";
}
void testCurves(Context env){
    auto cmd=parse(R"({"action":"apply","version":"qa-7","ops":[
        {"op":"track.add","as":"$t","name":"Notes"},
        {"op":"clip.add","as":"$a","track":"$t","beats":4},
        {"op":"notes.write","clip":"$a","notes":[{"key":49,"beat":1,"length":0.1,"deviation":-9,"release":39,"mute":true}]},
        {"op":"clip.copy","as":"$b","clip":"$a","beat":4},
        {"op":"envelope.set","clip":"$a","target":"velocity","period":2,"points":[{"phase":0,"value":50,"hold":true},{"beat":1,"value":120}]},
        {"op":"envelope.copy","clip":"$b","target":"velocity","source":"$a"},
        {"op":"envelope.remove","clip":"$a","target":"velocity"},
        {"op":"envelope.set","clip":"$b","target":"release","shape":"triangle","low":20,"high":70,"repetitions":1},
        {"op":"envelope.set","clip":"$b","target":"velocity","restart":true}
    ]})");
    env.access=Access::Edit;
    auto made=run(Project{},env,cmd);auto& p=*made.project;
    CHECK(!p.tracks[0].clips[0].envelopes);
    auto& c=p.tracks[0].clips[1];CHECK(c.envelopes&&c.envelopes->count()==2);
    env.clip=c.id;
    J q={{"action","inspect"},{"view","clip_envelopes"},{"clip","selected_clip"}};
    CHECK(inspectProject(p,env,q)["items"].size()==6);
    q["target"]="velocity";q["offset"]=1;
    auto data=inspectProject(p,env,q);
    CHECK(data["envelope"]["restart"]&&data["items"][0]["phase"]==.5);
    q={{"action","inspect"},{"view","notes"},{"clip","selected_clip"}};
    auto n=inspectProject(p,env,q)["items"][0];
    CHECK(n["deviation"]==-9&&n["release"]==39);
    cmd["ops"]=parse(R"([{"op":"notes.adjust","clip":"selected_clip","deviation":0,"release":19},
                 {"op":"envelope.print","clip":"selected_clip"}])");
    auto printed=run(p,env,cmd);
    auto& b=printed.project->tracks[0].clips[1];
    CHECK(!b.envelopes&&b.notes[0].velocity==120&&b.notes[0].release==45&&b.notes[0].deviation==0);
    cmd["ops"].push_back({{"op","envelope.set"},{"clip","selected_clip"},{"target","velocity"},
        {"points",J::array({J{{"phase",0},{"value",1}},J{{"phase",0},{"value",22}}})}});
    CHECK(denied([&]{run(p,env,cmd);}));
    CHECK(c.envelopes&&c.notes[0].velocity==100&&c.notes[0].release==39);
    std::cout<<"Envelope copy, normalized & beat points, printed MIDI, expression fields and rollback OK\n";
}
void testTempo(Context env){
    auto command=parse(R"({"action":"apply","version":"qa-7","ops":[
        {"op":"tempo.replace","points":[{"beat":0,"bpm":100,"ramp":true},{"beat":8,"bpm":140,"numerator":7,"denominator":8}]},
        {"op":"tempo.set","beat":15,"bpm":110},
        {"op":"tempo.set","beat":20,"bpm":135},
        {"op":"tempo.remove","beat":20},
        {"op":"track.add","as":"$track","name":"Map"},
        {"op":"clip.add","as":"$start","track":"$track","beats":3.5,"bar":3},
        {"op":"clip.copy","as":"$second","clip":"$start","beat":15},
        {"op":"clip.set","clip":"$start","beat":11.5},
        {"op":"marker.add","title":"B","bar":5}
    ]})");
    auto result=run(Project{},env,command);
    CHECK(result.project&&result.data["candidate"]["tempo_points"]==3);
    auto& p=*result.project;
    CHECK(p.tempoMap&&p.tempoMap->marks.size()==3&&p.tracks[0].clips.size()==2);
    auto& c=p.tracks[0].clips[0];
    CHECK(std::abs(p.quarter(c.start)-11.5)<1.e-6&&std::abs(p.quarter(c.end())-15)<1.e-6);
    CHECK(std::abs(p.markers[0].time-c.end())<1.e-6);
    auto v=inspectProject(p,env,{{"action","inspect"},{"view","tempo"},{"bar",3},{"limit",2}});
    CHECK(v["next"]==2&&v["position"]["meter"]=="7/8"&&v["position"]["time"]==4);
    CHECK(v["position"]["bpm"]==140&&v["items"][0]["ramp"]==true);
    command["ops"][0]["points"][1]["beat"]=0;
    CHECK(denied([&]{run(p,env,command);}));
    command["ops"]=J::array({J{{"op","tempo.clear"},{"bpm",120},{"move_markers",true}}});
    auto clear=run(p,env,command);
    CHECK(!clear.project->tempoMap&&clear.project->bpm==120);
    CHECK(std::abs(clear.project->markers[0].time-7.5)<.00001);
    std::cout<<"Automation client tempo edits, position queries, bar placement and rollback OK\n";
}
void testMedia(Context env){
    auto file=env.folder/path("Сигнал.wav");
    vector<Frame> buf(48000*2);
    for(int i=0;i<int(buf.size());++i){
        double phase=i*2*pi/48000;
        float a=float(.06*std::sin(phase*(220+30*phase)));
        buf[i]={a,a*.95f};
    }
    Writer w(file,{Format::Float32,48000,false},buf.size());w.write(buf);w.finish();
    Project p;
    auto make=parse(R"({"action":"apply","version":"qa-7","ops":[
        {"op":"track.add","as":"$audio"},
        {"op":"media.import","track":"$audio","file":"Сигнал.wav","as":"$wave"},
        {"op":"clip.set","clip":"$wave","fade_in":0.01,"fade_out":0.05},
        {"op":"master.level","target":-18,"ceiling":-1}
    ]})");
    for(auto name:{"../outside.wav","c:/test.wav","\\\\host\\audio.wav","NUL.wav","AUX .wav","bad.txt","signal.wav:stream"}){
        auto bad=make;bad["ops"][1]["file"]=name;
        CHECK(denied([&]{run(p,env,bad);}));
    }
    auto made=run(p,env,make);
    p=std::move(*made.project);env.track=p.tracks[0].id;
    env.clip=p.tracks[0].clips[0].id;
    auto curve=parse(R"({"action":"apply","version":"qa-7","ops":[
        {"op":"envelope.set","clip":"selected_clip","target":"gain","shape":"sine","low":-6,"high":0},
        {"op":"envelope.print","clip":"selected_clip"}
    ]})");
    env.access=Access::Edit;
    CHECK(denied([&]{run(p,env,curve);}));
    env.access=Access::Files;
    auto folders=[&]{return std::distance(fs::directory_iterator(env.folder),fs::directory_iterator{});};
    auto previous=folders();auto broken=curve;
    broken["ops"].push_back({{"op","envelope.remove"},{"clip","selected_clip"},{"target","pan"}});
    CHECK(denied([&]{run(p,env,broken);})&&previous==folders());
    CHECK(p.tracks[0].clips[0].file==file&&fs::is_regular_file(file));
    auto print=run(p,env,curve);
    CHECK(print.project->tracks[0].clips[0].file!=file&&fs::is_regular_file(print.project->tracks[0].clips[0].file));
    J q={{"action","measure"},{"type","quality"}};
    auto measurement=run(p,env,q).data["measurements"];
    auto loud=measurement["output"]["lufs_i"].get<double>();
    CHECK(std::abs(loud+18)<.5&&measurement["frequencies_hz"].size()==20);
    q["ops"]=parse(R"([{"op":"bus.set","bus":"master","volume":-6}])");
    auto quiet=run(p,env,q);
    CHECK(!quiet.project&&std::abs(quiet.data["measurements"]["output"]["lufs_i"].get<double>()-loud+6)<.2&&p.master.volume==0);
    J out={{"action","export"},{"version",env.version},{"name","Мастер"},{"format",4},{"report",true}};
    auto render=run(p,env,out).data["output"];
    CHECK(render["verified"]&&fs::is_regular_file(path(render["file"].get<string>()))&&fs::is_regular_file(path(render["report"].get<string>())));
    CHECK(run(p,env,out).data["output"]["folder"]!=render["folder"]);
    out["name"]="../Bad";CHECK(denied([&]{run(p,env,out);}));
    auto save=run(p,env,{{"action","save_copy"},{"version",env.version},{"name","Проверка"}}).data["output"];
    CHECK(save["collected"]);auto opened=loadProject(path(save["project"].get<string>()),env.paths,{});
    CHECK(opened.warnings.empty()&&opened.project.tracks[0].clips[0].src&&opened.project.tracks[0].clips[0].file!=file);
    env.access=Access::Read;
    CHECK(denied([&]{run(p,env,make);}));
    CHECK(denied([&]{inspectProject(p,env,{{"action","inspect"},{"view","files"}});}));
    CHECK(denied([&]{run(p,env,{{"action","save_copy"},{"version",env.version}});}));
    CHECK(run(p,env,q).data["ok"]);
    std::cout<<"Media confinement, level change, candidate comparison, verified FLAC, unique exports, reopened collected project OK\n";
}
}
int main()try{
    TestArea temp;
    Context env;
    env.paths={temp.dir,temp.dir,{},temp.dir};env.folder=fs::canonical(temp.dir);
    env.access=Access::Files;env.version="qa-7";
    protocol();testScripts(env);testCurves(env);testTempo(env);testMedia(env);return 0;
}catch(std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
