#include "check.hpp"
#include "storage.hpp"
#include "control/session.hpp"

using namespace ml;
template<class F>static bool refused(F f){try{f();return false;}catch(const Error&){return true;}}
int main()try{
    Project p;
    p.changeTimebase(Timebase::build({{0,85,{4,4},true},{8,150,{5,8},false},{16,120}}));
    Id a=p.addTrack("Perc").id,b=p.addTrack("Keys").id;
    p.track(a)->instrument=Instrument::Drums;
    Pattern x;x.name="Шаги";
    patterns::kit(x,a);x.rows.push_back({b,61});
    auto& r=x.rows.edit();
    r[0].cycle=3;r[0].steps[0]={true,90,82,85,-28,3,1,52,-9};
    r[1].distribute(16,3,2);r[1].rotate(16,-2);
    r.back().steps[15]={true,1,100,800,49,8,-2};
    x.swing=29;
    patterns::store(p,x);
    CHECK(patterns::linkedCount(p,x.id)==0);
    auto src=patterns::notes(x,a,122);
    CHECK(src.size()==21&&src[0].beat==0&&src[0].release==52&&src[0].deviation==-9);
    CHECK(src[0].key==37&&src[0].velocity==90);
    CHECK(patterns::notes(x,b,125).size()==8);
    auto placed=patterns::place(p,x,p.seconds(2),3);
    CHECK(placed.clips.size()==6&&patterns::linkedCount(p,x.id)==6);
    CHECK(refused([&]{patterns::place(p,x,p.seconds(2),3);}));
    CHECK(refused([&]{patterns::place(p,x,-2,1);}));
    CHECK(p.track(a)->clips[0].notes.front().id!=p.track(a)->clips[1].notes.front().id);
    for(auto& t:p.tracks)for(auto& c:t.clips){
        CHECK(std::abs(p.spanBeats(c.start,c.duration)-4)<1.e-7);
        std::set<Id> ids;
        for(auto& n:c.notes){CHECK(n.beat>=0&&n.length>.00009&&n.beat+n.length<=4.000001);CHECK(ids.insert(n.id).second);}
    }
    p.track(a)->midiOut.port=0;
    auto cue=patterns::audition(p,x,0);
    CHECK(cue.loop&&cue.tracks.size()==2&&cue.track(a)->clips.size()==1&&!cue.track(a)->midiOut.enabled());
    CHECK(p.track(a)->midiOut.enabled()&&p.track(a)->clips.size()==3);
    auto v=x;v.steps=24;v.rows.edit()[0].steps[0].velocity=125;
    patterns::store(p,v);
    CHECK(std::abs(p.quarter(p.track(a)->clips.back().start)-14)<1.e-6);
    CHECK(p.track(a)->clips.back().notes[0].velocity==125);
    CHECK(p.track(a)->clips.back().notes[0].id!=cue.track(a)->clips[0].notes[0].id);
    auto old=p;
    auto& first=p.track(a)->clips[0];
    first.notes.edit()[0].velocity=3;
    CHECK(!patterns::linked(p,a,first)&&patterns::linkedCount(old,x.id)==6);
    patterns::store(p,x);
    CHECK(first.notes[0].velocity==3&&p.track(a)->clips[1].notes[0].velocity==90);
    auto id=patterns::makeUnique(p,placed.clips[2]);
    CHECK(id!=x.id&&patterns::linkedCount(p,x.id)==3&&patterns::linkedCount(p,id)==2);
    x.rows.edit()[0].solo=true;
    patterns::store(p,x);
    CHECK(!p.track(b)->clips[2].notes.empty()&&p.track(b)->clips[1].notes.empty());
    auto sf=patterns::freeScene(p,x);
    auto sc=patterns::place(p,x,0,1,true,sf);
    CHECK(sf==0&&p.track(a)->sceneAt(0)->sessionOnly&&sc.clips.size()==2&&patterns::freeScene(p,x)==1);
    CHECK(refused([&]{patterns::place(p,x,0,1,true,sf);}));
    p.changeTempo(117);
    CHECK(patterns::linkedCount(p,id)==2);
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    auto file=temp.dir/path("Шаги.mlab");
    saveProject(p,file);
    auto q=loadProject(file,dirs,{}).project;
    CHECK(q.patterns.size()==2&&q.patterns[0].rows==p.patterns[0].rows);
    CHECK(patterns::linkedCount(q,x.id)==5&&patterns::linkedCount(q,id)==2);
    auto& from=*q.find(placed.clips[0]).second;
    CHECK(!patterns::linked(q,a,from)&&from.notes[0].velocity==3);
    auto capture=patterns::extract(q,a,from,4);
    CHECK(!capture.rows.empty()&&capture.steps==24);
    auto uid=q.find(placed.clips[2]).second->id;
    auto* part=q.find(uid).second;
    q.track(a)->split(uid,part->start+.5*part->duration,q);
    CHECK(patterns::linkedCount(q,id)==1);
    auto count=q.track(a)->clips.size();
    patterns::remove(q,id);
    CHECK(!patterns::find(q,id)&&!patterns::linkedCount(q,id)&&q.track(a)->clips.size()==count);
    Pattern dense;dense.steps=128;
    for(int row=0;row<64;++row){
        auto& ch=dense.rows.edit().emplace_back();ch.track=a;ch.cycle=1;
        ch.steps[0].active=true;ch.steps[0].repeat=8;
    }
    CHECK(refused([&]{patterns::place(q,dense,0,5,false);}));
    CHECK(count==q.track(a)->clips.size());
    {
        using namespace ml::ctl;
        Context env;env.version="test";env.access=Access::Edit;
        auto j=parse(R"({"action":"apply","version":"test","ops":[
          {"op":"track.add","as":"$t","name":"Probe","instrument":"drums"},
          {"op":"pattern.add","kit":"$t","as":"$p","length":24,"grid":6},
          {"op":"pattern.row","pattern":"$p","row":3,"cycle":5,"pulses":1,"rotate":2},
          {"op":"pattern.write","pattern":"$p","cells":[{"row":0,"step":1,"shift":-15,"repeat":3,"chance":53}]},
          {"op":"pattern.insert","pattern":"$p","as":"$c","copies":3,"bar":2},
          {"op":"pattern.set","pattern":"$p","length":30},
          {"op":"pattern.unique","clip":"$c","as":"$q"},
          {"op":"pattern.insert","pattern":"$q","scene":-1,"as":"$launch"},
          {"op":"pattern.detach","clip":"$c"}
        ]})");
        auto test=run({},env,j);CHECK(test.project);
        auto& copy=*test.project;
        CHECK(copy.patterns.size()==2&&copy.tracks[0].clips.size()==4);
        CHECK(patterns::linkedCount(copy,copy.patterns[0].id)==2&&patterns::linkedCount(copy,copy.patterns[1].id)==1);
        auto& aliases=test.data["aliases"];
        auto read=[&](J fields){fields["action"]="inspect";return inspectProject(copy,env,fields);};
        CHECK(read({{"view","patterns"}}).at("total")==2);
        CHECK(read({{"view","pattern_rows"},{"pattern",aliases["$p"]}}).at("total")==8);
        auto items=read({{"view","pattern_steps"},{"pattern",aliases["$p"]},{"row",0},{"offset",1},{"limit",1}});
        CHECK(items["total"]==30&&items["items"][0]["chance"]==53&&items["items"][0]["repeat"]==3);
        auto clips=read({{"view","clips"}});
        CHECK(clips["items"][0]["pattern"]==aliases["$q"]&&!clips["items"][1].contains("pattern"));
        CHECK(std::abs(copy.quarter(copy.tracks[0].clips[2].start)-9.)<.000001);
        auto broken=j;broken["ops"][3]["cells"][0]["step"]=24;
        CHECK(refused([&]{try{run({},env,broken);}catch(const Fault& ex){throw Error(ex.what());}}));
        auto invalid=j;invalid["ops"][3]["cells"][0]["typo"]=true;
        CHECK(refused([&]{try{run({},env,invalid);}catch(const Fault& ex){throw Error(ex.what());}}));
        j["ops"].push_back({{"op","pattern.remove"},{"pattern","$q"}});
        auto reduced=run({},env,j);
        CHECK(reduced.project->patterns.size()==1&&reduced.project->tracks[0].clips.size()==4);
        for(auto& tool:mcpTools())if(tool.at("name")=="masterlab_inspect"){
            auto& args=tool.at("inputSchema").at("properties");
            CHECK(args["row"]["type"]=="integer"&&args["pattern"]["type"]=="string"&&args["beat"]["type"]=="number");
        }
    }
    std::cout<<"Patterns, multi-track placement, clock, isolated preview, unique copies, collisions, copy-on-write edits and project round trip passed\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
