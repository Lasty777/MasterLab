#include "check.hpp"
#include "storage.hpp"
#include "audio/editing.hpp"
#include "audio/midi_port.hpp"
#include "audio/capture.hpp"
#include <iostream>

using namespace ml;
int main()try {
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    MidiCapture journal;
    for(int i=0;i<8;++i){
        journal.begin(7,55,80+i,1+i*.6,0,false);
        journal.begin(7,59,90+i,1+i*.6+.02,0,false);
        journal.end(55,1.3+i*.6);journal.end(59,1.45+i*.6);
    }
    CHECK(journal.size()==16&&journal.estimatedTempo(120)==100);
    auto capture=journal.clip(6,3,100);
    CHECK(capture.start==3&&capture.notes.size()==16&&capture.notes[14].velocity==87);
    CHECK(std::abs(capture.notes[10].beat-5)<.00001&&std::abs(capture.notes[0].length-.5)<.00001);
    journal.begin(7,63,99,10,3.2,true);
    journal.begin(7,63,98,10.4,3.6,true);journal.releaseAll(10.5);
    capture=journal.clip(11,20,120);
    CHECK(journal.size()==2&&capture.start==2&&std::abs(capture.notes[0].beat-2.4)<.00001);
    CHECK(std::abs(capture.notes[0].length-.8)<.00001&&std::abs(capture.notes[1].length-.2)<.00001);
    journal.begin(8,40,120,12,0,true);
    CHECK(journal.size()==1&&journal.track()==8&&!journal.available(313));
    journal.clear();CHECK(!journal.available(0));
    MidiDecoder decoder;
    MidiBuffer midiRaw;
    for(uint8_t b:{0x90,60,101,63,0xf8,40,0xb0,64,127,7,82,0xf0,4,0xf7,0x80,60,0})
        decoder.feed(b,[&](auto s,auto a,auto b){midiRaw.add(0,s,a,b);});
    CHECK(midiRaw.count==5&&midiRaw.events[1].key==63&&midiRaw.events[1].value==40&&midiRaw.events[3].status==0xb0&&midiRaw.events[4].status==0x80);
    MidiPort input;CHECK(!input.active()&&!input.ready());
    Preferences first;first.read(dirs);CHECK(first.english&&english);
    saveText(dirs.data/"settings.json",R"({"english":false,"theme":3})");
    Preferences migrated;migrated.read(dirs);CHECK(migrated.english&&english&&migrated.theme==3);
    migrated.english=false;migrated.save(dirs);
    Preferences russian;russian.read(dirs);CHECK(!russian.english&&!english&&russian.theme==3);
    Preferences prefs;CHECK(prefs.startupView==0);prefs.startupView=2;prefs.navigator=0;prefs.english=true;prefs.theme=2;prefs.midiInput="MIDI Test";prefs.midiChannel=9;prefs.save(dirs);
    Preferences check;check.read(dirs);CHECK(check.startupView==2&&!check.navigator);CHECK(check.english&&check.theme==2&&check.midiInput==prefs.midiInput&&check.midiChannel==9);
    Project p;
    vector<Frame> tone(48000*3);
    for(size_t i=0;i<tone.size();++i)tone[i]={float(.15*std::sin(2*pi*400*i/48000)),float(.15*std::sin(2*pi*300*i/48000))};
    const auto source=temp.dir/path("Первая дорожка.wav");
    Writer w(source,{Format::Float32,48000,false});w.write(tone);w.finish();
    auto src=Source::read(source,dirs.cache);
    auto& t=p.addTrack("A");t.clips.push_back(Clip::audio(src));t.clips[0].scene=0;
    p.master.fx.clear();
    auto raw=analyze(p,dirs);
    CHECK(raw.wet.valid());
    CHECK(raw.wet.samples==tone.size());
    CHECK(raw.wet.integrated<-15&&raw.wet.integrated>-19);
    p.master.fx={Fx::Limiter};
    vector<Frame> rendered;
    auto scan=analyze(p,dirs,{},{},[&](auto x){rendered.insert(rendered.end(),x.begin(),x.end());});
    CHECK(rendered.size()==tone.size());
    for(size_t i=0;i<tone.size();++i)CHECK((rendered[i]-tone[i]).peak()<.000001);
    p.target=-12;
    autoMaster(p,scan);
    auto a=analyze(p,dirs);
    CHECK(std::abs(a.wet.integrated-p.target)<.1f);
    RenderOptions opt;opt.normalize=true;opt.format=1;opt.verify=true;opt.report=true;
    opt.rate=44100;
    auto result=exportMix(p,dirs,temp.dir/"master.wav",opt);
    std::cout<<"Normalization and SRC "<<result.summary()<<std::endl;
    CHECK(result.verified&&std::abs(result.wet.integrated-p.target)<.13&&result.wet.samples==44100*3);
    CHECK(result.wet.truePeak<=p.ceiling+.04);
    CHECK(fs::is_regular_file(temp.dir/"master.wav.txt"));
    bool protectedFile=false;
    try{exportMix(p,dirs,source,opt);}catch(...){protectedFile=true;}
    CHECK(protectedFile);
    CHECK(std::abs(analyze(p,dirs,{.5,1.5,0}).wet.seconds-1)<1e-8);
    auto id=t.id;
    auto* l=t.lane(Target::Volume,0,0,true);l->set(0,-12);l->set(1,0);
    t.sends[0].amount=.2f;t.fx={Fx::Filter,Fx::Stereo};
    auto& mt=p.addTrack("Notes");
    mt.clips.push_back(Clip::pattern(0,4,120));mt.clips[0].notes.push_back({1,.25,60,95});
    p.markers.push_back({1.1,"Part 2"});
    p.ref().src=src;p.ref().file=source;
    p.versions[2]=p.captureMix("Ночной мастер");
    CHECK(p.versions[2]->mix.size()==5);
    saveProject(p,temp.dir/"session.mlab");
    auto load=loadProject(temp.dir/"session.mlab",dirs,prefs);
    CHECK(load.warnings.empty()&&load.project.tracks.size()==2);
    CHECK(load.project.tracks[0].clips[0].src==load.project.ref().src);
    CHECK(load.project.tracks[1].clips[0].notes[0].velocity==95);
    CHECK(load.project.track(id)->lanes[0].at(.5,0)==-6);
    CHECK(load.project.master.fx[0].p[0]==p.master.fx[0].p[0]);
    {
        auto updated=load.project;
        auto& snapshot=updated.versions[2];
        CHECK(snapshot&&snapshot->name=="Ночной мастер");
        updated.tracks[0].name="New label";updated.tracks[0].volume=-6;updated.master.fx.clear();
        updated.tracks[0].clips[0].gain=-2;
        updated.tracks[0].lanes.clear();updated.addTrack("Extra");
        CHECK(updated.recallMix(*snapshot,true)==1);
        CHECK(updated.tracks[0].volume==-6&&updated.master.fx.size()==1);
        CHECK(updated.recallMix(*snapshot)==5&&updated.tracks.size()==3);
        CHECK(updated.tracks.front().volume==0&&updated.tracks[0].name=="New label");
        CHECK(updated.tracks[0].clips[0].gain==-2&&updated.tracks[0].lanes.size()==1);
    }
    auto packed=temp.dir/"Backup"/"Portable.mlab";
    collectProject(p,packed);
    auto copy=loadProject(packed,dirs,prefs);
    CHECK(copy.warnings.empty()&&copy.project.ref().file.parent_path()==packed.parent_path()/"Media");
    CHECK(copy.project.ref().src->count==src->count);
    savePreset(p.master.fx,temp.dir/"chain.mlp");
    CHECK(loadPreset(temp.dir/"chain.mlp",dirs,prefs).size()==1);
    auto a1=analyze(p,dirs);auto a2=analyze(copy.project,dirs);
    CHECK(std::abs(a1.wet.integrated-a2.wet.integrated)<.01f);
    if(fs::is_regular_file(dirs.binary/
#ifdef _WIN32
            "ffmpeg.exe"
#else
            "ffmpeg"
#endif
    )){
        Project test;test.master.fx.clear();test.rate=48000;
        vector<Frame> sweep(52800);
        for(size_t i=1024;i<48500;i++){
            double t=double(i)/48000;
            sweep[i]={float(.2*std::sin(2*pi*(231*t+1852*t*t))),float(.17*std::cos(2*pi*(190*t+2102*t*t)))};
        }
        auto audio=Source::fromPCM(std::move(sweep),test.rate);
        test.addTrack("Sweep").clips.push_back(Clip::audio(audio));
        for(auto format:auditionFormats){
            auto pair=compareCodec(test,dirs,{0,1.1},format);
            std::cout<<formats[format].name<<" delay="<<pair.delay<<" correlation="<<pair.similarity<<" residual="<<pair.deltaDb<<std::endl;
            CHECK(pair.similarity>.985f&&pair.deltaDb<-32&&pair.sizeMB>0);
            Project check=test;check.ref().src=pair.decoded;check.ref().offset=double(pair.delay)/check.rate;
            Monitor listen;listen.mode=Monitor::Mode::CodecDiff;listen.gainDb=0;
            MixGraph testGraph(check,listen,false);
            AudioBlock audioOut;
            testGraph.render(4800,256,audioOut);
            for(int i=0;i<256;i++){
                Frame diff=(*audio)[4800+i]-(*pair.decoded)[4800+pair.delay+i];
                CHECK((diff-audioOut.listen[i]).peak()<.00001f);
            }
        }
        Monitor on;on.gainDb=0;Monitor muted=on;muted.mute=true;
        MixGraph before(test,on,false),after(test,muted,false,&before);
        AudioBlock audioOut;
        before.render(4096,256,audioOut);after.render(4352,256,audioOut);
        CHECK((audioOut.listen[0]-(*audio)[4352]).peak()<.001f&&audioOut.listen[247].peak()==0);
    }
    auto frozen=freezeTrack(p,id,dirs,temp.dir);CHECK(Source::read(frozen,temp.dir)->count==4*48000);
    auto split=exportTracks(p,dirs,temp.dir/"Stems",{});
    CHECK(split.count==2&&split.errors.empty());
    auto batch=batchMaster({source,source},p,dirs,temp.dir/"Batch",{});
    CHECK(batch.count==2&&batch.errors.empty());
    auto reduced=p;reduced.tracks.resize(1);reduced.tracks[0].fx.clear();reduced.tracks[0].sends[0].amount=0;
    reduced.tracks[0].lanes.clear();reduced.master.fx.clear();
    Monitor monitor;monitor.session.push_back({id,reduced.tracks[0].clips[0].id,0,false});
    MixGraph live(reduced,monitor,false);
    AudioBlock block;
    live.render(3*48000,512,block);
    CHECK((block.master[122]-tone[122]).peak()<.00001);
    {
        Project scenes=reduced;
        auto& t=scenes.tracks.front();
        auto second=t.clips[0];
        second.id=newId();second.start=12;second.gain=-6;second.scene=1;second.sessionOnly=true;
        t.clips.push_back(second);
        CHECK(scenes.duration()==3);
        saveProject(scenes,temp.dir/"scenes.mlab");
        auto again=loadProject(temp.dir/"scenes.mlab",dirs,prefs);
        CHECK(again.project.duration()==3&&again.project.track(id)->clips[1].sessionOnly);
        Monitor session=monitor;
        session.session[0].until=3.0+256./48000;
        session.session.push_back({id,second.id,session.session[0].until,false});
        MixGraph switcher(scenes,session,false);
        switcher.render(144000,512,block);
        for(int i=0;i<256;++i) {
            CHECK((block.master[i]-tone[i]).peak()<.00001);
            CHECK((block.master[i+256]-tone[i]*toGain(-6)).peak()<.00001);
        }
        session.audition=true;
        MixGraph preview(scenes,session,false);
        preview.render(0,512,block);
        for(int i=0;i<512;++i)CHECK(block.master[i].peak()==0);
    }
    monitor.mode=Monitor::Mode::Diff;
    MixGraph diff(reduced,monitor,false);
    diff.render(0,512,block);
    CHECK(block.listen[80].peak()==0);
    writeMidi(p,temp.dir/"test.mid");
    auto notes=readMidi(temp.dir/"test.mid",0);
    CHECK(notes.tracks.size()==1);
    CHECK(notes.bpm==120);
    CHECK(notes.tracks[0].clips[0].notes.front().beat==1.);
    auto warped=bakeStretch(p.tracks[0].clips[0],dirs,temp.dir,2.4,0,false);
    CHECK(std::abs(warped.duration-2.4)<.0001);
    int zero=0;
    for(int i=4800;i<100800;++i)if((*warped.src)[i].l>0&&(*warped.src)[i-1].l<=0)++zero;
    std::cout<<"Warped tone "<<double(zero)/2<<" Hz, expected 400"<<std::endl;
    CHECK(std::abs(zero-800)<10);
    auto start=now();auto count=1000;
    Project stress;stress.master.fx=masterPreset(4);
    for(int i=0;i<12;++i){
        auto& ch=stress.addTrack("track");
        ch.volume=-25;ch.clips.push_back(Clip::audio(src));ch.fx={Fx::Comp,Fx::Filter};
    }
    MixGraph perf(stress,{},false);
    for(int i=0;i<count;++i)perf.render((i*512)%120000,512,block);
    std::cout<<"12 tracks x 2 effects + master: "<<(count*512/48000.)/(now()-start)<<"x real time"<<std::endl;
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER,"dummy");
    CHECK(SDL_Init(SDL_INIT_AUDIO));
    {
        Transport tr;
        tr.publish(reduced,{});tr.play(0);
        SDL_Delay(200);
        CHECK(tr.playing());CHECK(tr.position()>0&&tr.error().empty());
        tr.seek(1.35);SDL_Delay(130);CHECK(tr.position()>=1.35);
        VisualBlock visual;CHECK(tr.pop(visual));CHECK(visual.levels.left>.1f);
        tr.stop();CHECK(!tr.playing());
        while(tr.pop(visual)){}
        Project cycle;
        cycle.master.fx={Fx::Limiter};cycle.loop=true;cycle.loopStart=.015;cycle.loopEnd=.035;
        auto flat=Source::fromPCM(vector<Frame>(12000,{.1f,.1f}),48000,"loop.wav");
        cycle.addTrack("Continuity").clips.push_back(Clip::audio(flat));
        MixGraph round(cycle,{},false);
        int lag=round.latency();CHECK(lag>0);
        tr.publish(cycle,{});tr.play(cycle.loopStart);
        SDL_Delay(200);
        CHECK(tr.playing()&&tr.position()>=cycle.loopStart-.00001&&tr.position()<cycle.loopEnd);
        int continuous=0;
        while(tr.pop(visual))for(int j=0;j<visual.count;++j){
            if(continuous>lag+32)CHECK(visual.master[j].l>.09f);
            ++continuous;
        }
        CHECK(continuous>4*960);tr.stop();
        Recorder rec;rec.start(temp.dir/"dummy.wav",48000,{});
        SDL_Delay(250);auto path=rec.finish();CHECK(fs::file_size(path)>44);
    }
    SDL_Quit();
    std::cout<<"Studio workflow OK\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
