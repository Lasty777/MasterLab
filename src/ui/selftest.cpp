#include "studio.hpp"
#include "audio/field_scan.hpp"

namespace ml::ui {
// Run the production painter, hit testing, shortcuts and audio pipeline with a hidden window.
// No calls to the user's devices, file picker, project folder or preferences are needed.
int Studio::selfTest(Path video){
    string log="Renderer = "+string(SDL_GetRendererName(renderer))+"\n";
    auto file=screenshotDir/"ui-checks.txt";
    auto require=[&](bool ok,const char* name){
        if(!ok)throw Error(string("Failed check: ")+name);
        log+=string("OK  ")+name+"\n";
    };
    testingInput=true;
    auto& io=ImGui::GetIO();
    auto tick=[&]{
        SDL_PumpEvents();
        paint(1,1366,768);
        SDL_RenderPresent(renderer);
    };
    auto move=[&](float x,float y){io.AddMousePosEvent(x,y);tick();};
    auto button=[&](bool down,int index=0){io.AddMouseButtonEvent(index,down);tick();};
    auto click=[&](float x,float y,int index=0){move(x,y);button(true,index);button(false,index);};
    auto dragTo=[&](float x,float y,float end,float top){move(x,y);button(true);move(end,top);button(false);};
    auto send=[&](ImGuiKey code,bool state){io.AddKeyEvent(code,state);tick();};
    auto press=[&](ImGuiKey code,bool ctrl=false,bool shift=false){
        if(ctrl)send(ImGuiMod_Ctrl,true);
        if(shift)send(ImGuiMod_Shift,true);
        send(code,true);send(code,false);
        if(shift)send(ImGuiMod_Shift,false);
        if(ctrl)send(ImGuiMod_Ctrl,false);
    };
    auto waitAudio=[&](auto ready){
        const auto limit=now()+2.5;
        while(!ready()&&now()<limit){SDL_Delay(12);tick();}
    };
    auto settle=[&]{
        double until=now()+25;
        do{tick();if(now()>until)throw Error("Task took too long");}while(busy()||!actions.empty());
    };
    try{
        move(-100,-100);tick();
        if(SDL_getenv("MASTERLAB_TEST_EDITOR")){
            SDL_SetEnvironmentVariable(SDL_GetEnvironment(),"MASTERLAB_TEST_HIDDEN","1",true);
#ifdef _WIN32
            const char* legacy="fixture2.dll";
#elif __APPLE__
            const char* legacy="fixture2.vst";
#else
            const char* legacy="fixture2.so";
#endif
            newDocument();testProject();tick();
            prefs.plugins.clear();prefs.pluginCache={};prefs.folders.clear();
            scan({paths.binary/legacy,paths.binary/"fixture3.vst3"},true);settle();
            require(modal==Window::Settings&&settingsPage==2&&prefs.plugins.size()==2&&pluginDesk.opened==2,"Inspect only the two supplied VST fixtures");
            scan({},false);settle();
            require(prefs.plugins.size()==2&&pluginDesk.opened==0&&pluginDesk.reused==2,"Fast scan does not launch unchanged plugins");
            click(664,181);require(pluginDesk.page==1,"Open plug-in scan log");
            auto blockedFile=prefs.pluginCache.records.begin()->first;
            click(1049,273);
            require(prefs.pluginCache.disabled(blockedFile)&&prefs.plugins.size()==1,"Exclude one test module");
            click(1049,273);settle();
            require(!prefs.pluginCache.disabled(blockedFile)&&prefs.plugins.size()==2,"Re-enable and inspect one test module");
            press(ImGuiKey_Escape);
            effectsPage=1;effectCategory=0;show(Window::Effects);tick();
            starPlugin(prefs.plugins[0]);tick();
            require(prefs.pluginCache.favorite(prefs.plugins.front()),"Remember a plug-in favorite");
            press(ImGuiKey_Escape);
            for(auto name:{legacy,"fixture3.vst3"}){
                newDocument();testProject();tick();
                auto available=plug::Bridge::inspect(paths.binary,paths.binary/name);
                require(available.size()==1,"Probe fixture editor");
                auto& slot=doc.master.fx.emplace_back(Fx::Plugin);
                slot.info=available.front();slot.plugin=plug::Bridge::create(paths.binary,slot.info,doc.rate);
                auto id=slot.id;
                auto host=slot.plugin;
                setWriteMode(WriteMode::Touch);
                play();SDL_Delay(55);tick();
                require(host->openEditor(),"Open the hidden fixture editor");
                tick();SDL_Delay(35);tick();
                auto* lane=doc.master.lane(Target::Parameter,id,0);
                require(lane&&lane->enabled&&lane->pluginName=="Gain"&&lane->pluginId==(slot.info.kind==plug::Kind::Vst3?33u:0u),
                        "Native editor automation by stable parameter ID");
                require(writer.active.empty()&&lane->points.size()>=3&&
                        std::any_of(lane->points.begin(),lane->points.end(),[](auto& p){return p.value==.75f;})&&
                        lane->points.back().value==.5f,
                        "Native editor Touch release");
                require(host->closeEditor(),"Close fixture editor");
                pause();press(ImGuiKey_Z,true);
                require(!doc.master.lane(Target::Parameter,id,0)&&std::abs(host->parameters(0).front().value-.5f)<.00001f,
                        "Undo native gesture restores controller and curve");
                press(ImGuiKey_Z,true,true);
                require(doc.master.lane(Target::Parameter,id,0)!=nullptr,"Redo native VST envelope");
                stop();setWriteMode(WriteMode::Read);
                focusBus(0);focusFx(id);tabId=Tab::Devices;tick();
                require(effect()&&effect()->id==id,"Select the VST instance for preset comparison");
                searchPlugin();settle();tick();
                require(modal==Window::VstParameters&&plugSearch.visible.size()==1,"Search VST parameters");
                std::snprintf(plugSearch.input,sizeof plugSearch.input,"gain");tick();
                require(plugSearch.visible.size()==1&&plug::str(plugSearch.rows[0].name)=="Gain","Find plugin parameter by name");
                plugSearch.filter=1;plugSearch.dirty=true;tick();
                require(plugSearch.visible.size()==1,"Recall last touched editor parameter");
                press(ImGuiKey_Enter);tick();
                require(modal==Window::None&&plugSearch.current==0,"Jump from search to the corresponding host control");
                doc.master.lane(Target::Parameter,id,0)->enabled=false;
                require(host->set(0,.375f),"Prepare A");
                swapPlugin(0);settle();require(comparePlugin.id==id&&comparePlugin.a,"Capture plugin A");
                require(host->set(0,.8125f),"Prepare B");
                swapPlugin(1);settle();require(comparePlugin.a&&comparePlugin.b,"Capture plugin B");
                auto value=[&]{return findSlot(doc.master.fx,id)->plugin->parameters(0).at(0).value;};
                swapPlugin(2);settle();
                require(std::abs(value()-.375f)<.00001f,"Restore A to a new plug-in instance");
                press(ImGuiKey_Z,true);settle();
                require(std::abs(value()-.8125f)<.00001f,"Undo a plug-in preset without dropping the device");
                press(ImGuiKey_Z,true,true);settle();
                require(std::abs(value()-.375f)<.00001f,"Redo a preset change");
                focusBus(0);focusFx(id);tick();
                swapPlugin(3);settle();require(std::abs(value()-.8125f)<.00001f,"Recall B after undo and redo");
                auto* active=findSlot(doc.master.fx,id);auto oldHost=active->plugin;
                reloadPlugin(doc.master.id,id);settle();
                require(findSlot(doc.master.fx,id)->plugin!=oldHost&&std::abs(value()-.8125f)<.00001f,"Reload the saved plug-in state");
            }
            log+="Native VST gestures passed.\n";
            saveText(file,log);return 0;
        }
        if(auto* value=SDL_getenv("MASTERLAB_CHECK_CONTROL")){
            int repeats=clamp(std::atoi(value),1,15);
            for(int i=0;i<repeats;++i){
                newDocument();testProject();tick();
                press(ImGuiKey_Y,true,true);
                click(327,315);
                verifyControl(tick,log);
                press(ImGuiKey_Escape);
                log+=fmt("Control session %d OK\n",i+1);
                saveText(file,log);
            }
            return 0;
        }
#if SDL_VERSION_ATLEAST(3,4,0)
        if(SDL_getenv("MASTERLAB_BENCH_RENDER")){
            testProject();tick();tick();
            for(int i=0;i<5;++i){
                if(i==4){
                    for(auto& t:doc.tracks)if(!t.clips.empty()&&t.clips.front().src){
                        Clip ref=t.clips.front();t.clips.clear();
                        ref.duration=.26;
                        for(int k=0;k<88;++k){
                            ref.id=newId();ref.start=k*.28;
                            t.clips.push_back(ref);
                        }
                    }
                    span=25;viewStart=0;
                }
                tabId=i==1?Tab::Spectrogram:i==2?Tab::Mixer:Tab::Devices;
                tick();tick();
                auto* draw=ImGui::GetDrawData();
                int calls=0;
                for(auto* list:draw->CmdLists)calls+=list->CmdBuffer.Size;
                auto drawAgain=[&]{
                    SDL_SetRenderDrawColor(renderer,12,15,20,255);SDL_RenderClear(renderer);
                    backend.render(draw,1366,768,1,spectrumTexture);
                };
                auto frame=[&](auto mode){
                    SDL_SetRenderTextureAddressMode(renderer,mode,mode);
                    drawAgain();
                    auto* image=SDL_RenderReadPixels(renderer,nullptr);
                    if(!image)throw Error(SDL_GetError());
                    vector<uint8_t> data;
                    for(int y=0;y<image->h;++y){
                        auto* row=static_cast<uint8_t*>(image->pixels)+image->pitch*y;
                        data.insert(data.end(),row,row+image->w*SDL_BYTESPERPIXEL(image->format));
                    }
                    SDL_DestroySurface(image);
                    return data;
                };
                auto previous=frame(SDL_TEXTURE_ADDRESS_AUTO);
                auto next=frame(SDL_TEXTURE_ADDRESS_CLAMP);
                require(!previous.empty()&&next==previous,"Unchanged pixels with fixed texture coordinates");
                std::array<std::array<double,64>,2> costs{};
                for(int sample=0;sample<64;++sample){
                    for(int pass=0;pass<2;++pass){
                        int which=pass^(sample%2);
                        auto mode=which?SDL_TEXTURE_ADDRESS_CLAMP:SDL_TEXTURE_ADDRESS_AUTO;
                        SDL_SetRenderTextureAddressMode(renderer,mode,mode);
                        auto t=now();
                        drawAgain();SDL_RenderPresent(renderer);
                        costs[which][sample]=(now()-t)*1.e3;
                    }
                }
                for(auto& times:costs)std::sort(times.begin(),times.end());
                log+=fmt("Scene %d, vertices %d, calls %d, original %.3f ms, fixed %.3f ms, p95 %.3f -> %.3f\n",
                    i,draw->TotalVtxCount,calls,costs[0][32],costs[1][32],costs[0][60],costs[1][60]);
                saveText(file,log);
                if(i==2){tabId=Tab::Devices;openImaging();tick();}
                if(i==3)close();
            }
            return 0;
        }
#endif
        if(SDL_getenv("MASTERLAB_BENCH_DENSE")){
            Project p;p.master.fx.clear();p.rate=48000;
            for(int j=0;j<4;++j){
                auto& t=p.addTrack("MIDI stress");t.instrument=Instrument::Drums;
                auto& c=t.clips.emplace_back(Clip::pattern(0,2000,p.bpm));c.muted=true;
                for(int i=0;i<25000;++i)c.notes.push_back({i/16.,.056,36+(i*3+j)%16,30+(i*7)%90});
            }
            setDocument(std::move(p));fit();laneH=54;
            edit.track=doc.tracks.front().id;edit.clip=doc.tracks[0].clips[0].id;
            baseKey=36;autoFit=false;zoomPiano=1;
            for(int k=0;k<4;++k){
                tabId=k==0?Tab::Devices:k==3?Tab::Steps:Tab::Piano;
                if(k>=2){span=12;zoomPiano=80;}
                tick();tick();
                std::array<double,10> costs{};
                for(auto& d:costs){auto t=now();tick();d=1000*(now()-t);}
                std::sort(costs.begin(),costs.end());
                log+=fmt("100k notes, %s median %.3f ms, max %.3f ms, %d vertices\n",
                    k==0?"Arrangement":k==1?"Piano":k==2?"Piano close":"Steps close",costs[5],costs[9],ImGui::GetDrawData()->TotalVtxCount);
                saveText(file,log);
                screenshot(fmt("dense%d",k));
            }
            click(224,515);
            require(current()->notes.size()==24999,"Remove first visible step among 25,000 notes");
            press(ImGuiKey_Z,true);
            require(current()->notes.size()==25000&&current()->notes[0].velocity==30,"Undo a step in a dense clip");
            move(224,515);io.AddMouseWheelEvent(0,1);tick();tick();
            require(current()->notes[0].velocity==35,"Edit velocity on the indexed page");
            press(ImGuiKey_Z,true);
            require(current()->notes[0].velocity==30,"Restore velocity from a shared snapshot");
            click(279,515);
            require(current()->notes.size()==25001&&current()->notes.back().key==36,"Add a step to a dense pattern");
            tick();stop();saveText(file,log);
            return 0;
        }
        require(!dirty&&doc.tracks.empty(),"Clean start");
        {
            press(ImGuiKey_Comma,true);tick();
            click(387,492);tick();
            require(modal==Window::Settings&&settingsPage==7&&!prefs.software&&prefs.adaptive,"Open graphics preferences");
            click(1000,401);tick();
            require(prefs.software,"Choose CPU rendering on the next launch");
            click(861,401);tick();
            require(!prefs.software,"Restore automatic graphics choice");
            click(1066,484);tick();require(!prefs.adaptive,"Disable adaptive frame cap");
            click(1066,484);tick();require(prefs.adaptive,"Enable adaptive frame cap");
            click(1066,523);tick();require(prefs.eco,"Select low power graphics");
            click(1066,523);tick();require(!prefs.eco,"Restore normal refresh");
            require(prefs.startupView==0,"Default startup is full screen");
            click(1019,564);tick();require(prefs.startupView==2,"Windowed startup option");
            click(899,564);tick();require(prefs.startupView==1,"Maximized startup option");
            click(769,564);tick();require(prefs.startupView==0,"Full screen startup option");
            click(355,187);press(ImGuiKey_Escape);tick();
            require(!dirty&&modal==Window::None,"Return from graphics without touching the project");
        }
        {
            auto meter=std::make_unique<HistoryMeter>();meter->reset(48000);
            HistoryMeter::Column values{};values.fill(-60);
            meter->pendingSamples=500;meter->updateImage(values);
            values.fill(-96);
            meter->pendingSamples=700;meter->updateImage(values);
            require(meter->index==1&&meter->waterfall[0][70]==-60,"Hold the strongest FFT frame per time cell");
            for(int i=0;i<2400;++i){meter->pendingSamples=300;meter->updateImage(values);}
            require(meter->written==480&&meter->index==121,"Spectrogram follows sample clock at irregular refresh rates");
            values.fill(-31);meter->pendingSamples=600;meter->updateImage(values);meter->pendingSamples=125;
            meter->setImageSpan(48);
            require(meter->written==120&&meter->tick==600*480&&meter->pendingSamples==125&&
                 meter->waterfall.back()[9]==-96&&meter->accumulating[9]==-31,"Widen time scale without losing partial FFT columns");
            meter->setImageSpan(6);
            require(meter->written==480&&!meter->tick&&meter->waterfall.back()[9]==-31&&meter->waterfall[478][9]==-96,
                    "Zoom back into the most recent spectral history");
            meter->setImageSpan(24);
            require(meter->written==120&&meter->waterfall.back()[9]==-31&&meter->waterfall[359][9]==-160,
                "Preserve peak levels and leave unmeasured time blank");
            testProject();tick();play();tick();
            waitAudio([&]{return meters.analyzer.filled();});
            for(int i=0;i<5;++i){SDL_Delay(18);tick();}
            pause();tick();move(652,567);send(ImGuiMod_Shift,true);tick();
            require(!peakCapture.labels.empty()&&peakCapture.labels.front().w>0,"Shift reveals the strongest equalizer peaks");
            auto target=peakCapture.labels.front();
            auto freq=peakCapture.values.front().hz;
            auto before=effect()->p;
            dragTo(target.cx(),target.cy(),target.cx()+2,target.cy()+28);
            send(ImGuiMod_Shift,false);
            require(std::abs(effect()->p[band*6]-freq)<.01f&&effect()->p[band*6+1]<0&&effect()->p[band*6+3]==0,
                "Transfer a labeled spectral peak into a bell cut");
            press(ImGuiKey_Z,true);
            require(effect()->p==before,"Undo a peak gesture in one step");
            tabId=Tab::Spectrogram;tick();
            play();tick();waitAudio([&]{return meters.written>13;});pause();tick();
            require(meters.written>13,"Live sonogram records audio time");
            move(793,608);io.AddMouseWheelEvent(0,1);tick();tick();
            require(heat.last-heat.first<.9f,"Zoom into the sonogram");
            click(1093,597,1);
            require(heat.pin>=0&&heat.pinHz>20&&meters.frozen,"Anchor the spectrogram cursor to a measured cell");
            move(1088,568);tick();
            click(1088,568,1);
            require(heat.pin==-1&&meters.frozen,"Clear a spectral comparison while retaining the frozen frame");
            newDocument();heat={};peakCapture={};tick();move(-100,-100);tick();
            if(SDL_getenv("MASTERLAB_TEST_HEAT")){
                saveText(file,log+"Spectral control tests passed.\n");return 0;
            }
        }
        {
            testProject();tick();
            send(ImGuiMod_Alt,true);press(ImGuiKey_I,true);send(ImGuiMod_Alt,false);tick();
            require(modal==Window::Imaging&&!dirty&&imaging.analysis.available()>0,"Stereo monitoring opens on existing measurement data");
            press(ImGuiKey_Space);tick();
            require(transport.playing()&&!imaging.hold,"Start playback inside stereo meter");
            waitAudio([&]{return imaging.serial>Spectrum::size;});
            press(ImGuiKey_H);tick();
            auto seen=imaging.serial;
            require(imaging.hold&&seen>Spectrum::size,"Hold the analyzer after receiving channel samples");
            SDL_Delay(35);tick();
            require(imaging.serial==seen&&transport.playing(),"Freezing the meter leaves audio running");
            press(ImGuiKey_H);tick();waitAudio([&]{return imaging.serial>seen;});
            require(imaging.serial>seen,"Resume stereo monitoring");
            imageRoute(doc.tracks[1].id);tick();waitAudio([&]{return imaging.serial>0;});
            require(imaging.source==doc.tracks[1].id&&imaging.serial>0,"Read a single pre-fader channel");
            press(ImGuiKey_Space);tick();press(ImGuiKey_Escape);
            require(!transport.playing()&&modal==Window::None&&!dirty,"Close stereo meter with project untouched");
            newDocument();tick();
            if(SDL_getenv("MASTERLAB_TEST_IMAGING")){
                saveText(file,log+"Stereo monitoring tests passed.\n");return 0;
            }
        }
        {
            testProject();tick();
            auto count=doc.master.fx.size();
            auto before=doc.master.fx.at(1).p;
            press(ImGuiKey_F6);settle();tick();
            require(modal==Window::Report&&report.field&&!report.field->peaks.empty(),"Analyze master stereo and frequency peaks");
            click(715,167);tick();
            require(qc.page==3,"Open integrated spectral report");
            click(884,338);tick();
            auto p=report.field->peaks[0];
            require(qc.fieldPeak==0&&std::abs(qc.focus-p.seconds)<1.e-6,"Locate a detected peak by its strongest frame");
            press(ImGuiKey_Space);tick();
            require(cuePlay,"Listen at the detected frequency peak");
            click(1057,586);tick();
            auto* slot=effect();
            require(!cuePlay&&modal==Window::None&&slot&&slot->type==Fx::Eq&&doc.master.fx.size()==count+1&&
                doc.master.fx.at(1).p==before&&doc.master.fx.back().type==Fx::Limiter&&slot->p[1]==-2&&
                std::abs(slot->p[0]-p.hz)<.05,"Place a new correction before the limiter without overwriting existing bands");
            press(ImGuiKey_Z,true);tick();
            require(doc.master.fx.size()==count&&doc.master.fx.at(1).p==before,"Undo report-based correction");
            newDocument();tick();move(-100,-100);tick();
            if(SDL_getenv("MASTERLAB_TEST_FIELD")){
                saveText(file,log+"Field report tests passed.\n");return 0;
            }
        }
        {
            testProject();tick();auto& memory=transport.replay();
            require(!memory.armed(),"Audio history is opt-in");
            auto openHistory=[&]{
                send(ImGuiMod_Alt,true);press(ImGuiKey_C,true);send(ImGuiMod_Alt,false);settle();tick();
            };
            openHistory();
            require(modal==Window::Replay&&!memory.armed(),"Open recent audio without enabling the buffer");
            click(490,258);click(478,306);
            click(1046,639);tick();
            require(memory.armed()&&memory.preMaster()&&memory.seconds()==15&&modal==Window::None,"Enable a short pre-master history");
            seek(.72);play();tick();
            waitAudio([&]{return memory.framesReady()>doc.rate*.35;});
            require(memory.framesReady()>doc.rate*.35,"Capture project output in memory during playback");
            openHistory();
            auto& d=recall;
            require(modal==Window::Replay&&d.clip.src&&d.index&&!d.index->parts.empty()&&!transport.playing()&&
                d.index->parts.front().position==frames(.72,doc.rate)&&d.clip.src->peak>.001,"Recover latency-compensated audio at the project position");
            auto previous=memory.framesReady();
            dragTo(361,380,885,380);tick();
            require(d.a>.05*d.clip.duration&&d.b<.84*d.clip.duration&&d.b-d.a>.15,"Drag a selection in the audio buffer");
            auto start=frames(d.a,doc.rate),end=frames(d.b,doc.rate);
            auto first=(*d.clip.src)[start+200];
            press(ImGuiKey_Space);tick();
            require(cuePlay&&memory.framesReady()==previous,"Audition without feeding the preview into the history");
            auto tracks=doc.tracks.size();
            click(1046,638);settle();tick();
            auto* result=current();
            require(modal==Window::None&&doc.tracks.size()==tracks+1&&track()&&track()->mute&&result&&result->src&&
                result->src->count==end-start&&frames(result->start,doc.rate)==frames(.72,doc.rate)+start&&
                (*result->src)[200].l==first.l&&(*result->src)[0].peak()==0&&
                (*result->src)[end-start-1].peak()==0&&fs::is_regular_file(result->file),"Save exact Float32 selection on a muted track with click-free edges");
            press(ImGuiKey_Z,true);tick();
            require(doc.tracks.size()==tracks&&memory.armed(),"Undo recall without losing recent audio");
            openHistory();click(1031,189);tick();
            require(modal==Window::Question&&memory.armed(),"Confirm before discarding audio history");
            press(ImGuiKey_Enter);tick();
            require(!memory.armed()&&!memory.framesReady(),"Disable and erase the audio buffer");
            press(ImGuiKey_Escape);
            newDocument();tick();move(-100,-100);tick();
            if(SDL_getenv("MASTERLAB_TEST_REPLAY")){
                saveText(file,log+"Replay tests passed.\n");return 0;
            }
        }
        {
            auto dir=screenshotDir/"media-check";fs::create_directories(dir);
            auto f=dir/"Moved.wav",wrong=dir/"Other.wav";
            for(auto& file:{f,wrong}){
                vector<Frame> values(48000);
                for(int i=0;i<int(values.size());++i)values[i]={.02f*float(std::sin(i*.1)),.012f};
                if(file==wrong)values[43].r=-.15f;
                Writer w(file,{Format::Float32,48000,false});w.write(values);w.finish();
            }
            auto check=Source::read(f,paths.cache);
            Project p;auto& t=p.addTrack("QA");
            auto original=dir/"Missing.wav";
            auto c=Clip::audio(check);c.file=original;c.src.reset();c.fadeIn=.13f;
            t.clips.push_back(c);p.ref().file=original;
            auto index=make_shared<media::Index>();
            index->saved[{original}]=media::identify(*check);p.mediaIndex=index;
            setDocument(std::move(p));tick();
            auto open=[&]{
                send(ImGuiMod_Alt,true);press(ImGuiKey_O,true);send(ImGuiMod_Alt,false);settle();tick();
            };
            open();
            require(modal==Window::Media&&filesView.missing==1&&filesView.uses==2&&!dirty,"Media inventory groups shared missing files");
            mediaChoose(wrong);settle();tick();
            require(filesView.plan.size()==1&&!filesView.plan.begin()->second.verified&&!doc.ref().src,"Stage changed media without affecting project");
            click(1137,685);
            require(modal==Window::Question,"Require confirmation for a mismatching waveform");
            press(ImGuiKey_Escape);
            require(modal==Window::Media&&!dirty,"Esc returns to pending replacements");
            press(ImGuiKey_Escape);
            require(modal==Window::None&&!dirty&&!doc.ref().src,"Cancel file recovery");
            open();
            mediaScan(dir);settle();tick();
            require(filesView.plan.size()==1&&filesView.plan.begin()->second.verified,"Verify renamed source by full decoded waveform");
            press(ImGuiKey_Space);
            require(cuePlay&&transport.playing(),"Audition approved source in isolation");
            click(1137,685);tick();
            require(modal==Window::None&&!cuePlay&&dirty&&doc.ref().src&&doc.tracks[0].clips[0].src==doc.ref().src&&
                doc.tracks[0].clips[0].fadeIn==.13f,"Commit file recovery as one edit");
            press(ImGuiKey_Z,true);
            require(!doc.ref().src&&!doc.tracks[0].clips[0].src,"Undo all relinked assets");
            newDocument();tick();
            if(SDL_getenv("MASTERLAB_TEST_MEDIA")){
                saveText(file,log+"Media tests passed.\n");return 0;
            }
        }
        {
            send(ImGuiMod_Alt,true);press(ImGuiKey_J,true);send(ImGuiMod_Alt,false);
            require(modal==Window::Zones&&!dirty&&doc.tracks.empty()&&zones.bank.empty(),"Multisampler shortcut does not create an empty track");
            press(ImGuiKey_Escape);
            require(modal==Window::None&&!dirty&&doc.tracks.empty(),"Cancel a new sampler");
            auto source=screenshotDir/path("QA F3.wav");
            {
                vector<Frame> values(4800);
                for(int i=0;i<4200;++i)values[i]={float(i)*.00001f,float(i)*.00002f};
                Writer file(source,{Format::Float32,48000,false});file.write(values);file.finish();
            }
            auto sfz=screenshotDir/path("QA Зоны.sfz");
            saveText(sfz,"<group> pitch_keycenter=F3\n<region> lokey=12 hikey=62 sample=QA F3.wav\n<region> lokey=63 hikey=92 sample=QA F3.wav");
            receive({sfz});settle();tick();
            require(modal==Window::Zones&&!dirty&&doc.tracks.empty()&&zones.bank.size()==2&&zones.bank[0].keys.hi==62,
                    "Drop an SFZ and prepare its samples without modifying the project");
            dragTo(580,225,805,225);
            require(zones.bank[0].keys.lo>12&&zones.bank[0].keys.hi>62,"Drag a complete key zone");
            click(544,160);
            require(zones.view==1,"Show velocity ranges");
            click(1197,162);
            require(zones.bank[0].vel.hi<100&&zones.bank[1].vel.lo<=zones.bank[0].vel.hi,"Create overlapping velocity layers");
            click(674,161);
            require(zones.view==2,"Inspect the selected sample");
            click(1188,204);
            require(zones.bank[0].zone.reverse,"Reverse a sample in the draft");
            move(802,665);button(true);
            require(cuePlay&&transport.playing()&&zones.held>=0&&zones.notes[zones.held],"Audition through the multisampler keyboard");
            button(false);tick();
            require(zones.held==-1&&std::none_of(zones.notes.begin(),zones.notes.end(),[](bool on){return on;}),
                    "Mouse release sends note off");
            midiEvent({0,144,61,73});tick();
            require(zones.notes[61]&&zones.velocity==73,"Audition from external MIDI without recording");
            midiEvent({0,128,61,0});tick();
            press(ImGuiKey_Escape);
            require(!cuePlay&&!dirty&&doc.tracks.empty(),"Discard zone edits and stop all voices");
            receive({sfz});settle();tick();
            click(1154,712);tick();
            require(modal==Window::None&&doc.tracks.size()==1&&track()&&track()->instrument==Instrument::Multi&&
                track()->layers.size()==2&&current()&&current()->midi,"Commit a new multisampler and MIDI clip");
            press(ImGuiKey_J,true);
            require(modal==Window::Zones&&zones.target==track()->id,"Reopen the selected multi-instrument");
            auto off=track()->layers.front().muted;
            click(130,209);tick();
            require(zones.bank.front().muted!=off&&track()->layers.front().muted==off,"Isolate zone draft from the live project");
            click(1160,709);tick();
            require(track()->layers.front().muted!=off,"Commit edited zones");
            press(ImGuiKey_Z,true);
            require(track()->layers.front().muted==off,"Undo bank edit");
            press(ImGuiKey_Z,true);
            require(doc.tracks.empty(),"Undo complete multisampler creation");
            newDocument();tick();move(-100,-100);tick();
            if(SDL_getenv("MASTERLAB_TEST_ZONES")){
                log+="Zone editor passed.\n";saveText(file,log);return 0;
            }
        }
        {
            send(ImGuiMod_Alt,true);press(ImGuiKey_P,true);send(ImGuiMod_Alt,false);
            require(modal==Window::Patterns&&!dirty&&doc.patterns.empty(),"Open patterns without creating content");
            click(468,463);
            require(doc.patterns.size()==1&&doc.tracks.size()==1&&doc.patterns.front().rows.size()==8,"Add eight blank drum channels");
            auto id=board.selected;
            dragTo(416,200,578,200);
            auto first=[&]()->const PatternRow&{return patterns::find(doc,id)->rows.front();};
            require(first().steps[0].active&&first().steps[1].active&&first().steps[2].active&&first().steps[3].active,
                "Fast pattern strokes fill intermediate steps");
            press(ImGuiKey_Z,true);
            require(!first().steps[0].active&&!first().steps[3].active,"One undo for the entire pattern stroke");
            press(ImGuiKey_Z,true,true);
            require(first().steps[0].active&&first().steps[3].active,"Redo a complete pattern stroke");
            dragTo(417,649,578,577);
            require(first().steps[0].velocity<first().steps[1].velocity&&first().steps[2].velocity<first().steps[3].velocity,
                "Draw a velocity ramp between skipped cells");
            press(ImGuiKey_Space);require(cuePlay&&transport.playing(),"Audition a separate pattern loop");
            click(415,240);
            press(ImGuiKey_Space);require(!cuePlay&&!transport.playing(),"Stop pattern audition");
            click(1160,709);
            require(patterns::linkedCount(doc,id)==1&&current()&&current()->notes.size()==5,"Insert linked timeline pattern");
            auto placed=edit.clip;
            click(416,201,1);
            require(!first().steps.front().active&&current()->notes.size()==4,"Right-drag erase refreshes linked clip");
            click(1003,710);
            require(patterns::linkedCount(doc,id)==2&&current()->sessionOnly,"Insert in a free scene");
            press(ImGuiKey_Escape);
            require(modal==Window::None,"Return from pattern rack");
            press(ImGuiKey_Z,true);
            require(patterns::linkedCount(doc,id)==1&&doc.find(placed).second,"Undo scene insert without losing timeline");
            newDocument();tick();move(-100,-100);tick();
            if(SDL_getenv("MASTERLAB_TEST_PATTERNS")){
                log+="Pattern interface passed.\n";saveText(file,log);return 0;
            }
        }
        click(191,19);
        require(menuOpen(),"Menu opens");
        press(ImGuiKey_Escape);
        require(!menuOpen(),"Menu dismissal");
        press(ImGuiKey_Comma,true);
        require(modal==Window::Settings,"Preferences shortcut");
        click(1015,219);
        require(prefs.english&&english,"Change language to English");
        click(899,219);
        require(!prefs.english&&!english,"Change language to Russian");
        {
            auto original=prefs.audio;
            prefs.audio.asio={"QA Interface",48000,128,8,8,64,1024,-1,96,164};
            prefs.audio.cuePair=1;prefs.audio.inputPair=1;
            refreshAudioList();click(315,227);
            require(settingsPage==1,"Audio preferences");
            click(1060,472);
            require(!prefs.audio.compensateIO,"Toggle driver compensation");
            click(1012,434);
            require(calibration.open&&!calibration.ready,"I/O test requires cable confirmation");
            click(1010,584);
            require(!busy()&&!calibration.ready,"No test without explicit confirmation");
            click(1062,534);
            require(calibration.ready,"Cable ready switch");
            click(512,182);
            require(!calibration.open&&!calibration.ready,"Leaving calibration clears consent");
            click(1012,434);
            calibration.result=IOCheck{48000,128,{150,150,150},-3.125,0,.98f,-31.f};
            tick();click(1010,585);
            require(!calibration.open&&prefs.audio.recordOffset==-3.125,"Replace recording offset with measured correction");
            audioDriver({});
            require(!prefs.audio.asio&&!prefs.audio.mainPair&&prefs.audio.cuePair==-1&&prefs.audio.recordOffset==0.,
                    "Return to system audio resets ASIO routing and offset");
            prefs.audio=original;refreshAudioList();tick();
        }
        click(315,271);
        require(settingsPage==2,"Plug-in preferences");
        click(1020,644);
        require(modal==Window::None,"Return from preferences");
        {
            fs::create_directories(paths.data);
            auto ours=paths.data/path("История.mlab");
            auto recent=prefs.recent;
            newDocument();
            doc.bpm=110;doc.title="Archive QA";
            doc.addTrack("Control").clips.push_back(Clip::pattern(0,4,doc));
            document=ours;saveProject(doc,ours);tick();
            doc.bpm=135;updateProject();save();settle();
            require(!dirty&&document==ours&&loadProject(ours,paths,prefs).project.bpm==135,"Save a new revision to disk");
            send(ImGuiMod_Alt,true);press(ImGuiKey_H,true);send(ImGuiMod_Alt,false);settle();tick();
            require(modal==Window::Archive&&archives.index.items.size()==1&&archives.index.items.front().stats.bpm==110,"Keep the previous saved project");
            click(1046,164);tick();require(modal==Window::Entry,"Name a manual checkpoint");
            press(ImGuiKey_Enter);settle();tick();
            require(modal==Window::Archive&&archives.index.items.size()==2&&archives.index.items.front().pinned()&&!dirty,"Save a named version without editing the project");
            click(508,213);tick();require(archives.pins,"Filter to named checkpoints");
            click(508,213);click(350,320);tick();require(archives.row==1,"Choose the previous automatic slot");
            click(892,664);tick();require(modal==Window::Entry,"Retain a rolling version");
            press(ImGuiKey_Enter);settle();tick();
            require(modal==Window::Archive&&archives.index.items.size()==3&&archives.index.items.front().pinned(),"Pin a previous project separately");
            click(1079,663);settle();tick();
            require(modal==Window::None&&dirty&&document.empty()&&doc.bpm==110&&doc.tracks.size()==1&&
                loadProject(ours,paths,prefs).project.bpm==135,"Recall into a new document and preserve the original");
            prefs.recent=recent;newDocument();tick();
            if(SDL_getenv("MASTERLAB_TEST_ARCHIVE")){saveText(file,log);return 0;}
        }
        {
            int saved=prefs.navigator;bool snapBefore=prefs.snap;
            prefs.navigator=0;prefs.snap=false;
            testProject();tick();tick();
            require(!navigator.visible,"Collapsed navigator");
            send(ImGuiMod_Alt,true);press(ImGuiKey_V,true);send(ImGuiMod_Alt,false);
            require(navigator.visible&&prefs.navigator==2,"Open arrangement overview");
            auto x1=laneArea.x+laneArea.w*.18f,x2=laneArea.x+laneArea.w*.38f;
            float y=laneArea.bottom()+12;
            send(ImGuiMod_Shift,true);dragTo(x1,y,x2,y);send(ImGuiMod_Shift,false);
            require(std::abs(viewStart-4.5)<.055&&std::abs(span-5)<.055&&!follow,"Zoom into a region using Shift in the overview");
            auto framed=currentView();
            click(84,y+5);
            require(navigator.history.marks[0].same(framed),"Save a view slot");
            dragTo((x1+x2)*.5f,y,(x1+x2)*.5f+74,y-75);
            require(std::abs(span-2.5)<.06&&viewStart>6.5,"Pan and zoom in one gesture");
            press(ImGuiKey_X);
            require(currentView().same(framed),"Return to the previous view without touching the edit history");
            press(ImGuiKey_X,false,true);
            require(span<2.6,"Reapply a zoom");
            click(84,y+5);require(currentView().same(framed),"Recall a view slot");
            press(ImGuiKey_F);tick();
            y=laneArea.y-14;
            send(ImGuiMod_Ctrl,true);dragTo(xAt(3.),y,xAt(7.5),y);send(ImGuiMod_Ctrl,false);
            require(doc.loop&&std::abs(doc.loopStart-3.)<.04&&std::abs(doc.loopEnd-7.5)<.04,"Draw a new loop on the ruler");
            y=laneArea.y-42;
            double initial=doc.loopStart,tail=doc.loopEnd;
            dragTo(xAt(initial),y,xAt(4.),y);
            require(std::abs(doc.loopStart-4.)<.05&&doc.loopEnd==tail,"Move the left loop grip");
            dragTo(xAt(tail),y,xAt(10.),y);
            require(std::abs(doc.loopEnd-10.)<.05,"Move the right loop grip");
            double length=doc.loopEnd-doc.loopStart;
            dragTo(xAt(7.),y,xAt(9.),y);
            require(std::abs(doc.loopStart-6.)<.08&&std::abs(doc.loopEnd-doc.loopStart-length)<1e-6,"Slide a loop preserving its precise length");
            press(ImGuiKey_Z,true);
            require(std::abs(doc.loopStart-4.)<.05,"Undo the whole loop gesture in one step");
            press(ImGuiKey_Z);require(span<6.7&&viewStart<4&&viewStart+span>9.9,"Zoom to the active loop");
            prefs.navigator=saved;prefs.snap=snapBefore;
            if(SDL_getenv("MASTERLAB_TEST_OVERVIEW")){saveText(file,log);return 0;}
        }
        testProject();tick();tick();
        const auto first=doc.tracks.front().clips.front().id;
        dragTo(692,569,721,535);
        require(effect()&&effect()->type==Fx::Eq&&effect()->p[19]>4,"Drag EQ band");
        press(ImGuiKey_Z,true);
        require(effect()&&std::abs(effect()->p[19]+1.2f)<.05f,"Undo band");
        press(ImGuiKey_Z,true,true);
        require(effect()&&effect()->p[19]>4,"Redo band");
        const auto old=effect()->p[19];
        dragTo(942,696,942,681);
        require(effect()->p[19]>old,"Adjust gain knob");
        press(ImGuiKey_Z,true);
        require(std::abs(effect()->p[19]-old)<.05,"One undo for the drag");
        press(ImGuiKey_F7);
        require(modal==Window::Versions,"Open mix snapshots");
        click(960,277);
        require(doc.versions[0]&&mixFocus==0,"Store mix A");
        press(ImGuiKey_Escape);
        dragTo(942,696,942,713);
        require(effect()->p[19]<old,"Modify mix after snapshot");
        press(ImGuiKey_F7);click(958,277);
        require(mixFocus==0&&std::abs(effect()->p[19]-old)<.05,"Restore mix A");
        press(ImGuiKey_Escape);
        click(942,696,1);
        require(automation&&envelopes[doc.master.id].arg==19,"Right-click to automate a master parameter");
        float masterY=laneArea.y+(int(doc.tracks.size())-laneScroll+.75f)*laneH;
        click(776,masterY);
        auto* masterLane=doc.master.lane(Target::Parameter,doc.master.fx[1].id,19);
        require(masterLane&&masterLane->points.size()==1,"Write a master automation point");
        press(ImGuiKey_Z,true);
        press(ImGuiKey_A);tick();
        laneScroll=0;tick();
        dragTo(354,237,428,237);
        require(edit.clip==first&&current()->start>1.5,"Move audio clip");
        press(ImGuiKey_Z,true);
        require(current()&&current()->start==0,"Undo move");
        {
            auto second=doc.tracks[1].clips[0].id;
            float y=laneArea.y+laneH*1.52f;
            send(ImGuiMod_Shift,true);click(350,y);send(ImGuiMod_Shift,false);
            require(edit.multi()&&edit.selected(first)&&edit.selected(second),"Shift-click selects clips on two tracks");
            dragTo(316,y,390,y);
            auto firstMoved=doc.find(first).second->start;
            require(firstMoved>1.5&&doc.find(second).second->start==firstMoved,"Move two clips together");
            press(ImGuiKey_Z,true);
            require(doc.find(first).second->start==0&&doc.find(second).second->start==0,"Undo a group drag");
            press(ImGuiKey_2);dragTo(279,laneArea.y+laneH*.5f,407,y);
            require(edit.range()&&rowsFor(doc,edit).count()==2,"Drag a multitrack time range");
            auto originalLength=doc.duration();auto delta=edit.b-edit.a;
            press(ImGuiKey_D,true,true);
            require(std::abs(doc.duration()-originalLength-delta)<.00001,"Duplicate time on all tracks");
            press(ImGuiKey_Z,true);
            require(doc.duration()==originalLength&&rowsFor(doc,edit).count()==2,"Undo duplicate time");
            press(ImGuiKey_J,true,true);settle();
            require(edit.multi()&&current()->src&&std::abs(current()->duration-delta)<.0001,"Consolidate two tracks before effects");
            press(ImGuiKey_Z,true);press(ImGuiKey_1);selectClip(first);tick();
        }
        {
            selectClip(first);tick();
            send(ImGuiMod_Alt,true);press(ImGuiKey_L,true);send(ImGuiMod_Alt,false);
            require(modal==Window::Links&&links.picked.size()==1,"Open linked track editor");
            click(233,372);
            require(links.picked.size()==2&&links.picked.contains(doc.tracks[2].id),"Choose non-adjacent microphones");
            click(1127,532);require(links.group.levels,"Toggle clip level and mute linking");
            click(1086,654);tick();
            require(modal==Window::None&&doc.editGroups.size()==1&&doc.editGroups.front().levels,"Save an edit group");
            dragTo(354,237,428,237);
            require(doc.tracks[0].clips[0].start==doc.tracks[2].clips[0].start&&doc.tracks[0].clips[0].start>1&&doc.tracks[1].clips[0].start==0,"Move linked clips and leave middle track intact");
            press(ImGuiKey_Z,true);selectClip(first);tick();
            edit.cursor=1.51011;
            send(ImGuiMod_Alt,true);press(ImGuiKey_B,true);send(ImGuiMod_Alt,false);tick();
            require(doc.tracks[0].clips.size()==3&&doc.tracks[2].clips.size()==3&&doc.tracks[0].clips[1].start==doc.tracks[2].clips[1].start,"One shared zero crossing for linked tracks");
            press(ImGuiKey_Z,true);selectClip(first);tick();
            send(ImGuiMod_Alt,true);press(ImGuiKey_F,true);send(ImGuiMod_Alt,false);tick();
            click(1085,299);press(ImGuiKey_Enter,true);
            require(doc.tracks[2].clips[1].fadeIn==.25f&&doc.tracks[2].clips[1].start==doc.tracks[0].clips[1].start,"Crossfade across a microphone group");
            press(ImGuiKey_Z,true);selectClip(first);tick();
            send(ImGuiMod_Alt,true);click(148,208);send(ImGuiMod_Alt,false);
            require(!doc.editGroups.front().enabled,"Suspend linked edits from track badge");
            press(ImGuiKey_Z,true);tick();
            require(doc.editGroups.front().enabled,"Restore linked editing");
            press(ImGuiKey_Z,true);tick();
            require(doc.editGroups.empty(),"Remove edit group via undo");
        }
        {
            selectClip(first);tick();
            send(ImGuiMod_Alt,true);press(ImGuiKey_F,true);send(ImGuiMod_Alt,false);
            require(modal==Window::Fades&&fadeDraft.opt.mode==fade::Mode::Join&&fadeDraft.opt.slide,"Open crossfade with Ctrl Alt F");
            click(1086,299);
            require(std::abs(fadeDraft.preview.length()-.25)<.00001,"Preset 250 ms crossfade");
            dragTo(342,375,300,375);
            require(fadeDraft.opt.lengthMs>265,"Drag crossfade edge");
            click(989,384);click(1031,384);click(239,578);
            require(!fadeDraft.opt.linked&&fadeDraft.opt.a==Curve::EqualPower&&fadeDraft.opt.b==Curve::Line,"Independent incoming curve");
            dragTo(625,452,625,479);
            require(fadeDraft.opt.bendB<-.2f,"Drag incoming fade bend");
            press(ImGuiKey_Z,true);require(fadeDraft.opt.bendB==0,"Local undo in the fade editor");
            press(ImGuiKey_Y,true);require(fadeDraft.opt.bendB<-.2f,"Local redo in the fade editor");
            press(ImGuiKey_Space);tick();
            require(cuePlay,"Loop two clips around the join");
            press(ImGuiKey_A);require(cuePlay&&fadeDraft.before,"Audition original join");
            press(ImGuiKey_B);require(cuePlay&&!fadeDraft.before,"Audition edited join");
            press(ImGuiKey_Space);
            press(ImGuiKey_Enter,true);tick();
            auto& pair=doc.tracks.front().clips;
            require(modal==Window::None&&fade::paired(pair[0],pair[1],doc.rate)&&pair[1].inShape.bend<-.2f,"Commit the transition");
            double at=(pair[0].end()+pair[1].start)*.5;
            auto lastSpan=span,lastView=viewStart;
            viewStart=at-1.;span=2.;tick();tick();
            click(xAt(at),laneArea.y+laneH*.5f+10.5f);
            require(modal==Window::Fades&&!fadeDraft.opt.linked,"Open crossfade from arrangement badge");
            press(ImGuiKey_Escape);
            span=lastSpan;viewStart=lastView;
            press(ImGuiKey_Z,true);tick();
            require(doc.tracks[0].clips[1].start==12.,"Undo crossfade in a single step");
            selectClip(first);edit.cursor=1.514;tick();
            send(ImGuiMod_Alt,true);press(ImGuiKey_B,true);send(ImGuiMod_Alt,false);
            require(doc.tracks.front().clips.size()==3&&std::abs(doc.tracks.front().clips[1].start-1.514)<.011,"Split near a zero crossing");
            press(ImGuiKey_Z,true);selectClip(first);tick();
        }
        {
            send(ImGuiMod_Alt,true);press(ImGuiKey_E,true);send(ImGuiMod_Alt,false);
            require(modal==Window::ClipCurves&&curveDraft.edit.data.count()==0,"Open clip envelopes with Ctrl Alt E");
            auto& d=curveDraft;
            click(251,462);click(561,396);click(870,432);
            require(d.active().curve.points.size()==3&&!current()->envelopes,"Add points without changing project");
            dragTo(560,396,640,474);
            require(d.active().curve.points[1].value<-13&&d.active().curve.points[1].t>.59,"Drag a local point with beat snap");
            press(ImGuiKey_Z,true);
            require(std::abs(d.active().curve.points[1].t-.5)<.00001,"Undo point drag in draft");
            send(ImGuiMod_Alt,true);dragTo(470,413,470,448);send(ImGuiMod_Alt,false);
            require(std::abs(d.active().curve.points[0].bend)>.12,"Bend one local segment");
            click(1086,323);
            require(d.active().period==d.length,"Unlink envelope period from clip length");
            press(ImGuiKey_C,true);press(ImGuiKey_2);press(ImGuiKey_V,true);
            require(d.edit.lane==1&&d.active().curve.points.size()==3&&d.edit.data.count()==2,"Copy and rescale an envelope");
            press(ImGuiKey_3);press(ImGuiKey_B);
            dragTo(275,361,670,414);
            require(d.edit.lane==2&&d.active().curve.points.size()>20,"Draw many width points in one gesture");
            press(ImGuiKey_Z,true);
            require(d.edit.data.count()==2&&d.active().curve.points.empty(),"Undo a whole pencil gesture");
            click(810,590);
            require(d.active().curve.points.size()==33,"Generate a smooth one-cycle envelope");
            press(ImGuiKey_Space);tick();
            require(cuePlay&&transport.playing()&&!current()->envelopes,"Preview clip with draft envelopes");
            click(317,163);
            require(cuePlay&&d.before,"Compare draft to the original");
            click(521,169);require(!d.solo&&cuePlay,"Compare in the mix");
            press(ImGuiKey_Space);
            require(!cuePlay,"End clip preview");
            press(ImGuiKey_Enter,true);
            require(modal==Window::None&&current()->envelopes&&current()->envelopes->count()==3,"Apply three clip envelopes");
            press(ImGuiKey_Z,true);
            require(current()&&!current()->envelopes,"Revert all clip envelopes with one undo");
        }
        press(ImGuiKey_W,true);
        require(modal==Window::Warp,"Open Warp marker editor");
        dragTo(454,357,505,357);
        require(warp.map.markers.size()==1&&std::abs(warp.map.markers[0].beat-std::round(warp.map.markers[0].beat))<.001,"Drag tempo pin onto a beat");
        click(258,497);
        require(modal==Window::Warp&&!warp.snap,"Disable Warp snap");
        press(ImGuiKey_Escape);
        require(modal==Window::None,"Dismiss Warp without changing the source");
        {
            auto tracks=doc.tracks.size();auto id=current()->id;
            press(ImGuiKey_J,true);
            settle();
            require(modal==Window::Slice&&!slices.empty(),"Find transient slices");
            auto sx=(W-906)*.5f+22,sy=(H-499)*.5f+75;
            click(sx+256,sy+17);
            require(slices.size()==16,"Sixteen slices");
            click(sx+762,sy+390);
            require(modal==Window::Sampler&&track()->pads.size()==16&&current()->notes.size()==16,"Create sample pads and trigger clip");
            press(ImGuiKey_Escape);
            require(tabId==Tab::Steps&&doc.find(id).second->muted,"Open sliced pattern, mute source");
            press(ImGuiKey_Z,true);
            require(doc.tracks.size()==tracks&&!doc.find(id).second->muted&&current()->id==id,"Undo pad slicing");
        }
        click(365,236);
        press(ImGuiKey_B,true);
        require(doc.tracks[0].clips.size()==3,"Split the selected clip");
        press(ImGuiKey_Z,true);
        press(ImGuiKey_A);
        require(automation,"Toggle automation");
        {
            auto lane=[&]{return doc.tracks[0].lane(Target::Volume,0,0);};
            int n=int(lane()->points.size());
            float y=laneArea.y+laneH*.7f;
            click(xAt(12),y,1);tick();
            require(modal==Window::Envelope,"Right-click the envelope to open shape tools");
            click(1013,630);tick();
            require(modal==Window::None&&int(lane()->points.size())>=128,"Apply four sine cycles");
            press(ImGuiKey_Z,true);
            require(int(lane()->points.size())==n,"Undo envelope generator");
            send(ImGuiMod_Ctrl,true);send(ImGuiMod_Shift,true);
            dragTo(xAt(10),y,xAt(16),y-13);
            send(ImGuiMod_Shift,false);send(ImGuiMod_Ctrl,false);
            require(int(lane()->points.size())>n&&lane()->rawAt(10.03)==lane()->rawAt(10),"Paint snapped steps with Ctrl + Shift");
            press(ImGuiKey_Z,true);
            y=laneArea.y+30+(1-volumeParam().normalized(lane()->rawAt(13)))*(laneH-36);
            send(ImGuiMod_Alt,true);dragTo(xAt(13),y,xAt(13),y+22);send(ImGuiMod_Alt,false);
            require(lane()->points.at(2).bend>.2,"Alt-drag to bend a segment");
            press(ImGuiKey_Z,true);
        }
        press(ImGuiKey_A);
        press(ImGuiKey_Tab);
        require(session,"Session view");
        const auto firstSlot=doc.tracks[0].sceneAt(0)->id;
        dragTo(laneArea.x+66,laneArea.y+22,laneArea.x+68,laneArea.y+122);settle();
        require(doc.tracks[0].sceneAt(2)&&doc.tracks[0].sceneAt(2)->id==firstSlot,"Drag to another Session slot");
        press(ImGuiKey_Z,true);
        require(doc.tracks[0].sceneAt(0)&&doc.tracks[0].sceneAt(0)->id==firstSlot,"Undo session transfer");
        click(laneArea.x+21,laneArea.y+21);
        require(transport.playing()&&!monitor.session.empty(),"Launch a clip");
        press(ImGuiKey_Enter);
        require(!transport.playing()&&monitor.session.empty(),"Stop and clear launch");
        double originalEnd=doc.duration();
        edit.cursor=0;launch(0,doc.tracks[0].id);SDL_Delay(200);tick();
        record();auto offset=sessionStart;
        SDL_Delay(160);tick();stop();tick();
        auto& printed=doc.tracks[0].clips.back();
        require(!recordingSession&&offset>0&&printed.start>=originalEnd&&std::abs(printed.offset-offset)<.001,
                "Record a running loop from its current source position");
        press(ImGuiKey_Z,true);session=true;
        press(ImGuiKey_Tab);
        click(328,72);
        require(transport.playing(),"Play button");
        SDL_Delay(90);tick();
        require(transport.position()>pauseAt,"Playhead advances with dummy output");
        press(ImGuiKey_Space);
        require(!transport.playing(),"Pause shortcut");
        const auto groupInput=edit.track;
        press(ImGuiKey_G,true);
        require(modal==Window::Routes&&doc.groups.size()==1&&doc.track(groupInput)->output==routeGroup,"Create bus group from track");
        click(309,320);
        require(doc.tracks[1].output==routeGroup,"Route second track to group");
        press(ImGuiKey_Escape);press(ImGuiKey_Z,true);
        require(!doc.tracks[1].output&&doc.groups.size()==1,"Undo group routing");
        press(ImGuiKey_Z,true);
        require(doc.groups.empty()&&!doc.track(groupInput)->output,"Undo new group");
        press(ImGuiKey_T,true,true);
        require(keyboard&&track()&&current()&&current()->midi&&tabId==Tab::Piano,"Add MIDI track");
        dragTo(pianoArea.x+18,pianoArea.cy(),pianoArea.x+104,pianoArea.cy());
        require(current()->notes.size()==1&&current()->notes[0].length>.75,"Draw and lengthen note");
        press(ImGuiKey_D,true);
        require(current()->notes.size()==2,"Duplicate note");
        press(ImGuiKey_Z,true);
        require(current()->notes.size()==1,"Undo note action");
        press(ImGuiKey_P,true);
        require(modal==Window::Transform&&transform.before.size()==1,"Open transformation on current notes");
        const auto tx=(W-964)*.5f+22,ty=(H-603)*.5f+75;
        click(tx+71,ty+49+4.5f*34);
        require(transform.spec.type==Transform::Repeat&&transform.after.size()==3,"Preview three subdivisions");
        click(tx+171,ty+494);
        require(cuePlay&&transport.playing(),"Audition transformed notes");
        press(ImGuiKey_Escape);
        require(!cuePlay&&modal==Window::None&&current()->notes.size()==1,"Close preview and preserve notes");
        press(ImGuiKey_P,true);click(tx+71,ty+49+4.5f*34);click(tx+850,ty+494);
        require(modal==Window::None&&current()->notes.size()==3,"Apply note transformation");
        press(ImGuiKey_Z,true);
        require(current()->notes.size()==1,"Undo transformed notes");
        {
            auto originalId=current()->id;size_t tracks=doc.tracks.size();
            press(ImGuiKey_P,true,true);
            require(tabId==Tab::Devices&&effect()&&effect()->type==Fx::Poly&&track()->instrument==Instrument::Poly,"Open polyphonic synth");
            press(ImGuiKey_A,true,true);
            require(effect()&&effect()->type==Fx::Arp&&track()->fx.front().type==Fx::Arp,"Add arpeggiator before synth");
            arpPrint();tick();
            require(doc.tracks.size()==tracks+1&&doc.find(originalId).second->muted&&current()->notes.size()>1&&
                !track()->fx.front().enabled&&track()->instrument==Instrument::Poly,"Print an editable copy of arpeggiated notes");
            press(ImGuiKey_Z,true);
            require(doc.tracks.size()==tracks&&!doc.find(originalId).second->muted,"Undo arpeggiator print");
            press(ImGuiKey_Z,true);press(ImGuiKey_Z,true);
            selectClip(originalId,true);keyboard=true;monitor.armed=edit.track;
            require(track()->instrument==Instrument::Keys&&track()->fx.empty(),"Undo synth rack");
        }
        send(ImGuiKey_A,true);
        require(noteStart.size()==1,"Computer keyboard note on");
        press(ImGuiKey_F1);
        send(ImGuiKey_A,false);
        require(noteStart.empty()&&modal==Window::Help,"Release a note while a dialog has focus");
        press(ImGuiKey_Escape);
        require(captured.size()==1,"Ignore editor previews when capturing recent MIDI");
        press(ImGuiKey_C,true,true);
        require(current()&&current()->midi&&current()->notes.size()==1&&current()->notes.front().length>0&&!captured.size(),"Capture improvised MIDI without recording");
        press(ImGuiKey_Z,true);
        require(track()&&current()&&current()->notes.size()==1,"Undo MIDI capture");
        {
            auto id=current()->id;
            send(ImGuiMod_Alt,true);press(ImGuiKey_M,true);send(ImGuiMod_Alt,false);
            require(modal==Window::Expression&&fingersEdit.focus==0,"Open per-note expression");
            const auto x=(W-1024)*.5f+22,y=(H-618)*.5f+75;
            click(x+465,y+136);click(x+773,y+78);
            require(fingersEdit.item.motion.lines[0].size()==2,"Set pitch points without editing project");
            send(ImGuiMod_Shift,true);dragTo(x+465,y+136,x+465,y+107);send(ImGuiMod_Shift,false);
            require(fingersEdit.item.motion.lines[0][0].bend>.1f,"Bend per-note curve");
            press(ImGuiKey_C,true);press(ImGuiKey_2);press(ImGuiKey_V,true);
            require(fingersEdit.item.motion.lines[1].size()==2,"Copy pitch gesture into slide");
            press(ImGuiKey_Z,true);
            require(fingersEdit.item.motion.lines[1].empty(),"Undo expression change locally");
            press(ImGuiKey_Y,true);press(ImGuiKey_D);
            dragTo(x+450,y+380,x+824,y+333);
            require(fingersEdit.item.motion.lines[2].size()>=2,"Draw per-note pressure");
            press(ImGuiKey_Space);require(cuePlay&&transport.playing(),"Solo preview of one expressive note");
            press(ImGuiKey_A);require(cuePlay&&fingersEdit.before,"Switch per-note preview to original");
            press(ImGuiKey_Escape);
            require(!cuePlay&&modal==Window::None&&!current()->notes[0].gesture,"Cancel per-note edits and stop preview");
            send(ImGuiMod_Alt,true);press(ImGuiKey_M,true);send(ImGuiMod_Alt,false);
            click(x+467,y+132);click(x+821,y+72);press(ImGuiKey_Enter,true);
            require(current()->notes[0].gesture&&modal==Window::None,"Commit per-note edits");
            press(ImGuiKey_Z,true);selectClip(id);
            require(!current()->notes[0].gesture,"Undo per-note transaction");
            prefs.midiChannel=17;monitor.armed=edit.track;
            midiEvent({0,225,0,80});midiEvent({0,145,69,67});midiEvent({0,146,69,74});
            require(memberHeld(69)&&captured.size()==2,"MPE unison on two member channels");
            SDL_Delay(28);
            midiEvent({0,178,74,99});midiEvent({0,210,61,0});
            SDL_Delay(24);
            midiEvent({0,129,69,77});midiEvent({0,130,69,46});
            auto capturedMPE=captured.clip(now(),0,doc);
            require(!memberHeld()&&capturedMPE.notes.size()==2&&capturedMPE.notes[0].gesture&&
                capturedMPE.notes[1].gesture&&capturedMPE.notes[0].release==77&&
                capturedMPE.notes[1].gesture->at(mpe::Slide,1)==99,"Capture unison, independent pitch, slide and release");
            captured.clear();panic();stop();
            monitor.armed=edit.track;
            press(ImGuiKey_F9);
            require(recordMidi,"Arm expressive MIDI recording");
            midiEvent({0,145,67,84});midiEvent({0,146,67,74});SDL_Delay(90);
            midiEvent({0,225,0,56});midiEvent({0,178,74,115});midiEvent({0,210,111,0});SDL_Delay(85);
            midiEvent({0,129,67,58});midiEvent({0,130,67,74});press(ImGuiKey_F9);
            auto& notes=current()->notes;
            require(!recordMidi&&notes.size()==2&&notes[0].gesture&&notes[1].gesture&&
                notes[0].gesture->at(mpe::Pitch,1)<-5.8f&&notes[1].gesture->at(mpe::Pressure,1)==111,
                "Record MPE into two independently editable notes");
            press(ImGuiKey_Z,true);selectClip(id,true);monitor.armed=edit.track;prefs.midiChannel=0;panic();
        }
        learnCC(doc.master,{Target::Volume},false);
        midiEvent({0,176,7,82});
        require(doc.master.lane(Target::Volume)&&doc.master.lane(Target::Volume)->midiCC==7,"Assign hardware knob");
        press(ImGuiKey_F9);
        require(recordMidi&&!recorder.active(),"Arm MIDI recording without a microphone");
        midiEvent({0,144,64,53});midiEvent({0,144,66,109});
        midiEvent({0,176,1,69});midiEvent({0,224,53,71});midiEvent({0,208,67,0});
        midiEvent({0,176,7,90});midiEvent({0,176,64,127});
        SDL_Delay(125);
        midiEvent({0,128,64,29});midiEvent({0,128,66,94});
        require(noteStart.size()==2&&doc.master.lane(Target::Volume)->points.size()==1,"Hold sustain and write CC automation");
        midiEvent({0,176,64,0});require(noteStart.empty(),"Pedal releases notes");
        press(ImGuiKey_F9);
        require(!recordMidi&&current()&&current()->notes.size()==2&&current()->notes[0].velocity==53&&current()->notes[1].velocity==109,"Preserve each velocity in polyphonic recording");
        require(current()->notes[0].release==29&&current()->notes[1].release==94,"Preserve distinct note-off velocities after sustain pedal release");
        require(current()->controllers.at(1).at(0).value==69&&current()->controllers.at(pitchBend).at(0).value==9141&&current()->controllers.at(channelPressure).at(0).value==67,
                "Record CC, 14-bit wheel and pressure into the clip");
        midiLane=1;tick();auto ccY=pianoArea.bottom()+12;
        dragTo(pianoArea.x+58,ccY,pianoArea.x+146,ccY+12);
        require(current()->controllers[1].size()>=3,"Draw controller events");
        press(ImGuiKey_Z,true);midiLane=-1;
        require(current()->controllers[1].size()==1,"Undo CC edit");
        press(ImGuiKey_E,true);
        require(modal==Window::Export,"Open export panel");
        settings.normalize=true;openQueue(true);tick();
        require(modal==Window::Queue&&queueUi.preset.settings.normalize,"Take current export settings into the queue");
        queueUi.preset.settings.normalize=false;
        queueUi.folder=screenshotDir;
        queueUi.preset.mask=(1u<<1)|(1u<<4);
        queueUi.preset.validate();
        queueUi.source=0;
        renders.pause(true);
        addQueueJobs();settle();
        require(modal==Window::Queue&&renders.pending()==2,"Prepare two formats in the background queue");
        press(ImGuiKey_Escape);
        renders.pause(false);
        double renderUntil=now()+25;
        while(renders.pending()&&now()<renderUntil){tick();SDL_Delay(3);}
        require(modal==Window::None&&!renders.pending()&&renders.jobs().back()->state==RenderState::Done,
                "Finish queued export while editing in the main window");
        for(auto& row:renders.jobs()){
            std::error_code ec;
            if(row->state==RenderState::Done&&row->result.dest.parent_path()==fs::absolute(screenshotDir))fs::remove(row->result.dest,ec);
        }
        renders.clear();
        press(ImGuiKey_F10);require(modal==Window::Queue,"Open background exports with F10");press(ImGuiKey_Escape);
        press(ImGuiKey_F6);
        settle();
        require(modal==Window::Report&&hasScan,"Asynchronous master analysis");
        tick();
        dragTo(328,381,619,382);
        require(qc.from>.01&&qc.to>qc.from+.5&&qc.to<report.wet.seconds,"Set a listening region on the QC plot");
        press(ImGuiKey_Space);
        require(cuePlay,"Review selection through the master rack");
        click(374,651);require(qc.mono&&cuePlay,"Switch QC playback to mono");
        press(ImGuiKey_Space);require(!cuePlay,"Stop loop audition");
        click(402,163);require(qc.page==1,"Review grouped events");
        click(550,163);require(qc.page==2,"Inspect thresholds");
        float oldCeiling=qc.rules.ceiling;
        dragTo(458,260,458,300);
        require(qc.rules.ceiling<oldCeiling&&qc.check.rules==qc.rules&&doc.ceiling==oldCeiling,"Refresh review without changing the project's ceiling");
        click(269,163);
        auto markerCount=doc.markers.size();
        click(666,651);
        require(doc.markers.size()==markerCount+1&&modal==Window::Report&&hasScan,"Add review marker without invalidating the scan");
        press(ImGuiKey_Escape);
        press(ImGuiKey_Z,true);
        require(doc.markers.size()==markerCount,"Undo review marker");
        focusBus(0,true);
        press(ImGuiKey_M,true);require(modal==Window::Macros,"Open macro rack");
        auto eqId=doc.master.fx[1].id;
        linkMacro(0,eqId,7);tick();
        float base=doc.master.macros.dials[0].value;
        dragTo(269,262,269,223);
        require(doc.master.macros.dials[0].value>base&&doc.master.macros.count(0)==1,"Move linked dial");
        click(265,654);require(!doc.master.macros.states[0].name.empty(),"Store rack variation");
        learnCC(doc.master,{Target::Macro,0,0},false);
        midiController(4,37,11);midiController(4,37,127);tick();
        require(doc.master.macros.dials[0].value==100,"Map a controller to a macro");
        click(265,654);require(doc.master.macros.dials[0].value<100,"Recall rack variation");
        press(ImGuiKey_Escape);
        band=1;focusFx(eqId);tick();
        float linked=doc.master.macros.dials[0].value;
        dragTo(925,690,925,724);
        require(doc.master.macros.dials[0].value<linked&&
            doc.master.macros.mappings[0].at(doc.master.fx[1],doc.master.macros.dials[0].value)==doc.master.fx[1].p[7],
            "Adjust a mapped parameter on the equalizer itself");
        press(ImGuiKey_Z,true);
        require(doc.master.macros.dials[0].value==linked,"Undo a linked EQ drag once");
        {
            auto original=Timebase(doc);
            send(ImGuiMod_Alt,true);press(ImGuiKey_T,true);send(ImGuiMod_Alt,false);
            require(modal==Window::Conductor&&conductor.marks.size()==1,"Open tempo editor with Ctrl Alt T");
            click(442,270);
            require(conductor.marks.size()==2&&conductor.index==1,"Insert a tempo marker");
            auto q=conductor.marks[1].beat;
            dragTo(245+float(q/conductor.span)*605,270,476,332);
            require(conductor.marks[1].bpm<123&&conductor.marks[1].beat>q,"Drag a tempo marker in both dimensions");
            press(ImGuiKey_Z,true);
            require(conductor.marks[1].beat==q&&conductor.marks[1].bpm>123,"Undo marker drag inside the draft");
            press(ImGuiKey_LeftArrow);
            click(1095,410);
            require(conductor.marks.front().ramp&&doc.sameTiming(original),"Ramp without changing the open project");
            press(ImGuiKey_Space);settle();
            require(cuePlay&&modal==Window::Conductor&&doc.sameTiming(original),"Audition the draft map");
            press(ImGuiKey_Space);settle();
            require(!cuePlay&&modal==Window::Conductor,"Stop the tempo preview");
            click(1105,656);settle();
            require(modal==Window::None&&doc.tempoMap&&doc.tempoMap->marks[0].ramp,"Apply the entire map");
            press(ImGuiKey_Z,true);
            require(doc.sameTiming(original),"Undo all tempo and placement changes in one step");
        }
        {
            press(ImGuiKey_U,true,true);require(modal==Window::Motion,"Open modulation with Ctrl Shift U");
            click(683,291);tick();
            require(motionSource()&&motionSource()->wave==ModWave::Shape&&motionSource()->links.size()==1,
                    "Create a tempo-synced shaper");
            size_t count=motionSource()->curve.points.size();
            dragTo(703,311,730,366);
            require(motionSource()->curve.points.size()==count+1,"Insert and drag a shaper point");
            press(ImGuiKey_Z,true);
            require(motionSource()&&motionSource()->curve.points.size()==count,"Undo a shaper gesture in one step");
            click(1109,171);
            require(doc.master.macros.modulators.size()==2,"Duplicate a modulation source");
            press(ImGuiKey_Z,true);
            require(doc.master.macros.modulators.size()==1,"Revert duplicated modulation");
            motionDevice(eqId,7,nullptr);tick();
            require(motionSource()->links.size()==2&&doc.master.macros.drives(firstMacroTarget),"Use an existing device macro in the modulation panel");
            press(ImGuiKey_Z,true);
            require(motionSource()->links.size()==1,"Undo a modulator link");
            click(1110,505);settle();
            require(modal==Window::None&&automation&&!doc.master.macros.drives(0)&&doc.master.lane(Target::Volume)&&
                doc.master.lane(Target::Volume)->points.size()>4,"Print modulated master volume into an editable automation lane");
            press(ImGuiKey_Z,true);
            require(doc.master.macros.drives(0),"Restore live modulation after printing");
            press(ImGuiKey_Z,true);
            require(doc.master.macros.modulators.empty(),"Remove modulation in one undo");
            automation=false;focusBus(0,true);tick();
        }
        {
            auto old=doc.master.fx.size();
            press(ImGuiKey_L,true,true);settle();
            require(modal==Window::Assistant&&assistant.result&&assistant.study&&assistant.serial==revision,"Analyze an arrangement for mastering");
            press(ImGuiKey_Space);require(cuePlay,"Play the assistant preview");
            click(395,604);require(cuePlay&&assistant.mode==0,"Monitor the original without pausing");
            click(613,604);require(cuePlay&&assistant.mode==2,"Monitor the difference signal");
            dragTo(330,499,650,499);
            require(assistant.to>assistant.from&&!assistant.autoLoop&&assistant.from>0,"Loop a range in the preview");
            assistant.config.preset(MasterStyle::Warm);tick();require(!cuePlay,"Invalidate a stale assistant preview");
            press(ImGuiKey_Enter);settle();tick();
            require(modal==Window::Assistant&&assistant.result->options.style==MasterStyle::Warm,"Recalculate a master");
            click(1030,652);
            require(modal==Window::None&&doc.master.fx.size()>old&&doc.master.fx.back().assisted,"Apply the master as editable slots");
            press(ImGuiKey_Z,true);
            require(doc.master.fx.size()==old&&!doc.master.fx.back().assisted,"Undo the entire assistant chain once");
        }
        press(ImGuiKey_F12);require(modal==Window::AutoMix,"Open AutoMix with F12");
        {
            auto count=doc.tracks.size();
            djFiles({},{doc.tracks[0].clips[0],doc.tracks[1].clips[0]});settle();
            require(modal==Window::AutoMix&&dj.set.decks.size()==2,"Analyze two arrangement clips");
            const auto firstDeck=dj.set.decks.front().clip.id;
            press(ImGuiKey_Tab);require(dj.listing,"Open set list");
            dragTo(310,306,321,353);
            require(dj.set.decks[1].clip.id==firstDeck,"Reorder by dragging a playlist row");
            press(ImGuiKey_Z,true);
            require(dj.set.decks[0].clip.id==firstDeck,"Undo the reorder while keeping the arrangement intact");
            press(ImGuiKey_Enter);require(!dj.listing,"Open the selected transition");
            dj.set.links[0].speed=DJSpeed::Free;
            dragTo(801,254,750,254);
            require(dj.set.links[0].out>=0,"Drag a DJ mix cue");
            click(588,438);
            require(dj.set.links[0].style==DJStyle::Bass,"Select DJ bass swap");
            auto saved=dj.set.links;
            press(ImGuiKey_V);require(dj.options&&dj.options->best.size()>=3,"Find alternate cue points");
            press(ImGuiKey_DownArrow);require(dj.choice==2&&dj.set.links==saved,"Move between candidates without changing the mix");
            press(ImGuiKey_Space);settle();require(cuePlay&&dj.prepared&&dj.options,"Audition a proposed cue pair");
            press(ImGuiKey_0);require(!cuePlay&&dj.choice==0,"Return to the original transition");
            press(ImGuiKey_Escape);require(!dj.options&&modal==Window::AutoMix&&dj.set.links==saved,"Cancel cue proposal");
            press(ImGuiKey_V);press(ImGuiKey_2);press(ImGuiKey_Enter);
            require(!dj.options&&dj.set.links[0].in>=0,"Assign a cue pair to AutoMix");
            press(ImGuiKey_Z,true);require(dj.set.links==saved,"Undo just the cue pair");
            press(ImGuiKey_Space);settle();require(cuePlay&&dj.prepared,"Audition a transition");
            press(ImGuiKey_Space);require(!cuePlay,"Stop transition preview");
            click(1029,649);settle();
            require(modal==Window::None&&doc.tracks.size()==count+2&&doc.tracks[0].clips[0].muted&&doc.tracks.back().output,"Create editable DJ tracks");
            press(ImGuiKey_Z,true);
            require(doc.tracks.size()==count&&!doc.tracks[0].clips[0].muted,"Undo AutoMix group");
        }
        press(ImGuiKey_F5);require(modal==Window::Reference,"Open reference bank with F5");
        press(ImGuiKey_Escape);
        press(ImGuiKey_R,true);
        require(modal==Window::Record,"Open recording setup");
        {
            require(SDL_GetCurrentAudioDriver()&&string(SDL_GetCurrentAudioDriver())=="dummy","Use only the dummy driver for capture tests");
            click(975,205);click(938,310);
            require(modal==Window::InputMatrix&&prefs.record.source==RecordSource::Multi,"Open multitrack input matrix");
            click(347,249);
            require(!draftInputs[0].armed,"Disarm an input row");
            press(ImGuiKey_Escape);
            require(modal==Window::Record&&doc.inputs[0].armed,"Cancel input layout changes");
            click(938,310);click(833,171);
            require(draftInputs[0].armed&&draftInputs[0].channel==0,"Assign available mono channels");
            draftInputs[1]={0,0,-6,false,true}; // one dummy source routed to both tracks
            for(int i=2;i<maxInputs;++i)draftInputs[i].armed=false;
            click(1058,249);click(1036,652);
            require(modal==Window::Record&&doc.inputs[1].armed&&doc.inputs[1].gain==-6&&listenInputs[0]&&!listenInputs[1],
                    "Apply two armed rows with independent gain and monitoring");
            const auto prior=doc.tracks.size();
            prefs.record.range=RecordSpan::Free;prefs.record.bars=0;
            press(ImGuiKey_F9);
            require(recorder.active()&&monitor.recording.inputs.size()==2,"Start multitrack capture from F9");
            auto timeout=now()+4;
            while(recorder.active()&&recorder.seconds()<.245&&now()<timeout){SDL_Delay(6);tick();}
            auto drawn=!incoming[0].empty()&&!incoming[1].empty();
            press(ImGuiKey_F9);settle();
            require(drawn&&!recorder.active()&&doc.tracks.size()==prior+2&&edit.multi(),"Both recording lanes refresh and select together");
            auto* a=doc.track(doc.inputs[0].track);auto* b=doc.track(doc.inputs[1].track);
            require(a&&b&&a!=b&&a->clips.size()==1&&b->clips.size()==1&&a->clips[0].start==b->clips[0].start&&
                a->clips[0].duration==b->clips[0].duration&&a->clips[0].src->count==b->clips[0].src->count,
                "Synchronized clips in two independent tracks");
            press(ImGuiKey_Z,true);
            require(doc.tracks.size()==prior&&doc.inputs[0].track==0&&doc.inputs[1].track==0,"Undo multitrack recording in one step");
            prefs.record={};
        }
        {
            press(ImGuiKey_O,true,true);
            require(modal==Window::MidiOut&&!outputEdit.tracks.empty(),"Open hardware routing");
            outputEdit.devices={{"MIDI fixture",1}};
            outputEdit.destinations[0]={"MIDI fixture",SyncMode::Clock,-2};
            outputEdit.tracks[0].port=0;outputEdit.first=0;
            click(654,198);
            require(outputEdit.enabled[0],"Enable MIDI bus in draft");
            click(1012,418);
            require(outputEdit.tracks[0].hardware,"Select external-only mode on the first track");
            press(ImGuiKey_Enter);
            require(modal==Window::None&&transport.midiOutput(0).open&&doc.tracks[0].midiOut.hardwareOnly,
                    "Apply MIDI routing to the test receiver");
            press(ImGuiKey_Z,true);
            require(doc.tracks[0].midiOut.port==-1&&transport.midiOutput(0).open,"Undo project route independently from local device");
            press(ImGuiKey_O,true,true);click(654,198);press(ImGuiKey_Enter);
            require(!transport.midiOutput(0).open,"Disconnect MIDI test receiver");
            prefs.midiOutputs={};
        }
        newDocument();testProject();tick();
        selectClip(doc.tracks[1].clips.front().id);
        press(ImGuiKey_H,true);settle();
        require(modal==Window::Repair&&bool(repair.image),"Open spectral editor for the selected clip");
        dragTo(425,292,851,372);
        require(repair.options.start>.1&&repair.options.end<current()->duration&&repair.options.low>0&&repair.options.high<23000,
                "Select a time and frequency rectangle");
        press(ImGuiKey_Space);settle();
        require(cuePlay&&repair.preview.after&&repair.preview.before,"Listen to spectral preview");
        click(668,650);
        require(repair.compare==2&&cuePlay,"Compare isolated spectral difference");
        press(ImGuiKey_Escape);
        require(modal==Window::None&&!cuePlay,"Close spectral editor and stop audition");
        selectClip(doc.tracks[0].clips.front().id);
        edit.a=.125;edit.b=.315;
        prefs.record.source=RecordSource::Master;prefs.record.range=RecordSpan::Punch;
        const auto count=doc.tracks.size();
        press(ImGuiKey_F9);
        auto until=now()+4;
        while(recorder.active()&&now()<until){SDL_Delay(8);tick();}
        settle();
        require(!recorder.active()&&doc.tracks.size()==count+1&&track()&&track()->mute&&current()&&
                current()->src&&std::abs(current()->duration-.19)<1./doc.rate&&current()->start==.125,
                "Record exactly the master punch to a new muted channel");
        prefs.record.range=RecordSpan::Loop;edit.a=.25;edit.b=.39;
        press(ImGuiKey_F9);
        until=now()+4;
        while(recorder.active()&&transport.timeline()<.61&&now()<until){SDL_Delay(7);tick();}
        press(ImGuiKey_F9);settle();
        require(track()&&current()&&track()->takes.size()>=3&&std::abs(current()->duration-.14)<1./doc.rate,
                "Loop recording keeps partial takes and selects a complete pass");
        press(ImGuiKey_R,true,true);
        require(modal==Window::Takes,"Open comp editor");
        takes.snap=false;
        dragTo(528,329,756,329);
        require(takes.b-takes.a>.025&&takes.b-takes.a<.1,"Drag a partial time range in the take lanes");
        press(ImGuiKey_Space);require(cuePlay,"Audition a take");
        press(ImGuiKey_Enter);
        require(!cuePlay&&track()->clips.size()==3&&track()->takes.size()>=3,"Promote a phrase into a comp");
        press(ImGuiKey_Escape);press(ImGuiKey_Z,true);
        require(track()->clips.size()==1,"Undo a comp edit");
        prefs.record={};
        {
            testProject();
            auto folder=paths.data/path("Проверка библиотеки");fs::create_directories(folder);
            auto file=folder/path("Проверка.wav");
            Writer testFile(file,{Format::Wav16,48000,false},96000);
            auto& in=*doc.tracks.front().clips.front().src;
            testFile.write({in.samples,96000});testFile.finish();
            browse(folder);
            auto waitBrowser=[&]{
                double until=now()+8;
                do{tick();if(now()>until)throw Error("Library timeout");}while(catalog.reader.listing()||catalog.reader.loading());
                tick();
            };
            waitBrowser();
            require(catalog.visible.size()==1&&listing.front().file==file,"Browse a Unicode media folder");
            play();tick();
            float itemY=catalog.rect.y+178+11;
            click(catalog.rect.x+23,itemY);
            waitBrowser();
            require(catalog.player.active()&&catalog.info.measured&&transport.playing()&&!cuePlay,"Preview a file without interrupting playback");
            press(ImGuiKey_Space);
            require(!catalog.player.active()&&transport.playing(),"Space stops focused preview only");
            click(catalog.rect.right()-24,itemY);
            require(prefs.browser.find(listing.front().key()),"Star a media item");
            pause();
            auto before=doc.tracks.size();
            int clips=int(doc.tracks[0].clips.size());
            dragTo(catalog.rect.x+81,itemY,laneArea.x+64,laneArea.y+16);
            settle();
            require(doc.tracks.size()==before&&int(doc.tracks.front().clips.size())==clips+1,"Drag a library file to an existing track");
            libraryPage(2);tick();
            require(catalog.visible.size()>=48,"Browse built-in devices and patches");
            click(catalog.rect.x+79,catalog.rect.y+145+13);
            press(ImGuiKey_Enter);
            require(effect()&&effect()->type==Fx::Eq,"Insert a library device with Enter");
            toggleBrowser();tick();
        }
        {
            testProject();tabId=Tab::Devices;focusBus(0);
            doc.master.fx[1]=Slot(Fx::Spectral);focusFx(doc.master.fx[1].id);tick();tick();
            click(1070,499);require(spectralPage==1,"Spectral detector tab");
            dragTo(720,580,783,596);
            require(effect()&&effect()->p[10]>100&&effect()->p[10]<2400&&std::abs(effect()->p[11])>1,"Spectral emphasis node");
            auto beforeQ=effect()->p[12];io.AddMouseWheelEvent(0,2);tick();tick();
            require(effect()->p[12]>beforeQ,"Change spectral focus width");
            click(564,499);require(menuOpen(),"Spectral resolution choices");
            press(ImGuiKey_Escape);
            move(761,463);button(true);require(deviceSolo==AuditionMode::Difference,"Hold delta for the selected device");
            send(ImGuiMod_Shift,true);require(deviceSolo==AuditionMode::Input,"Shift for device input");
            send(ImGuiMod_Shift,false);send(ImGuiMod_Alt,true);require(deviceSolo==AuditionMode::Output,"Alt for device output");
            button(false);send(ImGuiMod_Alt,false);require(deviceSolo==AuditionMode::Mix,"Release restores mix");
            spectralPage=0;
            doc.master.fx[1]=Slot(Fx::Limiter);focusFx(doc.master.fx[1].id);tick();tick();
            click(1062,499);require(limiterPage==1,"Limiter character tab");
            click(485,499);require(effect()&&effect()->p[10]>.5f,"Mid/Side limiter");
            click(404,499);require(effect()&&effect()->p[4]<.5f,"Toggle True Peak protection");
            click(404,499);require(effect()&&effect()->p[4]>.5f,"Restore True Peak protection");
            float oldBlend=effect()->p[11];
            dragTo(749,695,749,650);
            require(effect()&&effect()->p[11]>oldBlend,"Soft clip blend");
            press(ImGuiKey_Z,true);tick();
            require(effect()&&effect()->p[11]==oldBlend,"Undo limiting character change");
            click(275,498);require(menuOpen(),"Limiter presets");
            press(ImGuiKey_Escape);limiterPage=0;
            doc.master.fx[1]=Slot(Fx::Convolution);focusFx(doc.master.fx[1].id);tick();tick();
            dragTo(301,559,648,562);
            require(effect()&&effect()->impulse&&effect()->impulse->end>effect()->impulse->start,"Trim a convolution response");
            click(882,498);
            require(effect()->impulse->reverse,"Reverse the impulse");
            press(ImGuiKey_Z,true);tick();
            require(effect()&&effect()->impulse&&!effect()->impulse->reverse,"Undo impulse reversal");
            doc.master.fx[1]=Slot(Fx::Echo);focusFx(doc.master.fx[1].id);tick();
            click(487,500);
            require(effect()&&effect()->p[15]==1,"Link the echo time");
            click(1046,596);
            require(spaceView.color,"Open echo modulation controls");
            testProject();tabId=Tab::Spectrum;
            spectrumSource=doc.tracks.front().id;spectrumOther=doc.tracks[1].id;
            play();tick();move(430,555);io.AddMouseWheelEvent(0,3);tick();tick();
            require(spectrumTo-spectrumFrom<.7&&meters.traceId==spectrumSource&&meters.otherId==spectrumOther,"Zoom on two live spectrum feeds");
            send(ImGuiMod_Alt,true);button(true);move(750,551);
            require(auditionHz>20&&auditionHz<20000,"Independently audition a monitor band");
            button(false);send(ImGuiMod_Alt,false);
            require(auditionHz==0,"Release spectrum audition");
            pause();newDocument();
            english=prefs.english=false;
            press(ImGuiKey_K,true);tick();
            require(modal==Window::Commands&&commands.matches.size()>100,"Command search");
            io.AddInputCharactersUTF8("AutoMix");tick();tick();
            require(!commands.matches.empty()&&commands.items[commands.matches[0]].action.key=="F12","Find English command in Russian UI");
            press(ImGuiKey_Enter);settle();
            require(modal==Window::AutoMix,"Activate a search result");
            press(ImGuiKey_Escape);
            press(ImGuiKey_N,true,true);
            require(modal==Window::Templates&&starter.layout&&starter.layout->master.macros.mappings.size()==4,
                "Project templates and mastering preview");
            press(ImGuiKey_DownArrow);press(ImGuiKey_Enter);
            require(modal==Window::None&&doc.tracks.size()==3&&tabId==Tab::Steps&&monitor.armed==doc.tracks.front().id,
                "Open drums and bass with an empty step grid");
            auto saved=storeTemplate(doc,paths,"Тестовый шаблон",true);
            newDocument();load(saved);settle();
            require(document.empty()&&doc.tracks.size()==3&&doc.tracks.front().clips.size()==1&&fs::is_regular_file(saved),
                "Open a user template as an untitled project");
        }
        if(!video.empty()){
            newDocument();
            receive({video});settle();
            require(doc.tracks.size()==1&&current()&&current()->src&&current()->duration>.1&&isVideo(current()->file),"Import first audio stream of dropped video");
            if(current()->duration>1){
                importReferences({video,video});settle();
                require(doc.references[0].src&&doc.references[1].src&&doc.references[0].analysis,"Analyze two reference slots");
                press(ImGuiKey_2);require(doc.referenceIndex==1,"Switch reference by number");
                dragTo(315,271,797,271);settle();
                require(doc.ref().region()&&std::abs(doc.ref().analysis->wet.seconds-doc.ref().length())<.001,"Analyze a reference region");
                press(ImGuiKey_Escape);
            }
            document=fs::absolute(screenshotDir/path("QA - Проба.mlab"));save();settle();
            require(fs::is_regular_file(document)&&!dirty,"Write UTF-8 project");
            auto name=document;
            newDocument();load(name);settle();
            require(modal==Window::None&&current()&&current()->src,"Reopen and relink video");
        }
        move(-100,-100);paint(1,1366,768);screenshot("selftest");
        newDocument();testProject();tick();
        {
            vector<Frame> test(doc.rate*2);
            for(size_t i=0;i<test.size();++i){
                auto v=.15f*float(std::sin(i*2*pi*449.7/doc.rate));
                test[i]={v,v};
            }
            auto& first=doc.tracks.front().clips.front();
            first=Clip::audio(Source::fromPCM(std::move(test),doc.rate));
            edit.clip=first.id;edit.track=doc.tracks.front().id;
            press(ImGuiKey_W,true,true);settle();
            require(modal==Window::Tune&&tune.study&&tune.study->map.notes.size()==1,"Detect a monophonic signal");
            press(ImGuiKey_UpArrow);
            require(tune.study->map.notes[0].manual&&tune.study->map.notes[0].target==70,"Raise the detected pitch");
            press(ImGuiKey_Z,true);
            require(!tune.study->map.notes[0].manual&&tune.study->map.notes[0].target==69,"Undo local tuning edit");
            tune.head=1;press(ImGuiKey_S);
            require(tune.study->map.notes.size()==2,"Split a detected note");
            press(ImGuiKey_LeftArrow);press(ImGuiKey_J);
            require(tune.study->map.notes.size()==1,"Join detected notes");
            press(ImGuiKey_Space);settle();
            require(modal==Window::Tune&&cuePlay&&tune.preview.after,"Preview tuned samples");
            press(ImGuiKey_D);require(tune.compare==2,"Monitor pitch difference");
            press(ImGuiKey_Space);click(1079,653);settle();
            require(current()&&current()->tuning&&modal==Window::None,"Render new file and preserve linked original");
            press(ImGuiKey_W,true,true);settle();
            require(modal==Window::Tune&&tune.study&&tune.study->map.notes.size()==1,"Reopen pitch editor");
            auto size=doc.tracks.size();
            click(841,653);
            require(doc.tracks.size()==size+1&&current()->midi&&current()->notes[0].key==69&&track()->mute,"Extract editable MIDI on a muted track");
        }
        newDocument();testProject();tick();
        edit.a=0;edit.b=3;edit.track=doc.tracks.front().id;
        send(ImGuiMod_Alt,true);press(ImGuiKey_R,true);send(ImGuiMod_Alt,false);
        require(modal==Window::Rider&&rider.scope==1,"Open the fader analysis on a selection");
        click(1160,123);settle();
        require(modal==Window::Rider&&rider.draft&&rider.draft->ready(),"Analyze post-fader signal");
        auto adjusted=rider.channel;
        click(157,701);SDL_Delay(55);tick();
        require(cuePlay&&transport.playing()&&!doc.bus(adjusted)->lane(Target::Trim),"Listen without writing gain");
        click(261,703);
        require(cuePlay&&!rider.after,"Switch to the original while looping");
        click(376,702);click(476,701);
        require(cuePlay&&rider.after&&rider.solo,"Preview only the processed source");
        click(1154,704);
        require(modal==Window::None&&!cuePlay&&automation&&doc.bus(adjusted)->lane(Target::Trim)&&
                envelopes[adjusted].target==Target::Trim,"Commit gain trim as an editable lane");
        press(ImGuiKey_Z,true);
        require(!doc.bus(adjusted)->lane(Target::Trim),"Undo a complete gain pass");
        newDocument();testProject();tick();
        send(ImGuiMod_Alt,true);press(ImGuiKey_S,true);send(ImGuiMod_Alt,false);
        require(modal==Window::Sends&&doc.returns.size()==2,"Open the return matrix by shortcut");
        click(1188,116);click(1130,156);
        require(doc.returns.size()==3&&auxIndex==2,"Create an empty return");
        dragTo(1110,237,1110,190);
        require(auxSource==doc.tracks[0].id&&doc.tracks[0].sends[2].amount>.035f,"Drag the new send level");
        click(145,702);
        require(doc.tracks[0].sends[2].pre,"Set matrix pre-fader");
        click(1110,237,1);
        require(doc.tracks[0].sends[2].mute,"Mute one send from the grid");
        click(1110,237,1);click(1137,195);
        require(doc.returns[2].solo&&!doc.tracks[0].sends[2].mute,"Isolate the wet return");
        click(1003,117);require(!doc.returns[2].solo,"Reset wet return solo");
        click(546,702);
        require(automation&&envelopes[doc.tracks[0].id].target==Target::SendC&&modal==Window::None,"Jump to send C automation");
        newDocument();testProject();tick();
        press(ImGuiKey_H,true,true);
        require(modal==Window::Settings&&settingsPage==6,"Monitoring preferences shortcut");
        press(ImGuiKey_Escape);
        auto savedDevice=prefs.audio;
        prefs.audio.output="Dummy layout";prefs.audio.cuePair=1;
        showCross();tick();click(77,654);
        require(monitor.pfl.size()==1&&monitor.pfl[0]==doc.tracks[0].id,"Route track to Cue only");
        send(ImGuiMod_Shift,true);click(215,654);send(ImGuiMod_Shift,false);
        require(monitor.pfl.size()==2,"Add a second track to Cue with Shift");
        assignPFL(0);prefs.audio=savedDevice;
        newDocument();testProject();tick();press(ImGuiKey_X,true,true);
        require(expand&&tabId==Tab::Mixer,"Open the crossfader in the mixer");
        click(41,328);require(doc.tracks[0].crossGroup==-1,"Assign a track to side A");
        click(34,231);require(doc.tracks[0].sends[0].pre,"Set independent pre-fader send");
        dragTo(511,706,814,706);
        require(doc.master.crossfade>.4f,"Change crossfade blend");
        press(ImGuiKey_Z,true);require(doc.master.crossfade==0,"Undo the whole crossfader gesture");
        play();tick();click(1037,706);require(crossWrite,"Enable crossfader automation writing");
        dragTo(529,705,784,705);pause();
        auto* xf=doc.master.lane(Target::Crossfade);
        require(xf&&!xf->points.empty(),"Write a crossfade without opening an input");
        click(1105,706);
        require(automation&&!expand&&envelopes[doc.master.id].target==Target::Crossfade,"Jump to crossfader automation");
        newDocument();testProject();tick();
        {
            auto& a=doc.tracks[0];auto& b=doc.tracks[1];
            b.clips={a.clips[0]};b.clips.front().id=newId();b.clips.front().start=239./doc.rate;
            b.fx={Fx::Utility};b.fx[0].p[1]=b.fx[0].p[2]=1;b.fx[0].p[4]=0;
            edit.a=0;edit.b=2;edit.track=b.id;edit.clip=b.clips.front().id;
            press(ImGuiKey_F,true,true);
            require(modal==Window::Phase&&alignment.target==b.id&&alignment.reference==a.id,"Choose reference and target");
            click(929,279);settle();
            require(modal==Window::Phase&&alignment.result&&alignment.result->confident&&
                alignment.flip&&std::abs(alignment.delay*.001*doc.rate+239)<.01,"Detect inverted delayed track");
            press(ImGuiKey_Space);settle();
            require(cuePlay&&alignment.audio.after,"Audition aligned pair");
            press(ImGuiKey_A);require(alignment.listen==0&&cuePlay,"Switch to original timing");
            press(ImGuiKey_Space);press(ImGuiKey_RightArrow);
            require(!cuePlay&&std::abs(alignment.delay*.001*doc.rate+238)<.01,"Adjust track by one sample");
            click(1079,657);tick();
            require(modal==Window::None&&b.invert&&std::abs(b.trackDelay*.001*doc.rate+238)<.01&&b.clips[0].start==239./doc.rate,"Apply offset without moving clips");
            press(ImGuiKey_Z,true);
            require(doc.tracks[1].trackDelay==0&&!doc.tracks[1].invert,"Undo track alignment");
        }
        newDocument();testProject();tick();focusBus(0);focusFx(doc.master.fx[1].id);
        press(ImGuiKey_K,true,true);
        require(modal==Window::Parallel&&effect()&&effect()->split,"Open parallel rack from keyboard");
        click(392,367);
        require(effect()->p[split::part(1)+split::Solo]>.5f,"Solo branch B");
        click(625,491);
        auto root=effect()->id;
        require(parallel.selected&&findSlot(bus().fx,parallel.selected)->parent==root,"Route serial device into chain A");
        click(320,491);require(modal==Window::None,"Open routed effect");
        focusFx(root);press(ImGuiKey_K,true,true);parallelPreset(2);tick();
        dragTo(852,276,888,276);
        require(effect()->split->cuts[0]>220,"Drag FIR crossover between ranges");
        parallelPreset(3);tick();
        dragTo(835,309,884,309);
        require(parallel.lane==1&&effect()->p[split::part(1)+split::First]>39,"Move overlapping selector zone");
        press(ImGuiKey_Escape);
        newDocument();testProject();tick();
        {
            using namespace surface;
            auto before=prefs.controls;prefs.controls={};
            send(ImGuiMod_Alt,true);press(ImGuiKey_K,true);send(ImGuiMod_Alt,false);
            require(modal==Window::Surface,"Open MIDI and key mapping");
            click(674,192);press(ImGuiKey_3);
            require(!desk.learn&&desk.draft.source==surface::Input{Kind::Key,3,0},"Learn computer key");
            click(988,628);
            auto& profile=prefs.controls;
            require(profile.enabled&&profile.items.size()==1,"Enable first keyboard mapping");
            click(674,192);midiEvent({0,176,19,80});tick();
            require(!desk.learn&&desk.draft.source.number==19,"Learn MIDI fader");
            click(843,628);
            require(profile.items.size()==9&&profile.items.back().index==7,"Assign eight contiguous CCs");
            press(ImGuiKey_Escape);
            require(modal==Window::None,"Return from MIDI mapping");
            press(ImGuiKey_3);require(transport.playing(),"Start playback with a mapped key");
            press(ImGuiKey_3);require(!transport.playing(),"Pause with a mapped key");
            auto& first=doc.tracks.front();auto saved=first.volume;
            midiEvent({0,176,19,4});
            require(first.volume==saved&&first.lanes.front().enabled,"Avoid jumps before pickup");
            midiEvent({0,176,19,122});
            require(first.volume>6&&!first.lanes.front().enabled,"Pick up an automated track and move fader");
            press(ImGuiKey_Z,true);
            require(doc.tracks.front().volume==saved&&doc.tracks.front().lanes.front().enabled,"Undo hardware fader move and automation override");
            profile.set({{Kind::Note,54,10},Command::Scene,Place::Bank,0,1});
            profile.set({{Kind::CC,99,10},Command::Mute,Place::Bank,1});
            profile.set({{Kind::CC,100,10},Command::Forward});
            midiEvent({0,153,54,73});
            require(!monitor.session.empty()&&transport.playing()&&monitor.session.front().clip==doc.tracks.front().sceneAt(1)->id,
                    "Launch scene with a hardware pad");
            midiEvent({0,137,54,31});stop();
            midiEvent({0,185,99,121});midiEvent({0,185,99,127});
            require(doc.tracks[1].mute,"Toggle mute on one rising CC edge");
            midiEvent({0,185,99,0});midiEvent({0,185,99,66});
            require(!doc.tracks[1].mute,"Retrigger after releasing CC");
            midiEvent({0,185,100,127});require(desk.page==1,"Page by eight channels");
            profile=before;stop();newDocument();testProject();tick();
        }
        {
            edit.a=.55;edit.b=3.55;
            auto id=doc.tracks.front().id;
            auto baseTrim=doc.tracks.front().trim;
            send(ImGuiMod_Alt,true);press(ImGuiKey_G,true);send(ImGuiMod_Alt,false);settle();tick();
            require(modal==Window::Balance&&balancing.study&&balancing.serial==revision&&balancing.scope==1&&
                    std::abs(balancing.study->master.wet.seconds-3)<.001&&balancing.plan.count>0,"Single-pass mix assistant for time selection");
            click(134,203);
            require(balancing.config.exclude.contains(id)&&doc.track(id)->trim==baseTrim,"Protect channel without editing the project");
            click(134,203);click(1058,115);settle();tick();
            require(modal==Window::Balance&&balancing.verified&&balancing.verified->valid(),"Verify adjusted master through DSP");
            click(206,246);tick();
            require(balancing.verified&&balancing.selected==1,"Inspect another channel without invalidating A/B");
            press(ImGuiKey_Space);tick();
            require(cuePlay&&transport.playing(),"Audition adjusted levels");
            click(265,704);tick();
            require(!balancing.after&&cuePlay,"Switch to the source during playback");
            click(360,705);tick();
            require(balancing.after&&cuePlay,"Restore the proposal during playback");
            press(ImGuiKey_Space);tick();
            auto saved=revision;
            dragTo(1110,369,1140,369);
            require(!cuePlay&&!balancing.verified&&revision==saved&&balancing.config.strength!=55,"Edit amount without project changes and invalidate B");
            auto delta=balancing.plan.moves[0].db;
            require(std::abs(delta)>.005,"Change in channel 1");
            click(1164,705);tick();
            require(modal==Window::None&&std::abs(doc.track(id)->trim-(baseTrim+delta))<.001,"Commit gain staging from the dialog");
            press(ImGuiKey_Z,true);
            require(doc.track(id)->trim==baseTrim,"Undo all mix adjustments at once");
            stop();newDocument();testProject();tick();
        }
        press(ImGuiKey_Y,true,true);
        require(modal==Window::Control&&testControlLink().empty(),"Open AI & Scripts with access disabled");
        click(327,315);
        verifyControl(tick,log);tick();
        auto sizeBefore=doc.master.fx.size();
        click(621,595);settle();
        require(modal==Window::Control&&doc.master.fx.size()==sizeBefore,"Check a manual JSON script without connecting");
        click(1021,595);settle();
        require(modal==Window::Control&&doc.master.fx.size()==sizeBefore+1,"Run native script editor with external access off");
        press(ImGuiKey_Escape);press(ImGuiKey_Z,true);
        require(doc.master.fx.size()==sizeBefore,"Undo the manual script");
        testProject();band=3;tick();tick();
        {
            auto openPass=[&]{send(ImGuiMod_Alt,true);press(ImGuiKey_A,true);send(ImGuiMod_Alt,false);};
            openPass();require(modal==Window::Writer,"Open touch and latch controls");
            click(694,201);require(writer.settings.mode==WriteMode::Touch,"Arm Touch without recording audio");
            click(1050,639);
            require(transport.playing()&&modal==Window::None&&!recording(),"Audition and write with microphone off");
            auto from=cursor;
            auto id=effect()->id;
            move(942,696);button(true);move(942,686);SDL_Delay(50);move(942,671);
            require(!writer.active.empty(),"Capture an EQ gain gesture");
            button(false);SDL_Delay(80);tick();tick();
            auto* lane=doc.master.lane(Target::Parameter,id,19);
            require(lane&&lane->enabled&&lane->points.size()>=4&&writer.active.empty(),"Touch returns to the previous EQ curve");
            require(std::abs(lane->at(from-.5,0)+1.2f)<.05f&&std::abs(lane->at(cursor+.5,0)+1.2f)<.05f,
                    "Retain EQ levels outside the written region");
            pause();press(ImGuiKey_Z,true);
            require(!doc.master.lane(Target::Parameter,id,19),"Undo gesture and automation together");
            openPass();click(983,205);click(1038,636);
            require(writer.settings.mode==WriteMode::Latch&&transport.playing(),"Start latch playback");
            auto first=doc.tracks.front().id;
            auto curve=*doc.tracks.front().lane(Target::Volume);
            move(137,231);button(true);move(137,262);button(false);SDL_Delay(100);tick();
            require(!writer.active.empty()&&writer.lastBus==first&&writer.last.target==Target::Volume,
                    "Latch a track fader after releasing it");
            auto mark=writer.before;
            auto ending=writer.active.back().take.value();
            SDL_Delay(90);tick();pause();
            auto* after=doc.tracks.front().lane(Target::Volume);
            require(writer.active.empty()&&writer.after>mark+.09&&std::abs(after->at(mark+.08,0)-ending)<.02,
                    "Latch extends to pause");
            require(std::abs(after->at(writer.after+.5,0)-curve.at(writer.after+.5,0))<.001f,"Latch protects later points");
            press(ImGuiKey_Z,true);
            writeWatch();
            require(!reading(doc.master.volume)&&std::abs(reading(doc.tracks.front().volume)-doc.tracks.front().volume)<.05,
                    "Base fader restored after stopping outside automation view");
            automation=true;writeWatch();
            require(std::abs(reading(doc.tracks.front().volume)-curve.at(cursor,0))<.001,"Animated fader follows the active curve");
            automation=false;
            edit.a=0;edit.b=1;writer.settings.punch=true;play();tick();
            require(!writeReady(),"Selection punch prevents writing outside range");
            auto* cc=doc.tracks.front().lane(Target::Volume);
            cc->midiCC=22;cc->midiChannel=1;
            auto origin=doc.tracks.front().volume;
            midiEvent({0,176,22,10});
            require(cc->enabled&&cc->points.shares(curve.points)&&doc.tracks.front().volume==origin,
                    "CC outside punch leaves automation active and intact");
            auto saved=prefs.controls;prefs.controls={};
            prefs.controls.enabled=true;
            prefs.controls.set({{surface::Kind::CC,43,1},surface::Command::Pan,surface::Place::Bank,0,0,surface::Mode::Direct});
            midiEvent({0,176,43,126});
            require(doc.tracks.front().pan==0,"Mapped fader respects punch");
            writer.settings.punch=false;
            midiEvent({0,176,43,126});tick();
            require(doc.tracks.front().lane(Target::Pan)&&doc.tracks.front().pan>.9f,"Mapped fader writes during playback");
            prefs.controls=saved;
            pause();setWriteMode(WriteMode::Read);
        }
        testProject();meters.frozen=false;play();tick();
        press(ImGuiKey_B,true,true);
        require(modal==Window::Performance,"Open performance monitor");
        auto last=now()+2;
        while(!dsp.blocks&&now()<last)tick();
        require(dsp.blocks&&dsp.rows.contains(doc.master.id)&&dsp.total.cost>0,"Measure DSP time during playback");
        click(406,311);require(dsp.effects,"Inspect individual device costs");
        click(842,315);require(menuOpen(),"Open DSP thread options");
        click(864,386);
        require(!menuOpen()&&prefs.audio.threads==1&&dsp.effects&&transport.playing(),"Limit DSP to one thread while playing");
        last=now()+2;while((!dsp.blocks||dsp.workers!=1)&&now()<last)tick();
        require(dsp.blocks&&dsp.workers==1,"Serial block reported by the mixer");
        click(842,315);click(864,355);
        require(!menuOpen()&&!prefs.audio.threads&&transport.playing(),"Return to automatic scheduling");
        click(969,311);int saved=dsp.blocks;tick();tick();
        require(dsp.hold&&dsp.blocks==saved,"Pause profiling without stopping playback");
        press(ImGuiKey_Escape);stop();play();tick();
        for(bool power:{false,true}){
            prefs.eco=power;
            for(Tab page:{Tab::Devices,Tab::Spectrogram,Tab::Mixer}){
                tabId=page;tick();tick();
                std::array<double,50> costs{};
                for(auto& d:costs){auto t=now();tick();d=1000*(now()-t);}
                std::sort(costs.begin(),costs.end());
                log+=fmt("1366x768, %s, %s, median %.2f ms, p95 %.2f ms\n",power?"Eco":"Normal",
                    page==Tab::Devices?"EQ":page==Tab::Spectrogram?"Spectrogram":"Mixer",costs[25],costs[47]);
            }
        }
        stop();
        log+="All checks passed.\n";
        saveText(file,log);
        return 0;
    } catch(const std::exception& e){
        try{
            log+=string(e.what())+"\n";
            log+=fmt("Mouse %.1f, %.1f; modal %d; selected %llu\n",mouse.x,mouse.y,int(modal),(unsigned long long)selectedSlot);
            saveText(file,log);
            screenshot("failure");
        }catch(...){}
        return 1;
    }
}
}
