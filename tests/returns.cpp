#include "check.hpp"
#include "storage.hpp"
#include "control/session.hpp"

using namespace ml;
using namespace ml::ctl;
template<class Fn> bool rejected(Fn&& f){
    try{f();}catch(const std::exception&){return true;}return false;
}
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    vector<Frame> tone(4800);
    for(int k:{0,51,127,721,2031,3552,4798})tone[k]={.021f,-.013f};
    const auto file=temp.dir/path("Импульсы.wav");
    Writer w(file,{Format::Float32,48000,false});w.write(tone);w.finish();
    auto src=Source::read(file,dirs.cache);
    Project p;
    auto lag=[](int ms){Slot a(Fx::Limiter);a.p[3]=float(ms);return a;};
    p.master.fx.clear();
    auto g=p.addGroup("bus").id;
    auto h=p.addGroup("branch",g).id;
    p.group(g)->fx={lag(4)};p.group(h)->fx={lag(3)};
    auto id=p.addTrack("probe").id;
    auto& t=*p.track(id);t.output=h;t.fx={lag(2)};t.clips.push_back(Clip::audio(src));
    for(auto& b:p.returns)b.fx.clear();
    while(p.returns.size()<maxReturns)p.addReturn();
    CHECK(rejected([&]{p.addReturn();})&&rejected([&]{p.removeReturn(p.returns[1].id);}));
    for(int i=0;i<maxReturns;++i)t.sends[i].amount=.125f;
    p.returns[3].fx={lag(2)};p.returns[11].fx={lag(7)};
    p.returns[11].name="Long";
    auto verify=[&](auto expected){
        MixGraph graph(p,{},true);
        CHECK(graph.latency()==(2+3+4+7)*48);
        AudioBlock out;
        for(int i=0;i<int(tone.size())+graph.latency();i+=117){
            graph.render(i,117,out);
            CHECK(out.ok&&out.levels.count==int(p.returns.size())+3);
            for(int j=0;j<117;++j){
                int f=i+j-graph.latency();
                Frame want=(f>=0&&f<int(tone.size()))?expected(f):Frame{};
                CHECK((out.master[j]-want).peak()<3.e-6f);
            }
        }
    };
    verify([&](int f){return tone[f]*2.5f;});
    p.returns[11].solo=true;t.sends[11].pan=.75f;
    t.volume=-6;
    auto left=[&](int f){return Frame{tone[f].l*.25f,tone[f].r};};
    verify([&](int f){return left(f)*(.125f*toGain(-6.f));});
    t.sends[11].pre=true;
    verify([&](int f){return left(f)*.125f;});
    t.sends[11].mute=true;
    verify([&](int){return Frame{};});
    t.sends[11].mute=false;
    t.sends[11].amount=0;
    auto* lane=t.lane(Target::SendL,0,0,true);
    lane->midiCC=80;lane->set(0,.1f);lane->set(.08,.7f);
    auto check=[&](int f){return left(f)*lane->at(double(f)/p.rate,0);};
    verify(check);
    p.group(h)->sends[11].amount=.25f;
    auto both=[&](int f){return check(f)+tone[f]*(.25f*toGain(-6.f));};
    verify(both);
    // Disabled sources, wet-only monitoring and active return stems share timing.
    for(int k=0;k<11;++k)t.sends[k].amount=0;
    RenderOptions opts;opts.format=2;opts.verify=false;
    auto dir=temp.dir/path("Возвраты");
    auto stems=exportReturns(p,dirs,dir,opts);
    CHECK(stems.count==1&&stems.errors.empty());
    auto wet=Source::read(dir/path("L · Long.wav"),dirs.cache);
    for(int i=0;i<int(tone.size());++i)CHECK(((*wet)[i]-both(i)).peak()<3.e-6f);
    t.sends[2]={.8f,.3f,true,true};
    t.sends[4]={.4f,-.2f,false,false};
    t.sends[0]={.14f,.39f,false,true};
    auto& mod=t.macros.modulators.emplace_back();mod.enabled=false;
    mod.connect(int(Target::SendC));mod.connect(int(Target::SendL));mod.connect(firstMacroTarget+3);
    p.master.lane(Target::Crossfade,0,0,true)->set(0,.9f);
    p.master.lane(Target::Macro,0,1,true)->set(0,70);
    p.master.fx.emplace_back(Fx::Eq);
    p.master.lane(Target::Parameter,p.master.fx[0].id,3,true)->set(0,.53f);
    auto side=p.captureMix("All channels");p.versions[0]=side;
    auto fileProject=temp.dir/"matrix.mlab";saveProject(p,fileProject);
    auto state=loadProject(fileProject,dirs,Preferences{}).project;
    CHECK(state.returns.size()==12&&state.master.lane(Target::Crossfade)&&state.master.lane(Target::Macro,0,1));
    CHECK(state.master.lane(Target::Parameter,p.master.fx[0].id,3));
    CHECK(state.track(id)->sends==t.sends);
    auto prior=state.returns[2].id;
    auto kept=state.returns[11].id;
    MixGraph before(state,{},false);
    auto undo=state;
    state.removeReturn(prior);
    CHECK(!state.bus(prior)&&state.returnIndex(kept)==10&&state.returns.size()==11);
    CHECK(state.track(id)->sends[3]==t.sends[4]&&state.track(id)->sends[2]==Send{});
    CHECK(state.track(id)->lane(Target::SendK)->midiCC==80&&!state.track(id)->lane(Target::SendL));
    auto& d=state.track(id)->macros.modulators.front();
    CHECK(d.link(int(Target::SendK))&&d.link(firstMacroTarget+3)&&d.links.size()==2);
    CHECK(undo.versions[0]->mix.size()==state.versions[0]->mix.size()+1);
    state.track(id)->sends={};
    state.recallMix(*state.versions[0]);
    CHECK(state.track(id)->sends[10]==t.sends[11]&&state.track(id)->lane(Target::SendK));
    MixGraph after(state,{},false,&before);
    AudioBlock out;after.render(0,128,out);CHECK(out.ok&&out.levels.count==14);
    CHECK(undo.track(id)->lane(Target::SendL)&&undo.returns.size()==12);
    std::cout<<"12-way fan-out, group compensation, pan, pre/post, solo, stems and snapshot remapping OK\n";
    Context env;env.paths=dirs;env.folder=fs::canonical(temp.dir);env.access=Access::Files;env.version="qa";
    auto ops=parse(R"({"action":"apply","version":"qa","ops":[
        {"op":"track.add","as":"$source"},
        {"op":"return.add","name":"Tape","as":"$aux","kind":"echo"},
        {"op":"send.set","bus":"$source","destination":"$aux","db":-6,"pre":true,"pan":-0.5},
        {"op":"automation.write","bus":"$source","target":"send_c","points":[{"time":0,"value":0.2},{"time":1,"value":0.6}]},
        {"op":"mod.add","bus":"$source","as":"$mod"},
        {"op":"mod.map","bus":"$source","mod":"$mod","target":"send_c","low":0.1,"high":0.4},
        {"op":"bus.set","bus":"return_c","solo":true}
    ]})");
    auto made=run(Project{},env,ops);
    auto& s=*made.project;
    CHECK(s.returns[2].solo&&s.returns[2].fx.front().type==Fx::Echo);
    auto sends=inspectProject(s,env,{{"action","inspect"},{"view","sends"}});
    auto& item=sends.at("items").at(2);
    CHECK(sends.at("total")==3&&item.at("automated")==true&&item.at("modulated")==true);
    CHECK(item.at("pre")==true&&item.at("pan")==-.5&&std::abs(item.at("amount").get<float>()-toGain(-6.f))<.00001f);
    auto info=inspectProject(s,env,{{"action","inspect"},{"view","returns"}});
    CHECK(info.at("items").at(2).at("shortcut")=="return_c");
    for(auto source:{"return_a","return_c","master"}){
        auto bad=ops;bad["ops"][2]["bus"]=source;CHECK(rejected([&]{run(Project{},env,bad);}));
    }
    auto bad=ops;bad["ops"][3]["target"]="send_l";
    CHECK(rejected([&]{run(Project{},env,bad);}));
    ops["ops"].push_back({{"op","return.remove"},{"bus","$aux"}});
    auto removed=run(Project{},env,ops);
    CHECK(removed.project->returns.size()==2&&!removed.project->tracks.front().lane(Target::SendC));
    std::cout<<"Scripted send matrix, readback and loop rejection OK\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
