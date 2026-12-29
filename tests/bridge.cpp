#include "check.hpp"
#include "storage.hpp"
#include "audio/instruments.hpp"
#include "control/session.hpp"
#include <SDL3/SDL.h>
using namespace ml;
using namespace ml::plug;
int main(int argc,char** argv) try {
    CHECK(argc>=3);
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(),"MASTERLAB_TEST_HIDDEN","1",true);
    auto dir=path(SDL_GetBasePath());
    std::cout<<"Program "<<utf8(dir)<<std::endl;
    TestArea temp;
    {
        EditorFeed pipe;
        pipe.head=pipe.tail=0xffffffc0u;
        EditorMove e{};e.value=.2f;
        for(uint32_t n=0;n<EditorFeed::capacity;++n){e.id=n;CHECK(pipe.push(e));}
        CHECK(!pipe.push(e)&&pipe.lost==1);
        for(uint32_t n=0;n<EditorFeed::capacity;++n){CHECK(pipe.pop(e));CHECK(e.id==n);}
        CHECK(!pipe.pop(e));
    }
    for(int i=1;i<argc;++i) {
        auto file=fs::absolute(path(argv[i]));
        auto shadow=temp.dir/path("Проверка VST "+std::to_string(i)+ext(file));
        fs::copy_file(file,shadow);
        std::cout<<"Check "<<utf8(shadow)<<std::endl;
        auto catalog=Bridge::inspect(dir,shadow);
        CHECK(catalog.size()==1);
        auto& info=catalog[0];
        std::cout<<info.name<<" "<<info.label()<<" "<<info.bits<<"-bit "<<info.uid<<std::endl;
        {
            Project project;project.rate=48000;project.master.fx.clear();
            auto src=Source::fromPCM(vector<Frame>(20000,{.125f,-.0625f}),48000,{});
            float multiple=0;
            for(int j=0;j<4;++j){
                auto& t=project.addTrack("Instance "+std::to_string(j));
                t.clips.push_back(Clip::audio(src));
                auto& unit=t.fx.emplace_back(Fx::Plugin);unit.info=info;
                unit.plugin=Bridge::create(dir,info,48000);
                CHECK(unit.plugin->set(0,.125f*(1+j)));
                multiple+=.125f*(1+j);
                if(j==3){unit.sidechain=project.tracks[0].id;multiple+=1.f;}
            }
            Monitor monitor;monitor.threads=4;
            {
                MixGraph graph(project,monitor,false);
                CHECK(graph.concurrency()==4);
                AudioBlock audio;
                for(int block=0;block<24;++block){
                    graph.render(block*512,512,audio);
                    CHECK(audio.ok);
                    if(block==0)continue;
                    for(int k=0;k<512;++k){
                        CHECK(std::abs(audio.master[k].l-.125f*multiple)<.00001f);
                        CHECK(std::abs(audio.master[k].r+.0625f*multiple)<.00001f);
                    }
                }
            }
            project.tracks[1].fx[0].plugin=project.tracks[0].fx[0].plugin;
            CHECK(MixGraph(project,monitor,false).concurrency()==1);
            std::cout<<"Concurrent plug-in processing, raw aux input and shared-instance fallback OK"<<std::endl;
        }
        {
            Project doc;Edit edit;History history;
            auto& m=doc.master.fx.emplace_back(Fx::Plugin);m.info=info;
            m.plugin=Bridge::create(dir,info,48000);
            CHECK(m.plugin->set(0,.375f));
            {
                ctl::Context ctx;ctx.paths={dir,temp.dir,{},temp.dir};ctx.access=ctl::Access::Edit;
                ctx.version="1";ctx.plugins={info};ctx.slot=m.id;
                auto query=ctl::parse(R"({"action":"inspect","view":"params","device":"selected_device"})");
                auto value=[&]{return ctl::inspectProject(doc,ctx,query).at("items").at(0).at("value").get<float>();};
                CHECK(std::abs(value()-.375f)<.00001f);
                auto editScript=ctl::parse(R"({"action":"check","version":"1","ops":[
                   {"op":"effect.set","device":"selected_device","params":{"0":0.65}},
                   {"op":"effect.add","bus":"master","kind":"plugin","plugin":0,"params":{"0":0.75}}]})");
                auto dry=ctl::run(doc,ctx,editScript);
                CHECK(!dry.project&&std::abs(value()-.375f)<.00001f);
                editScript["action"]="apply";
                auto invalid=editScript;invalid["ops"][1]["params"]["99"]=0;
                bool rejected=false;
                try{ctl::run(doc,ctx,invalid);}catch(const ctl::Fault&){rejected=true;}
                CHECK(rejected&&std::abs(value()-.375f)<.00001f);
                auto ok=ctl::run(doc,ctx,editScript);
                CHECK(ok.project&&std::abs(value()-.375f)<.00001f);
                auto& chain=ok.project->master.fx;
                CHECK(std::abs(findSlot(chain,m.id)->plugin->parameters(0).front().value-.65f)<.00001f);
                CHECK(std::abs(chain.back().plugin->parameters(0).front().value-.75f)<.00001f);
                auto source=doc;source.master.fx.clear();auto& original=source.addTrack("Original");
                original.fx={m};ctx.track=original.id;
                auto pair=ctl::run(source,ctx,ctl::parse(R"({"action":"apply","version":"1","ops":[
                   {"op":"track.copy","track":"selected_track","as":"$copy"}]})"));
                auto& duplicate=pair.project->tracks.back().fx.back();
                CHECK(duplicate.id!=m.id&&duplicate.plugin!=m.plugin);
                CHECK(std::abs(duplicate.plugin->parameters(0).front().value-.375f)<.00001f);
                CHECK(duplicate.plugin->set(0,.82f)&&std::abs(value()-.375f)<.00001f);
                std::cout<<"Private script VST instance for check, rollback and commit OK"<<std::endl;
            }
            Project queueDoc;queueDoc.master.fx={m};
            queueDoc.addTrack("Impulse").clips.push_back(Clip::audio(Source::fromPCM(vector<Frame>(8000,{.5f,-.5f}),48000,{})));
            auto plan=RenderPlan::capture(std::move(queueDoc),{},temp.dir,false);
            CHECK(!plan.mix->master.fx[0].plugin&&plan.mix->master.fx[0].detachedForRender);
            std::weak_ptr<Bridge> running=m.plugin;
            doc.versions[0]=doc.captureMix("First");
            CHECK(!doc.versions[0]->mix.front().fx.back().plugin);
            CHECK(m.plugin->set(0,.625f));
            history.push(doc,edit,"Change volume");
            doc.master.volume=-3.f;
            history.push(doc,edit,"Remove VST");
            doc.master.fx.pop_back();
            auto park=history.unloadRemoved(doc);
            CHECK(bool(park)&&park()==0);
            CHECK(running.expired()&&history.needsReload(false));
            auto connect=[&](Slot& fx){
                CHECK(fx.state);
                fx.plugin=Bridge::create(dir,fx.info,48000,*fx.state);
            };
            CHECK(history.undo(doc,edit,connect)=="Remove VST");
            CHECK(!history.needsReload(false));
            CHECK(std::abs(doc.master.fx.back().plugin->parameters(0).front().value-.625f)<.00001f);
            CHECK(history.undo(doc,edit)=="Change volume"&&doc.master.volume==0);
            CHECK(doc.master.fx.back().plugin);
            CHECK(history.redo(doc,edit)=="Change volume"&&doc.master.volume==-3.f);
            CHECK(history.redo(doc,edit)=="Remove VST");
            auto release=history.unloadRemoved(doc);CHECK(bool(release)&&release()==0);
            Paths dirs{dir,temp.dir,{},temp.dir};
            auto render=analyze(*plan.mix,dirs);
            CHECK(std::abs(render.wet.samplePeak-toDb(.1875f))<.001f);
            std::cout<<"Frozen background render after removing the live plug-in OK"<<std::endl;
            Project branches=*plan.mix;
            auto& chain=branches.master.fx;
            Slot rack(Fx::Parallel);
            chain.front().parent=rack.id;chain.front().branch=1;
            chain.insert(chain.begin(),rack);
            CHECK(std::abs(analyze(branches,dirs).wet.samplePeak-toDb(.34375f))<.001f);
            chain[0].p[split::part(1)+split::Solo]=1;
            CHECK(std::abs(analyze(branches,dirs).wet.samplePeak-toDb(.1875f))<.001f);
            std::cout<<"Parallel clean signal and isolated plug-in branch OK"<<std::endl;
            Project macros=*plan.mix;
            auto& master=macros.master;
            auto& slot=master.fx[0];
            auto instance=Bridge::create(dir,slot.info,48000,*slot.state);
            auto parameter=instance->parameters(0).front();
            auto& mapping=master.mapMacro(0,slot.id,parameter.index,&parameter);
            mapping.low=20;mapping.high=70;
            master.macros.dials[0].value=50;
            CHECK(std::abs(analyze(macros,dirs).wet.samplePeak-toDb(.225f))<.001f);
            master.lane(Target::Macro,0,0,true)->set(0,100);
            CHECK(std::abs(analyze(macros,dirs).wet.samplePeak-toDb(.35f))<.001f);
            auto& shape=master.macros.modulators.emplace_back();
            shape.wave=ModWave::Shape;shape.curve.points={{0,.3f},{1,.3f}};
            shape.connect(firstMacroTarget);
            CHECK(std::abs(analyze(macros,dirs).wet.samplePeak-toDb(.175f))<.001f);
            master.lanes.clear();
            CHECK(std::abs(analyze(macros,dirs).wet.samplePeak-toDb(.175f))<.001f);
            auto* lane=master.lane(Target::Parameter,slot.id,parameter.index,true);
            lane->pluginId=parameter.id;lane->pluginName="Gain";lane->set(0,.1f);
            CHECK(std::abs(analyze(macros,dirs).wet.samplePeak-toDb(.05f))<.001f);
            std::cout<<"Mapped VST macros, modulation, automation and override OK"<<std::endl;
            Preferences prefs;prefs.plugins={info};
            auto file=temp.dir/"VST session.mlab";
            saveProject(doc,file);
            auto copy=loadProject(file,dirs,prefs);auto& current=copy.project;
            CHECK(current.versions[0]&&current.recallMix(*current.versions[0])==3);
            vector<string> messages;
            reconnect(current.master.fx,48000,dirs,prefs,messages);
            CHECK(messages.empty()&&current.master.fx.back().plugin);
            CHECK(std::abs(current.master.fx.back().plugin->parameters(0).front().value-.375f)<.00001f);
            std::cout<<"Release, undo and saved plug-in mix snapshot OK"<<std::endl;
        }
        {
            Project keys;keys.master.fx.clear();keys.rate=48000;keys.bpm=120.125;
            auto& t=keys.addTrack("Arp");
            t.fx={Fx::Arp,Fx::Plugin};
            auto& arpSlot=t.fx[0];arpSlot.p[arp::Rate]=13;arpSlot.p[arp::Gate]=2;
            auto& plugin=t.fx[1];plugin.info=info;plugin.info.instrument=true;
            plugin.plugin=Bridge::create(dir,info,48000);t.activate(Instrument::External,plugin.id);
            Monitor monitor;monitor.armed=t.id;monitor.audition=true;
            AudioBlock result;MidiBuffer input;
            MixGraph first(keys,monitor,false);
            input.add(29,144,63,100);
            first.render(0,256,result,&input);
            CHECK(result.ok);
            for(int j=0;j<256;++j)CHECK(result.master[j].l==((j>=29&&j<89)?.125f:0));
            arpSlot.p[arp::Gate]=100;
            MixGraph held(keys,monitor,false,&first);
            input.count=0;input.add(3,128,63,0);input.add(4,144,69,100);
            held.render(256,256,result,&input);
            CHECK(result.ok&&result.master[255].l==.125f);
            arpSlot.enabled=false;
            MixGraph clean(keys,monitor,false,&held);
            clean.render(512,256,result,nullptr);
            CHECK(result.ok&&result.master[0].l==0&&result.master[255].l==0);
            std::cout<<"Timed VST instrument gate and panic on MIDI rack bypass OK"<<std::endl;
        }
        auto fx=Bridge::create(dir,info,48000);
        CHECK(fx->healthy());CHECK(fx->latency()==0);CHECK(fx->parameterCount()==1);
        CHECK(fx->openEditor());CHECK(fx->editorOpen());
        EditorMove move{};
        CHECK(fx->editorMove(move)&&move.phase==EditPhase::Begin&&move.index==0&&move.held);
        CHECK(move.id==(info.kind==Kind::Vst3?33u:0u)&&str(move.name)=="Gain");
        CHECK(fx->editorMove(move)&&move.phase==EditPhase::Value&&move.before==.5f&&move.value==.625f);
        CHECK(fx->editorMove(move)&&move.phase==EditPhase::Value&&move.before==.625f&&move.value==.75f);
        CHECK(fx->editorMove(move)&&move.phase==EditPhase::End&&!move.held);
        CHECK(!fx->editorMove(move)&&!fx->lostEdits());
        CHECK(fx->set(0,.375f));
        CHECK(!fx->editorMove(move));
        CHECK(fx->closeEditor());
        std::cout<<"Native editor begin/move/end, parameter identity and host echo suppression OK"<<std::endl;
        {
            Project project;auto& slot=project.master.fx.emplace_back(Fx::Plugin);
            slot.info=info;slot.plugin=fx;
            auto id=slot.id;Edit edit;History history;
            auto p=fx->parameters(0).front();
            history.push(project,edit,"Editor gesture");
            history.parameter(id,p.id,p.index,p.value);
            CHECK(fx->set(0,.875f));history.parameter(id,p.id,p.index,.75f);
            CHECK(history.undo(project,edit)=="Editor gesture");
            CHECK(fx->parameters(0).front().value==.375f);
            CHECK(history.redo(project,edit)=="Editor gesture"&&fx->parameters(0).front().value==.875f);
            CHECK(history.undo(project,edit)=="Editor gesture");
            CHECK(fx->parameters(0).front().value==.375f);
            std::cout<<"Editor undo/redo by parameter identity OK"<<std::endl;
        }
        auto changedWhileStopped=fx->save();
        auto fromStop=Bridge::create(dir,info,48000,changedWhileStopped);
        Frame restored[64]{};restored[0]={.5f,-.5f};
        CHECK(fromStop->process(restored,64,0,120,{},true));
        CHECK(std::abs(restored[0].l-.1875f)<.00001f);
        CHECK(fx->set(0,.25f));
        auto params=fx->parameters(0);CHECK(params.size()==1&&str(params[0].name)=="Gain");
        CHECK(std::abs(params[0].value-.25f)<.00001f);
        Frame samples[128]{};samples[0]={.5f,-.5f};
        MidiBuffer notes;
        CHECK(fx->process(samples,128,0,130.,notes,false));
        CHECK(samples[0].l==.125f&&samples[0].r==-.125f);
        auto preset=fx->save();CHECK(!preset.empty());
        CHECK(fx->set(0,.75f));
        samples[0]={1,1};CHECK(fx->process(samples,128,128,130.,notes,false));
        CHECK(samples[0].l==.75f);
        CHECK(fx->restore(preset));CHECK(fx->prepare(44100,true));
        notes.add(0,144,60,90);samples[0]={.5f,-.5f};
        CHECK(fx->process(samples,128,256,130.,notes,true));
        CHECK(samples[0].l==.25f&&samples[0].r==0);
        notes.count=0;
        CHECK(fx->hasSidechain());
        Frame side[128]{};side[0]={.25f,.125f};
        std::array<Change,1> changes={Change{params[0].id,.625f,.625f}};
        samples[0]={1.f,-1.f};CHECK(fx->process(samples,128,384,130.,notes,true,changes,side));
        CHECK(samples[0].l==.875f&&samples[0].r==-.5f);
        samples[0]={1.f,-1.f};CHECK(fx->process(samples,128,512,130.,notes,true));
        CHECK(samples[0].l==.625f&&samples[0].r==-.625f);
        std::cout<<"Aux bus and parameter automation OK"<<std::endl;
        changes[0].count=3;
        changes[0].knots[0]={17,.375f};
        changes[0].knots[1]={55,.875f};
        changes[0].knots[2]={85,.625f};
        std::fill_n(samples,128,Frame{1,1});
        CHECK(fx->process(samples,128,640,130.,notes,true,changes));
        for(int i=0;i<128;++i)CHECK(samples[i].l==(i<17?.625f:i<55?.375f:i<85?.875f:.625f));
        std::cout<<"Exact parameter steps on samples 17, 55 and 85 OK"<<std::endl;
        samples[0]={};
        CHECK(fx->process(samples,128,44100*5,119.875,{},true,{},nullptr,{{7,8},3.5,14,1}));
        CHECK(samples[0].l==.875f);
        std::cout<<"7/8, bar position, recording flag and cycle boundaries OK"<<std::endl;
        auto map=Timebase::build({{0,120},{6,135,{7,8},true},{12,225}});
        BlockContext cx{44100,4*44100,120,notes};cx.timing=&map;cx.refresh();
        CHECK(cx.bpm==180&&cx.clock.slope==45&&cx.clock.ppq==8.625&&cx.clock.barStart==6);
        std::fill_n(samples,128,Frame{});
        CHECK(fx->process(samples,128,cx.frame,cx.bpm,{},true,changes,nullptr,cx.clock));
        CHECK(samples[0].l==.9375f);
        if(info.kind==Kind::Vst2)CHECK(samples[55].l==.9375f&&samples[85].l==.9375f);
        map=Timebase::build({{0,120},{6,135,{7,8},true},{8.625,180,{0,0},true},{12,225}});
        Bus channel;auto& m=channel.fx.emplace_back(Fx::Plugin);m.plugin=fx;m.info=info;
        Rack rack;rack.build(channel,44100);
        std::fill_n(samples,128,Frame{});
        cx.frame=4*44100-57;
        CHECK(rack.process(channel,samples,cx));
        CHECK(samples[57].l==.9375f);
        std::cout<<"Variable tempo, PPQ and partial bar change at sample 57 through the bridge OK"<<std::endl;
        if(info.kind==Kind::Vst3){
            int64_t midiFrame=640;
            auto checkEvent=[&](uint8_t status,uint8_t key,uint8_t value,float expected){
                notes.count=0;notes.add(0,status,key,value);samples[0]={1,1};
                CHECK(fx->process(samples,128,midiFrame,130.,notes,true));midiFrame+=128;
                if(std::abs(samples[0].l-expected)>.00001f)std::cerr<<"status "<<int(status)<<" received "<<samples[0].l<<" expected "<<expected<<std::endl;
                CHECK(std::abs(samples[0].l-expected)<.00001f);
            };
            checkEvent(176,7,48,48/127.f);
            checkEvent(208,74,0,74/127.f);
            checkEvent(224,32,60,(60*128+32)/16383.f);
            checkEvent(160,63,64,(60*128+32)/16383.f+.125f);
            std::cout<<"Mapped VST3 CC / pressure / pitch bend OK"<<std::endl;
            notes.count=0;
        }
        {
            constexpr auto flag=MidiEvent::Member;
            constexpr auto reset=MidiEvent::Initial|flag;
            notes.count=0;
            notes.add(5,225,0,80,reset);notes.add(5,177,74,64,reset);notes.add(5,209,96,0,reset);
            notes.add(5,145,69,104,flag);notes.add(12,146,69,107,flag);
            notes.add(55,209,127,0,flag);notes.add(71,226,0,56,flag);
            notes.add(99,129,69,72,flag);notes.add(111,130,69,65,flag);
            samples[0]={};
            CHECK(fx->process(samples,128,100000,120.375,notes,true));
            if(samples[0].l!=.8125f)std::cerr<<"Note expression fixture returned "<<samples[0].l<<std::endl;
            CHECK(samples[0].l==.8125f);
            notes.count=0;
            std::cout<<"MPE independent voices, release, slide, pressure and bend OK"<<std::endl;
        }
        auto start=now();
        for(int i=0;i<1024;++i)CHECK(fx->process(samples,128,i*128,120.,notes,false));
        std::cout<<"Audio, MIDI, UI, state, offline OK. Mean IPC "<<(now()-start)*1.e6/1024<<" us"<<std::endl;
        CHECK(fx->set(0,0));
        CHECK(!fx->process(samples,128,1000,120.,notes,false));
        CHECK(!fx->healthy());std::cout<<"Child crash survived\n";
    }
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
