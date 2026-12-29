#include "check.hpp"
#include "control/session.hpp"
#include "audio/tuning.hpp"
#include "audio/expression.hpp"
#include <random>
#include "process.hpp"
using namespace ml;
using namespace ml::ctl;

namespace {
J ops(string_view value,bool apply=true){
    return {{"action",apply?"apply":"check"},{"version","1"},{"ops",parse(value)}};
}
template<class Fn> bool denied(Fn&& f){
    try{f();}catch(const std::exception&){return true;}return false;
}
int folders(const Context& env){
    int n=0;
    for(auto& d:fs::directory_iterator(env.folder))if(d.is_directory())++n;
    return n;
}
Project source(Context& env){
    Project p;
    vector<Frame> tone(48000);
    for(size_t n=0;n<tone.size();++n){
        float x=.15f*float(std::sin(n*2*pi*449.7/48000.));
        tone[n]={x,.68f*x};
    }
    Path name=env.folder/path("Проверка 449.wav");
    Writer w(name,{Format::Float32,48000,false},tone.size());w.write(tone);w.finish();
    p.bpm=120;
    auto& t=p.addTrack("Signal");
    t.clips.push_back(Clip::audio(Source::read(name,env.paths.cache)));
    env.clip=t.clips[0].id;env.track=t.id;
    return p;
}
void expressionOps(Context env){
    Project p;auto& t=p.addTrack("MPE");auto& c=t.clips.emplace_back(Clip::pattern(0,4,p));
    env.track=t.id;env.clip=c.id;
    auto first=ops(R"([
        {"op":"notes.write","clip":"selected_clip","notes":[
            {"beat":0,"length":2,"key":69,"expression":{"pitch":[{"phase":0,"value":0},{"phase":1,"value":1}]}},
            {"beat":0,"length":2,"key":69,"velocity":60}
        ]},
        {"op":"notes.expression","clip":"selected_clip","pressure":[{"phase":0,"value":0,"bend":0.41},{"phase":0.75,"value":110}]}
    ])");
    auto result=run(p,env,first);
    CHECK(result.project&&c.notes.empty());
    auto& candidate=*result.project;
    auto info=inspectProject(candidate,env,{{"action","inspect"},{"view","notes"},{"clip","selected_clip"}});
    auto id=info.at("items").at(0).at("id");
    CHECK(info.at("items").at(1).at("expression")==true);
    auto inspect=J{{"action","inspect"},{"view","expression"},{"clip","selected_clip"},{"note",id}};
    auto list=inspectProject(candidate,env,inspect).at("items");
    CHECK(list.size()==4&&list.at(3).at("beat")==1.5&&list.at(0).at("target")=="pitch");
    auto update=ops(R"([{"op":"notes.expression","clip":"selected_clip","pitch":[]},
                        {"op":"notes.set","clip":"selected_clip","release":85,"expression":{"slide":[{"phase":0,"value":75}]}}])");
    for(auto& step:update.at("ops"))step["ids"]=J::array({id});
    auto changed=run(candidate,env,update);CHECK(changed.project);
    auto& note=changed.project->tracks[0].clips[0].notes;
    CHECK(note[0].release==85&&note[0].gesture&&note[0].gesture->lines[0].empty()&&
          note[0].gesture->at(1,.7)==75&&note[0].gesture->at(2,.8)==110&&note[1].release==0);
    inspect["target"]="slide";
    CHECK(inspectProject(*changed.project,env,inspect).at("items").size()==1);
    first["ops"][1]["pressure"][0]["phase"]=.9;
    CHECK(denied([&]{run(p,env,first);}));
    update["ops"][1]["expression"]["slide"][0]["value"]=128;
    CHECK(denied([&]{run(candidate,env,update);}));
    std::cout<<"Per-note curve scripts, expression readback, selection, clear one lane and rollback OK\n";
}
void linkedOps(Context env){
    auto p=source(env);
    auto j=ops(R"([
        {"op":"track.add","as":"$other"},
        {"op":"clip.copy","clip":"selected_clip","as":"$peer","track":"$other","start":0},
        {"op":"link.set","tracks":["selected_track","$other"],"name":"Audio link","levels":true},
        {"op":"link.edit","clip":"selected_clip","mode":"gain","by":1.5},
        {"op":"take.store","clip":"selected_clip"}
    ])");
    auto r=run(p,env,j);
    CHECK(r.project&&r.project->editGroups.size()==1);
    auto& linked=*r.project;
    for(auto& t:linked.tracks)CHECK(t.takes.size()==1&&t.clips.size()==1&&t.clips[0].gain==1.5f);
    auto groups=inspectProject(linked,env,{{"action","inspect"},{"view","links"}});
    auto takes=inspectProject(linked,env,{{"action","inspect"},{"view","takes"},{"bus","selected_track"}});
    CHECK(groups.at("items").at(0).at("name")=="Audio link"&&takes.at("items").size()==1);
    auto v=ops(R"([
        {"op":"take.promote","track":"selected_track","pass":0,"from":0.15,"to":0.55,"fade_ms":5,"as":"$take"},
        {"op":"link.edit","clip":"$take","mode":"split","at":0.33,"zero_ms":3},
        {"op":"clip.crossfade","clip":"$take","length":0.04,"linked":true,"auto":true},
        {"op":"take.remove","track":"selected_track","pass":0},
        {"op":"link.set","index":1,"enabled":false}
    ])");
    auto result=run(linked,env,v);
    CHECK(result.project&&!result.project->editGroups[0].enabled);
    for(auto& t:result.project->tracks){
        CHECK(t.takes.empty()&&t.clips.size()==4);
        CHECK(std::abs(t.clips[1].end()-t.clips[2].start-.04)<.00001);
    }
    auto update=ops(R"([
        {"op":"link.edit","clip":"selected_clip","mode":"mute","mute":true},
        {"op":"link.edit","clip":"selected_clip","mode":"duplicate","by":2.5},
        {"op":"link.edit","clip":"selected_clip","mode":"move","by":0.125},
        {"op":"link.edit","clip":"selected_clip","mode":"trim_left","by":0.125},
        {"op":"link.remove","index":1}
    ])");
    CHECK(denied([&]{run(*result.project,env,update);}));
    auto moved=run(linked,env,update);CHECK(moved.project&&moved.project->editGroups.empty());
    for(auto& t:moved.project->tracks){
        CHECK(t.clips.size()==2&&t.clips.front().muted&&t.clips[0].start==.25&&t.clips[1].start==2.5);
    }
    CHECK(denied([&]{run(linked,env,ops(R"([
        {"op":"link.set","index":1,"levels":false},
        {"op":"link.edit","clip":"selected_clip","mode":"gain","by":4}
    ])"));}));
    CHECK(linked.editGroups[0].levels&&linked.tracks[0].clips[0].gain==1.5f);
    std::cout<<"Linked edits, take aliases, shared transitions and rollback OK\n";
}
void fades(Context env){
    auto p=source(env);
    auto j=ops(R"([
        {"op":"clip.set","clip":"selected_clip","fade_in":0.18,"curve_in":"root","bend_in":-0.42},
        {"op":"clip.split","clip":"selected_clip","at":0.50032,"zero_ms":6,"as":"$right"},
        {"op":"clip.crossfade","clip":"selected_clip","next":"$right","length":0.012,"auto":true}
    ])");
    auto result=run(p,env,j);
    CHECK(result.project&&result.project->tracks[0].clips.size()==2);
    auto& a=result.project->tracks[0].clips[0];
    auto& b=result.project->tracks[0].clips[1];
    CHECK(a.edgeCurve(true)==Curve::Root&&std::abs(a.inShape.bend+.42f)<.00001f);
    CHECK(a.edgeCurve(false)==Curve::Smooth&&b.edgeCurve(true)==Curve::Smooth);
    CHECK(std::abs(a.end()-b.start-.012)<.00001&&std::abs((a.end()+b.start)*.5-.50032)>.000001);
    auto info=inspectProject(*result.project,env,{{"action","inspect"},{"view","clips"},{"bus","selected_track"}});
    CHECK(info.at("items").at(0).at("curve_in")=="root"&&info.at("items").at(1).at("curve_in")=="smooth");
    auto full=ops(R"([
        {"op":"clip.copy","clip":"selected_clip","start":1,"as":"$copy"},
        {"op":"clip.crossfade","clip":"selected_clip","next":"$copy","length":0.15,"curve":"equal_s","bend_out":0.37}
    ])");
    CHECK(denied([&]{run(p,env,full);}));
    full["ops"][1]["slide"]=true;full["ops"][1].erase("next");auto moved=run(p,env,full);
    CHECK(moved.project&&std::abs(moved.project->tracks[0].clips[1].start-.85)<.00001);
    CHECK(moved.project->tracks[0].clips[1].inShape.bend==-.37f);
    std::cout<<"Linked fade curves, zero crossing, anchored and sliding script transitions OK\n";
}
void modulation(Context env){
    auto p=source(env);
    auto j=ops(R"([
        {"op":"mod.add","bus":"master","wave":"shape","target":"macro","param":0,"curve":[{"x":0,"y":1},{"x":0.2,"y":0,"hold":true},{"x":1,"y":1}],"as":"$pump"},
        {"op":"mod.add","bus":"master","wave":"follower","target":"volume","source":"selected_track","gain":6,"detector":"side","as":"$key"},
        {"op":"mod.map","bus":"master","mod":"$pump","target":"pan","low":-0.7,"high":0.7},
        {"op":"mod.set","bus":"master","mod":"$key","position":0,"attack":3.5,"release":350},
        {"op":"mod.map","bus":"master","mod":"$pump","target":"macro","param":0,"relative":true,"low":0,"high":18},
        {"op":"mod.add","bus":"selected_track","wave":"pulse","beats":2,"target":"send_a","as":"$gate"},
        {"op":"mod.unmap","bus":"selected_track","mod":"$gate","target":"send_a"},
        {"op":"mod.remove","bus":"selected_track","mod":"$gate"}
    ])");
    auto result=run(p,env,j);
    CHECK(result.project&&result.project->tracks[0].macros.modulators.empty());
    auto& mods=result.project->master.macros.modulators;
    CHECK(mods.size()==2&&mods[0].wave==ModWave::Follower&&mods[0].source==env.track);
    CHECK(mods[1].links.size()==2&&mods[1].curve.points[1].hold&&mods[0].attack==3.5);
    auto info=inspectProject(*result.project,env,{{"action","inspect"},{"view","modulators"},{"bus","master"}});
    auto& items=info.at("items");
    CHECK(items.size()==2&&items[0]["detector"]=="side"&&items[1]["curve"].size()==3);
    CHECK(items[1]["links"][0]["relative"]==true&&items[1]["links"][0]["high"]==18&&items[0]["source"]==uid(env.track));
    j["action"]="stage";auto review=run(p,env,j);
    CHECK(review.draft&&review.draft->after&&review.draft->before&&!p.master.macros.modulators.size());
    auto frozen=j;
    frozen["action"]="apply";
    frozen["ops"].push_back({{"op","mod.print"},{"bus","master"},{"target","volume"}});
    auto live=run(p,env,frozen);
    CHECK(live.project&&live.project->master.lane(Target::Volume)&&!live.project->master.macros.drives(0));
    CHECK(live.project->master.macros.drives(1)&&live.project->master.macros.drives(firstMacroTarget));
    auto bad=j;bad["ops"][0]["curve"][0]["x"]=.1;CHECK(denied([&]{run(p,env,bad);}));
    bad=j;bad["ops"][1]["source"]="master";CHECK(denied([&]{run(p,env,bad);}));
    bad=j;bad["ops"][2]["low"]=-50;CHECK(denied([&]{run(p,env,bad);}));
    bad=j;bad["ops"][0]["param"]=16;CHECK(denied([&]{run(p,env,bad);}));
    bad=j;bad["ops"][1]["target"]="send_b";CHECK(denied([&]{run(p,env,bad);}));
    std::cout<<"Scripted modulators, curves, side input, destinations, A/B review, rollback and inspection OK\n";
}
void zones(Context env){
    auto p=source(env);
    auto j=ops(R"([
        {"op":"clip.slice","clip":"selected_clip","as":"$kit","clip_as":"$seq","points":[0.18,0.75],"root":50},
        {"op":"sample.set","track":"$kit","key":51,"name":"Центр","mode":"ping_pong","filter":"low_pass","cutoff":550,"gain":-2,"choke":4,"reverse":true},
        {"op":"sample.set","clip":"selected_clip","track":"$kit","key":62,"loop_start":0.2,"loop_end":0.7,"pan":-50},
        {"op":"sample.clear","track":"$kit","key":50},
        {"op":"sample.load","file":"Проверка 449.wav","track":"selected_track"},
        {"op":"sample.set","track":"selected_track","root":64,"tune":-4,"attack":100,"sustain":37,"mode":"loop","start":0.14,"end":0.7},
        {"op":"notes.adjust","clip":"$seq","transpose":1}
    ])");
    auto r=run(p,env,j);
    CHECK(!p.tracks[0].clips[0].muted&&r.project->tracks[0].clips[0].muted);
    CHECK(r.project->tracks[1].pads.size()==3);
    auto view=inspectProject(*r.project,env,{{"action","inspect"},{"view","samples"},{"bus",r.data["aliases"]["$kit"]}});
    auto& center=view["items"][0];
    CHECK(center["key"]==51&&center["mode"]=="ping_pong"&&center["choke"]==4&&center["reverse"]==true);
    CHECK(std::abs(center["start"].get<double>()-.18)<1e-5&&center["end"]==.75);
    CHECK(r.project->tracks[1].clips[0].notes.front().key==51);
    CHECK(r.project->tracks[0].sample.root==64&&r.project->tracks[0].sample.looped());
    j["ops"][0]["points"]=J::array({.6,.5});
    CHECK(denied([&]{run(p,env,j);}));
    j["ops"][0]["points"]=J::array({.2,.7});
    j["ops"][3]["key"]=10;
    CHECK(denied([&]{run(p,env,j);}));
    CHECK(p.tracks.size()==1&&!p.tracks[0].sampler);
    env.access=Access::Edit;
    CHECK(denied([&]{run(p,env,ops(R"([{"op":"sample.load","file":"Проверка 449.wav","track":"selected_track"}])"));}));
    std::cout<<"Clip to pad sampler, zones, pattern, readback and file permissions OK\n";
}
void audio(Context env){
    auto p=source(env);
    auto j=ops(R"([
        {"op":"clip.to_midi","clip":"selected_clip","as":"$new","clip_as":"$pattern","expression":true},
        {"op":"clip.stems","clip":"selected_clip","as":"$group","mode":"mid_side","track_as":["$mid","$side"],"clip_as":["$m","$s"]},
        {"op":"bus.set","bus":"$side","volume":-2},
        {"op":"clip.repair","clip":"$s","mode":"band","channel":"side","low":350,"high":530,"db":-32},
        {"op":"clip.repair","clip":"$s","mode":"noise","noise_from":0.1,"noise_to":0.28,"amount":0.2},
        {"op":"clip.tune","clip":"$m","strength":100,"notes":[{"index":0,"target":69}]},
        {"op":"clip.warp","clip":"$s","beats":2.5,"markers":[{"source":0.35,"beat":0.62}],"follow":true}
    ])",false);
    auto base=folders(env);
    auto check=run(p,env,j);
    CHECK(!check.project&&p.tracks.size()==1&&folders(env)==base);
    auto wrong=j;wrong["ops"][6]["markers"][0]["beat"]=3;
    CHECK(denied([&]{run(p,env,wrong);})&&folders(env)==base);
    j["action"]="apply";
    auto out=run(p,env,j);
    auto& mixed=*out.project;
    CHECK(mixed.tracks.size()==4&&mixed.groups.size()==1&&folders(env)==base+1);
    auto& melody=mixed.tracks[1];
    CHECK(melody.mute&&melody.clips[0].notes.size()==1&&melody.clips[0].notes[0].key==69&&melody.clips[0].controllers.contains(pitchBend));
    auto& s=mixed.tracks[3];
    CHECK(s.volume==-2&&s.output==mixed.groups[0].id&&s.clips[0].warp&&std::abs(s.end()-1.25)<.0001);
    auto alias=out.data.at("aliases");
    auto w=inspectProject(mixed,env,{{"action","inspect"},{"view","warp"},{"clip",alias["$s"]}});
    CHECK(w["total"]==1&&std::abs(w["items"][0]["source"].get<double>()-.35)<1.e-5);
    auto tuning=inspectProject(mixed,env,{{"action","inspect"},{"view","tuning"},{"clip",alias["$m"]}});
    CHECK(tuning["items"][0]["target"]==69&&tuning["items"][0]["manual"]==true);
    auto again=ops(R"([{"op":"clip.tune","strength":72}])");
    again["ops"][0]["clip"]=alias["$m"];
    auto reprocessed=run(mixed,env,again);
    auto map=reprocessed.project->tracks[2].clips[0].tuning;
    CHECK(map&&map->src==mixed.tracks[2].clips[0].tuning->src&&map->opt.strength==72&&map->notes[0].target==69&&map->notes[0].manual);
    auto undo=ops(R"([{"op":"clip.unwarp"},{"op":"clip.untune"}])");
    undo["ops"][0]["clip"]=alias["$s"];undo["ops"][1]["clip"]=alias["$m"];
    auto dry=run(mixed,env,undo);
    CHECK(!dry.project->tracks[2].clips[0].tuning&&!dry.project->tracks[3].clips[0].warp);
    CHECK(std::abs(dry.project->tracks[3].end()-1)<.001);
    auto saved=run(mixed,env,{{"action","save_copy"},{"version",env.version},{"name","Партии"}});
    auto file=path(saved.data["output"]["project"].get<string>());
    auto reopened=loadProject(file,env.paths,{});
    CHECK(reopened.warnings.empty()&&reopened.project.tracks[2].clips[0].tuning&&reopened.project.tracks[3].clips[0].warp);
    CHECK(fs::is_regular_file(reopened.project.tracks[3].clips[0].warp->file));
    std::cout<<"Dry run scratch cleanup, stem group, melody, noise print, pitch edits, warp, collect and reopen OK\n";
}
void arrange(Context env){
    auto p=source(env);
    auto edits=ops(R"([
        {"op":"id.bind","kind":"track","index":0,"as":"$old"},
        {"op":"track.add","as":"$synth","name":"Синт"},
        {"op":"clip.add","as":"$step","track":"$synth","beats":2,"scene":4},
        {"op":"notes.write","clip":"$step","notes":[{"key":60,"beat":0,"length":1,"velocity":105}]},
        {"op":"notes.transform","clip":"$step","kind":"velocity","style":0,"seed":23},
        {"op":"effect.add","as":"$arp","kind":"arp","bus":"$synth"},
        {"op":"notes.arp","clip":"$step","as":"$print","clip_as":"$baked"},
        {"op":"clip.follow","clip":"$baked","follow":"next","repeats":2},
        {"op":"scene.set","index":4,"color":1,"stop_empty":false,"follow":"jump","jump":6,"chance":65},
        {"op":"track.copy","track":"$synth","as":"$strip","clips":false},
        {"op":"macro.set","bus":"$strip","index":1,"value":65},
        {"op":"macro.variation","bus":"$strip","mode":"store","index":0},
        {"op":"macro.set","bus":"$strip","index":1,"value":15},
        {"op":"macro.variation","bus":"$strip","mode":"store","index":1},
        {"op":"macro.variation","bus":"$strip","mode":"morph","index":0,"to":1,"amount":0.5},
        {"op":"bus.set","bus":"master","cross_law":"overlap"}
    ])");
    auto out=run(p,env,edits);
    auto& a=*out.project;
    CHECK(out.data["aliases"]["$old"]==uid(env.track));
    CHECK(a.tracks.size()==4&&a.tracks[1].clips[0].muted&&a.tracks[2].clips[0].follow.kind==FollowKind::Next);
    CHECK(a.tracks[3].macros.dials[1].value==40&&a.tracks[3].fx.front().id!=a.tracks[1].fx.front().id);
    CHECK(a.tracks[3].clips.empty()&&a.master.crossLaw==CrossLaw::Overlap);
    CHECK(a.scenes[4].follow.target==6&&!a.scenes[4].stopEmpty&&a.scenes[4].follow.chance==65);
    auto view=[&](string v){return inspectProject(a,env,{{"action","inspect"},{"view",v},{"bus",uid(a.tracks[3].id)}});};
    CHECK(view("variations")["items"][1]["values"][1]==15&&view("transforms")["total"]==12);
    CHECK(view("scales")["items"][0]["intervals"].size()==12&&view("scenes")["items"][4]["follow"]["jump"]==6);
    auto editTime=ops(R"([
        {"op":"marker.add","time":0.3,"title":"Test"},
        {"op":"time.edit","mode":"repeat","from":0,"to":0.5},
        {"op":"time.edit","mode":"insert","from":0.1,"to":0.6},
        {"op":"time.edit","mode":"remove","from":0.1,"to":0.6},
        {"op":"time.consolidate","track":"selected_track","from":0,"to":1.5,"as":"$glued"},
        {"op":"track.freeze","track":"selected_track"}
    ])");
    auto result=run(p,env,editTime);
    auto& b=*result.project;
    CHECK(b.markers.size()==2&&std::abs(b.markers[1].time-.8)<1.e-6&&b.tracks[0].frozen);
    CHECK(b.tracks[0].clips[0].src->count==72000&&b.tracks[0].clips.size()==1);
    auto undo=run(b,env,ops(R"([{"op":"track.unfreeze","track":"selected_track"}])"));
    CHECK(!undo.project->tracks.front().frozen);
    std::cout<<"Follow actions, transformed notes, arp, macro variations, time editing, consolidation and freeze OK\n";
}
void album(Context env){
    source(env);
    Project p;
    auto q=ops(R"([
        {"op":"album.set","title":"Проверка","artist":"Lab","barcode":"4006381333931"},
        {"op":"album.append","files":["Проверка 449.wav","Проверка 449.wav"],"gap":-0.1,"match":true},
        {"op":"marker.set","index":1,"title":"Tail","artist":"Test","isrc":"zz-0a0-24-00001"},
        {"op":"reference.set","index":4,"file":"Проверка 449.wav"},
        {"op":"reference.edit","index":4,"from":0.1,"to":0.85,"weight":0.55}
    ])");
    auto result=run(p,env,q);auto& a=*result.project;
    CHECK(a.album.title=="Проверка"&&a.markers.size()==2&&a.markers[1].isrc=="ZZ0A02400001");
    CHECK(std::abs(a.duration()-1.9)<1.e-6&&a.ref().weight==.55f&&a.ref().analysis);
    CHECK(inspectProject(a,env,{{"action","inspect"},{"view","album"}}).at("artist")=="Lab");
    env.paths.binary=path(SDL_GetBasePath());
    if(!fs::is_regular_file(executable(env.paths.binary,"ffmpeg")))return;
    auto cover=env.paths.binary/"assets"/"masterlab.png";
    if(fs::is_regular_file(cover)){
        fs::copy_file(cover,env.folder/"cover.png");
        auto covered=run(a,env,ops(R"([{"op":"album.artwork","file":"cover.png"}])"));
        a=std::move(*covered.project);
        CHECK(a.album.artwork&&a.album.artFile.filename()=="cover.png");
    }
    auto r=run(a,env,{{"action","export"},{"version",env.version},{"mode","album"},{"depth",16},{"format",4}});
    auto& report=r.data.at("output");
    CHECK(report["count"]==2&&report["verified"]&&report["depth"]==16&&report["rate"]==44100);
    int cues=0,tracks=0;
    for(const auto& item:report["files"]){
        auto file=path(item.get<string>());
        CHECK(fs::is_regular_file(file));cues+=ext(file)==".cue";tracks+=ext(file)==".flac";
    }
    CHECK(cues==1&&tracks==2);
    auto invalid=q;invalid["ops"][0]["barcode"]="4006381333932";
    CHECK(denied([&]{run(p,env,invalid);}));
    std::cout<<"Montage, metadata, reference region, continuous album, CUE and FLAC tracks OK\n";
}
void proposals(Context env){
    auto p=source(env);
    auto j=ops(R"([
        {"op":"clip.repair","clip":"selected_clip","mode":"band","low":320,"high":800,"db":-6}
    ])");
    j["action"]="stage";j["from"]=.1;j["to"]=.9;
    auto count=folders(env);
    {
        auto r=run(p,env,j);
        CHECK(r.project&&r.pending&&r.pending->intact()&&r.draft);
        CHECK(folders(env)==count+1&&r.draft->before->count==38400&&r.draft->after->count==38400);
        CHECK(r.data["proposal"].is_string()&&!r.data["committed"].get<bool>());
        auto gain=r.draft->a.wet.integrated-r.draft->b.wet.integrated;
        CHECK(std::abs(gain-6)<.08);
        CHECK(p.tracks[0].clips[0].file!=r.project->tracks[0].clips[0].file);
    }
    CHECK(folders(env)==count);
    Path retained,extra,changed;
    {
        auto r=run(p,env,j);
        retained=r.project->tracks[0].clips[0].file;r.commit();
    }
    CHECK(fs::is_regular_file(retained)&&folders(env)==count+1);
    {
        auto r=run(p,env,j);
        extra=r.pending->folder/"notes.txt";saveText(extra,"A user note");
        changed=r.project->tracks[0].clips[0].file;
        saveText(changed,"A user edit");
        CHECK(!r.pending->intact());
    }
    CHECK(readText(extra)=="A user note"&&readText(changed)=="A user edit");
    auto empty=ops(R"([
        {"op":"track.add","as":"$audio"},
        {"op":"media.import","track":"$audio","file":"Проверка 449.wav"}
    ])");
    empty["action"]="stage";
    auto silent=run(Project{},env,empty);
    CHECK(!silent.draft->a.wet.valid()&&silent.draft->b.wet.valid()&&silent.draft->before->peak==0);
    j["to"]=1000;auto prev=folders(env);CHECK(denied([&]{run(p,env,j);})&&prev==folders(env));
    env.access=Access::Read;
    CHECK(denied([&]{authorize(empty,env.access);}));
    std::cout<<"A/B comparison, aligned preview, draft media discard, commit and retention of manually changed files OK\n";
}
void phase(Context env){
    Project p;
    std::mt19937 random(17);
    vector<Frame> a(48000),b(a.size());
    for(size_t i=0;i<a.size();++i){
        float x=float(random())/4294967296.f-.5f;
        a[i]={x,x};if(i>=36)b[i]=a[i-36]*-1.f;
    }
    p.addTrack("Anchor").clips.push_back(Clip::audio(Source::fromPCM(std::move(a),48000)));
    p.addTrack("Other").clips.push_back(Clip::audio(Source::fromPCM(std::move(b),48000)));
    auto anchor=uid(p.tracks[0].id),moving=uid(p.tracks[1].id);
    J data={{"action","measure"},{"type","phase"},{"track",moving},{"anchor",anchor},{"from",.1},{"to",.7},{"channel","auto"}};
    auto report=run(p,env,data).data["measurements"];
    CHECK(report["confident"]&&report["invert"]==true&&std::abs(report["delay_ms"].get<double>()+.75)<.0001);
    CHECK(!p.tracks[1].invert&&!p.tracks[1].trackDelay);
    auto edit=ops(R"([{"op":"track.align"}])");
    edit["ops"][0]["track"]=moving;edit["ops"][0]["anchor"]=anchor;
    auto changed=run(p,env,edit);
    CHECK(changed.project->tracks[1].invert&&std::abs(changed.project->tracks[1].trackDelay+.75)<.0001);
    edit["ops"][0]["window_ms"]=.5;
    CHECK(denied([&]{run(p,env,edit);}));
    std::cout<<"Measure and apply phase alignment, refuse uncertain match OK\n";
}
}
int main()try{
    TestArea temp;
    Context env;env.paths={temp.dir,temp.dir,{},temp.dir};env.folder=fs::canonical(temp.dir);
    env.access=Access::Files;env.version="1";zones(env);audio(env);phase(env);arrange(env);album(env);proposals(env);modulation(env);expressionOps(env);linkedOps(env);fades(env);return 0;
}catch(std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
