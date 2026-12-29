#include "studio.hpp"
#include "cadence_probe.hpp"
#include "display_mode.hpp"
#include "audio/instruments.hpp"
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>

namespace ml::ui {
#ifndef __APPLE__
static SDL_HitTestResult SDLCALL hitTest(SDL_Window* w,const SDL_Point* pt,void* context){
    int width{},height{};
    SDL_GetWindowSize(w,&width,&height);
    int x=pt->x,y=pt->y;
    if(!(SDL_GetWindowFlags(w)&(SDL_WINDOW_MAXIMIZED|SDL_WINDOW_FULLSCREEN))){
        if(y<5)return x<8?SDL_HITTEST_RESIZE_TOPLEFT:x>=width-8?SDL_HITTEST_RESIZE_TOPRIGHT:SDL_HITTEST_RESIZE_TOP;
        if(y>=height-5)return x<8?SDL_HITTEST_RESIZE_BOTTOMLEFT:x>=width-8?SDL_HITTEST_RESIZE_BOTTOMRIGHT:SDL_HITTEST_RESIZE_BOTTOM;
        if(x<5)return SDL_HITTEST_RESIZE_LEFT;
        if(x>=width-5)return SDL_HITTEST_RESIZE_RIGHT;
    }
    return static_cast<Studio*>(context)->draggable(float(x),float(y))?SDL_HITTEST_DRAGGABLE:SDL_HITTEST_NORMAL;
}
#endif
bool Studio::draggable(float x,float y)const{
    if(!canDrag||display::fullscreen(window))return false;
    int w,h;SDL_GetWindowSize(window,&w,&h);
    x*=W/std::max(1,w);y*=H/std::max(1,h);
    return y<39&&(x<152||(x>624&&x<titleDragEnd));
}
Studio::Studio(Paths p,SDL_Window* w,SDL_Renderer* r,bool tests,Preferences initial,string loadError):
    window(w),renderer(r),backend(r),paths(std::move(p)),prefs(std::move(initial)),testing(tests){
    if(testing)paths.data=paths.cache/("ui-test-"+std::to_string(newId()));
    else if(!loadError.empty())message(std::move(loadError),true);
    english=prefs.english;
    backup=paths.data/"recovery.mlab";
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui_ImplSDL3_InitForSDLRenderer(window,renderer);
    ImGui_ImplSDLRenderer3_Init(renderer);
    loadFonts(paths.assets);
    if(backend.software)ImGui::GetStyle().AntiAliasedLinesUseTex=false;
    setProgramIcon();
#ifndef __APPLE__
    SDL_SetWindowHitTest(window,hitTest,this);
#endif
    liveNotes.fill(-1);hardwareKeys.fill(-1);
    if(!testing&&!prefs.midiInput.empty())try{midi.open(prefs.midiInput);}catch(const std::exception& e){message(e.what(),true);}
    grid=prefs.defaultGrid;
    monitor.gainDb=prefs.volume;
    transport.configure(prefs.audio);
    touch=[this](string change){rememberChange(std::move(change));};
    changed=[this]{updateProject();};
    exact=[this](string title,float v,std::function<void(float)> set){
        returnTo=modal;
        prompt(std::move(title),fmt("%.6g",v),[set=std::move(set)](string s){
            std::replace(s.begin(),s.end(),',','.');
            char* end=nullptr;float parsed=std::strtof(s.c_str(),&end);
            if(end==s.c_str()||*end||!std::isfinite(parsed))throw Error(tr("Введите число","Enter a number"));
            set(parsed);
        });
    };
    newDocument();
    if(!testing&&fs::is_regular_file(backup)){
        ask(tr("Восстановить проект?","Recover your project?"),tr("Найдена резервная копия последнего сеанса. Восстановленный проект можно сохранить под новым именем.","The last session has a recovery file. You can save the recovered project with a new name."),
            [this]{load(backup,true);},tr("Восстановить","Recover"),{},tr("Позже","Later"));
    }
}
Studio::~Studio(){
    cancel=true;
    if(worker.valid())worker.wait();
    controller.reset();
    transport.stop();
    renders.shutdown();
    if(!testing){
        try{savePrefs();}catch(...){}
        if(!dirty&&backedUp){std::error_code ec;fs::remove(backup,ec);}
    }
#ifndef __APPLE__
    SDL_SetWindowHitTest(window,nullptr,nullptr);
#endif
    if(spectrumTexture)SDL_DestroyTexture(spectrumTexture);
    ImGui_ImplSDLRenderer3_Shutdown();ImGui_ImplSDL3_Shutdown();ImGui::DestroyContext();
}
void Studio::setProgramIcon(){
    auto file=paths.assets/"masterlab.png";
    if(fs::is_regular_file(file))if(auto* surface=SDL_LoadPNG(utf8(file).c_str())){
        SDL_SetWindowIcon(window,surface);SDL_DestroySurface(surface);
    }
}
void Studio::requestQuit(){
    if(busy()){message(tr("Сначала завершите или отмените операцию","Finish or cancel the operation first"));return;}
    if(picker)return;
    if(recorder.active()||recordMidi){stop();return;}
    auto finish=[this]{abandon([this]{dirty=false;quit=true;});};
    if(renders.pending()||renders.observing()){
        ask(tr("Закрыть программу?","Quit the application?"),
            tr("Обработка папки остановится. Незавершённые задания экспорта будут отменены.",
               "Folder processing will stop. Unfinished background renders will be cancelled."),
            std::move(finish),tr("Выйти","Quit"));
    }else finish();
}
void Studio::message(string s,bool bad,double duration){
    notice=std::move(s);noticeEnd=now()+duration;noticeBad=bad;
}
void Studio::fail(string s){
    drag={};hideMenu();
    if(testing)throw Error(s);
    info(tr("Не удалось выполнить действие","Action failed"),std::move(s));
}
void Studio::show(Window next){
    if(next!=Window::Entry)returnTo=Window::None;
    dialogScroll=0;
    hideMenu();modal=next;nextFocus=true;live=false;drag={};
    if(lastKey>=0){key(lastKey,0);lastKey=-1;}
    if(next==Window::Settings){
        if(recording()){modal=Window::None;message(tr("Сначала завершите запись","End recording first"));return;}
        calibration={};drivers=card::names();refreshAudioList();
        if(!testing)ports=MidiPort::list();
    }
    if(next==Window::InputMatrix){
        if(recording()){modal=Window::None;return;}
        refreshAudioList();draftDevice=prefs.audio.inputName();
        draftInputs=doc.inputs;draftListen=listenInputs;
        returnTo=Window::Record;
    }
    if(next==Window::Effects){search[0]=0;fxScroll=0;effectCategory=0;}
    if(next==Window::Performance)dsp={};
    if(next==Window::Report)qcReset();
    if(next==Window::Export)initExport();
    if(next==Window::Presets){
        presetFiles.clear();
        std::error_code ec;
        for(auto& d:fs::directory_iterator(paths.data/"Presets",ec))if(ext(d.path())==".mlp")presetFiles.push_back(d.path());
        std::sort(presetFiles.begin(),presetFiles.end());
    }
}
void Studio::close(){
    if(modal==Window::Replay){stopCue();recall.index.reset();recall.clip=Clip{};}
    if(modal==Window::Imaging){
        imaging.analysis=StereoMeter{};
        meters.frozen=imaging.previousFreeze;
    }
    if(modal==Window::Patterns){stopCue();board.stroke=0;}
    if(modal==Window::Control)stopCue();
    if(modal==Window::Report){stopCue();qc={};}
    if(modal==Window::Envelope)shapeEdit={};
    if(modal==Window::Assistant){stopCue();assistant={};}
    if(modal==Window::AutoMix)stopCue();
    if(modal==Window::ClipCurves){stopCue();curveDraft={};}
    if(modal==Window::Fades){stopCue();fadeDraft={};}
    if(modal==Window::Links)links={};
    if(modal==Window::Expression){stopCue();fingersEdit={};}
    if(modal==Window::Conductor){stopCue();conductor={};}
    if(modal==Window::Motion){graphDirty=true;meters.motion.clear();}
    if(modal==Window::Macros&&learn.target==Target::Macro)learnBus=0;
    if(modal==Window::Templates)starter.layout.reset();
    if(modal==Window::Commands)commands={};
    if(modal==Window::Repair){stopCue();repair={};shownArt.reset();}
    if(modal==Window::Surface){desk.learn=false;desk.trackers={};savePrefs();}
    if(modal==Window::MidiOut)outputEdit={};
    if(modal==Window::Phase){stopCue();alignment={};}
    if(modal==Window::Balance){stopCue();balancing={};}
    if(modal==Window::Media){stopCue();filesView={};}
    if(modal==Window::Rider){stopCue();rider={};}
    if(modal==Window::Tune){stopCue();tune={};}
    if(modal==Window::Slice)stopCue();
    if(modal==Window::Zones){zoneStop();zones={};}
    if(modal==Window::Sampler&&monitor.audition)pause();
    if(modal==Window::Transform){
        if(transform.listen)stopCue();
        transform={};
    }
    if(modal==Window::Warp){
        stopCue();warp={};
    }
    if(modal==Window::Codec){
        stopCodec();codec={};codecHead=0;codecMode=0;
    }
    if(modal==Window::Reference)refDrag=false;
    if(modal==Window::Record||modal==Window::Queue)savePrefs();
    if(modal==Window::Takes&&takes.listen!=-2)stopCue();
    if(modal==Window::Settings){
        if(!prefs.audio.dual())monitor.pfl.clear();
        catalog.player.stop();catalog.requestPlay=false;
        transport.configure(prefs.audio);graphDirty=true;
        savePrefs();
    }
    auto parent=modal==Window::Path?std::exchange(pickerParent,Window::None):Window::None;
    if(modal==Window::Path)selected={};
    modal=std::exchange(returnTo,parent);hideMenu();drag={};live=false;
}
void Studio::ask(string title,string body,Action yes,string accept,Action no,string decline,Action other,string third){
    dialog={std::move(title),std::move(body),std::move(accept),std::move(decline),std::move(third),std::move(yes),std::move(no),std::move(other)};
    show(Window::Question);
}
void Studio::prompt(string title,string initial,std::function<void(string)> submit,string description){
    dialog={std::move(title),std::move(description)};dialog.submit=std::move(submit);
    std::snprintf(dialog.buffer,sizeof dialog.buffer,"%s",initial.c_str());
    show(Window::Entry);
}
void Studio::info(string title,string body){
    dialog={std::move(title),std::move(body)};show(Window::Info);
}
void Studio::job(string title,std::function<Action(const Progress&)> run,bool cancellable){
    if(recordMidi||recorder.active()){message(tr("Сначала завершите запись","Finish recording first"),true);return;}
    if(busy())throw Error(tr("Другой процесс ещё не завершён","Another job is still running"));
    close();progressValue=0;cancel=false;taskTitle=std::move(title);progressCancellable=cancellable;
    worker=std::async(std::launch::async,[this,run=std::move(run)]{
        return run([this](float value){if(cancel)throw Cancelled();progressValue=value;});
    });
}
void Studio::checkTasks(){
    if(worker.valid()&&worker.wait_for(std::chrono::milliseconds(0))==std::future_status::ready){
        try{if(auto action=worker.get())action();}
        catch(const Cancelled&){message(tr("Отменено","Cancelled"));}
    }
    if(picker&&picker->done){
        auto result=std::exchange(picker,{});
        if(!result->error.empty()){
            std::snprintf(manualPath,sizeof manualPath,"%s",result->initial.c_str());
            auto current=modal;
            pickerParent=returnTo;
            show(Window::Path);
            returnTo=current;
        }else if(!result->files.empty()){
            auto cb=std::move(selected);cb(std::move(result->files));
        }else selected={};
    }
    while(!actions.empty()&&!busy()&&!picker){
        auto f=std::move(actions.front());actions.pop_front();f();
    }
}
void Studio::dispatch(){
    checkTasks();
    if(controller)pollControl();
    pollRenders();
    browserTick();
    if(midi.ready()){
        if(!midi.active()){
            panic();midi.close();message(tr("MIDI-вход отключён","MIDI port disconnected"),true);
        }else{
            MidiEvent e;
            int limit=2048;
            while(limit-->0&&midi.read(e))midiEvent(e);
            if(midi.overflow()){panic();message(tr("Переполнение MIDI-входа","MIDI input overflow"),true);}
        }
    }
    for(size_t i=0;i<std::size(pianoKeys);++i)if(liveNotes[i]>=0&&(!keyboard||pianoKeys[i]==ImGuiKey_None||!ImGui::IsKeyDown(pianoKeys[i]))){
        key(liveNotes[i],0);liveNotes[i]=-1;
    }
    if(!down&&lastKey>=0){key(lastKey,0);lastKey=-1;}
    pluginEdits();
    if(!writer.active.empty())writeTick();
    if(graphDirty)publish();
    if(prunedRevision!=revision&&!busy()&&!down&&!picker&&modal==Window::None){
        prunedRevision=revision;
        transport.forgetIfStopped();
        if(auto release=history.unloadRemoved(doc)){
            job(tr("Освобождаю плагины","Unloading devices"),[this,release=std::move(release)](const Progress&){
                int lost=release();
                return [this,lost]{if(lost)message(tr("Состояние удалённого плагина недоступно","A removed plug-in could not save its state"),true);};
            },false);
        }
    }
    syncScope();
    VisualBlock samples;
    bool profiling=modal==Window::Performance&&!dsp.hold;
    transport.profile(profiling);
    while(transport.pop(samples)){
        if(profiling&&samples.times.count)dsp.add(samples.times,transport.glitches());
        if(modal==Window::Imaging&&!imaging.hold&&samples.source==imaging.source){
            auto& data=imaging.source?samples.after:samples.master;
            imaging.analysis.push({data.data(),size_t(samples.count)});
            imaging.serial+=samples.count;
        }
        meters.add(samples,clock);
    }
    if(meters.redrawAll){lastColumn=-1;meters.redrawAll=false;heat.pin=-1;}
    if(auto error=transport.error();!error.empty())message(error,true,7);
    bool playing=transport.playing();
    if(recorder.active()){
        RecordPeak bucket;
        while(recorder.pop(bucket)){
            auto& lane=incoming[bucket.lane];
            lane.push_back(bucket);
            if(lane.size()>360000/std::max<size_t>(1,monitor.recording.inputs.size()))lane.pop_front();
        }
    }
    if((recordMidi||recorder.active())&&(!playing||recorder.failed()||
       (!monitor.recording.loop&&monitor.recording.end>recordStart&&transport.timeline()>=monitor.recording.end)||
       (monitor.recording.loop&&transport.timeline()>=recordStart+(monitor.recording.end-recordStart)*takeLimit))){
        stop();playing=false;
    }
    if(wasPlaying&&!playing&&!recordMidi&&!recorder.active()){edit.cursor=pauseAt;liveRun=cuePlay=false;}
    if(monitor.audition&&noteStart.empty()&&!memberHeld()&&!memberPedal&&clock>previewUntil){
        auto* t=doc.track(monitor.armed);
        bool latch=previewUntil>0&&t&&!t->bypass&&std::any_of(t->fx.begin(),t->fx.end(),[](auto& m){
            return m.enabled&&m.type==Fx::Arp&&m.p[arp::Latch]>.5f;
        });
        if(!latch){transport.stop(false);monitor.audition=false;playing=wasPlaying=false;graphDirty=true;}
    }
    cursor=playing&&!monitor.audition&&!cuePlay?transport.position():edit.cursor;
    if(playing&&liveRun&&!monitor.audition&&!cuePlay&&!scenePlan.empty()){
        const double advance=.42+double(transport.latency()+std::max(transport.deviceBuffer()*2,prefs.audio.block*prefs.audio.periods))/doc.rate;
        if(scenePlan.advance(doc,cursor,cursor+advance,monitor.session,recordingSession?&sessionLog:nullptr))publish(true);
    }
    if(playing&&prefs.follow&&follow&&!session&&(cursor>=viewStart+span||cursor<viewStart))viewStart=std::max(0.,cursor-span*.08);
    wasPlaying=playing;
    meters.update(clock,dt,prefs.eco);
    if(!busy()&&!picker&&clock-lastPoll>.45){
        lastPoll=clock;
        for(int i=0;i<midiOutputCount;++i){
            auto status=transport.midiOutput(i);
            if(status.failed&&!midiFailures[i])message(fmt(tr("MIDI %c отключён. Переподключите в Ctrl + Shift + O","MIDI %c failed. Reconnect in Ctrl + Shift + O"),'A'+i),true,9);
            midiFailures[i]=status.failed;
        }
        doc.eachBus([this](Bus& b){
            for(auto& fx:b.fx)if(fx.plugin){
                auto [it,inserted]=pluginChanges.try_emplace(fx.id,fx.plugin->revision());
                if(!inserted&&it->second!=fx.plugin->revision()){
                    it->second=fx.plugin->revision();refreshParams=true;graphDirty=true;
                    dirty=true;++revision;lastChange=clock;
                }
            }
        });
    }
    if(!busy()&&!picker&&!testing&&!down&&modal==Window::None&&prefs.autosave&&dirty&&lastBackup!=revision&&clock-lastChange>2&&clock-lastWrite>prefs.historyMinutes*60)
        backupNow();
}
void Studio::paint(float scale,int w,int h){
    SDL_SetRenderScale(renderer,scale,scale);
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    auto& io=ImGui::GetIO();
    io.DisplaySize={w/scale,h/scale};io.DisplayFramebufferScale={scale,scale};
    int sw,sh;SDL_GetWindowSize(window,&sw,&sh);
    if(!testing&&(SDL_GetMouseFocus()==window||SDL_GetMouseState(nullptr,nullptr))){
        float x,y;SDL_GetMouseState(&x,&y);
        io.AddMousePosEvent(x*w/(scale*sw),y*h/(scale*sh));
    }else if(testing&&!testingInput)io.AddMousePosEvent(-100,-100);
    ImGui::NewFrame();
    beginCanvas(io.DisplaySize.x,io.DisplaySize.y,prefs.theme);
    hints=prefs.showHints;
    int clipDepth=dl->_ClipRectStack.Size;
    try{
        dispatch();
        live=modal==Window::None&&!menuOpen()&&!busy()&&!picker;
        canDrag=live;
        if(live)shortcuts();
        auditionHz=0;deviceSolo=AuditionMode::Mix;
        Id linkedSlot=0;std::array<float,maxParams> linkedValues;float wet=0;
        if(tabId==Tab::Devices&&(modal==Window::None||modal==Window::Parallel||(modal==Window::Entry&&(returnTo==Window::None||returnTo==Window::Parallel)))
           &&(!bus().macros.mappings.empty()||(effect()&&effect()->assisted))){
            if(auto* slot=effect()){
                linkedSlot=slot->id;linkedValues=slot->p;wet=slot->mix;
            }
        }
        writeWatch();
        frame();
        transport.listenBand(live?auditionHz:0,auditionQ);
        transport.listenDevice(selectedSlot,live&&!recording()?deviceSolo:AuditionMode::Mix);
        if(modal!=Window::None)modalPanel();
        if(busy())progressPanel();
        drawMenu();
        if(linkedSlot&&selectedSlot==linkedSlot&&tabId==Tab::Devices&&(modal==Window::None||modal==Window::Parallel))
            reflectMappedEdits(linkedSlot,linkedValues,wet);
        writeChanges();
        notifyPanel();
    }catch(const std::exception& e){
        while(dl->_ClipRectStack.Size>clipDepth)dl->PopClipRect();
        if(testing)throw;
        fail(e.what());
    }
    endCanvas();
    ImGui::Render();
    SDL_SetRenderDrawColor(renderer,12,15,20,255);
    SDL_RenderClear(renderer);
    backend.render(ImGui::GetDrawData(),w,h,scale,spectrumTexture);
}
int Studio::run(int argc,char** argv){
    if(testing)screenshotDir=argc>2?path(argv[2]):fs::current_path()/"screens";
    else {
        int startup=prefs.startupView;
        Files start;
        for(int i=1;i<argc;++i){
            if(int mode=display::option(argv[i]);mode>=0)startup=mode;
            else if(fs::exists(path(argv[i])))start.push_back(fs::absolute(path(argv[i])));
        }
        if(!display::show(window,startup))throw Error(SDL_GetError());
        if(!start.empty()&&modal==Window::None)defer([this,files=std::move(start)]{receive(files);});
    }
    Files drop;V where;
    int capture=0;
    if(testing&&argc>5)capture=std::max(0,std::atoi(argv[5]));
    int first=capture,limit=testing?(argc>6?std::atoi(argv[6]):17):0;
    CadenceProbe probe;
    if(testing){
        fs::create_directories(screenshotDir);
        if(string_view(argv[1])=="--snapshot")setScreenshot(first);
        else if(SDL_getenv("MASTERLAB_TEST_CADENCE")){
            testingInput=true;testProject();prefs.adaptive=false;prefs.fps=60;
            probe.begin(window,renderer,screenshotDir);play();
        }else return selfTest(argc>3?path(argv[3]):Path{});
    }
    float scale=1,rx=1,ry=1;
    bool refresh=true;
    double activeThrough=0;
    while(!quit){
        double start=now();
        auto event=[&](SDL_Event& e){
            if(e.type==SDL_EVENT_MOUSE_MOTION){e.motion.x*=rx;e.motion.y*=ry;}
            if(e.type==SDL_EVENT_MOUSE_BUTTON_DOWN||e.type==SDL_EVENT_MOUSE_BUTTON_UP)
                ImGui::GetIO().AddMousePosEvent(e.button.x*rx,e.button.y*ry);
            ImGui_ImplSDL3_ProcessEvent(&e);
            if(e.type==SDL_EVENT_QUIT||e.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED)defer([this]{requestQuit();});
            if(e.type==SDL_EVENT_MOUSE_MOTION||e.type==SDL_EVENT_KEY_DOWN||e.type==SDL_EVENT_MOUSE_BUTTON_DOWN||e.type==SDL_EVENT_MOUSE_WHEEL)lastInteraction=now();
            if(e.type==SDL_EVENT_WINDOW_FOCUS_LOST&&keyboard)panic();
            if(e.type==SDL_EVENT_DROP_BEGIN)drop.clear();
            if(e.type==SDL_EVENT_DROP_FILE&&e.drop.data){
                drop.push_back(path(e.drop.data));where={e.drop.x*rx,e.drop.y*ry};
            }
            if(e.type==SDL_EVENT_DROP_COMPLETE&&!drop.empty()){
                if(!busy()&&!picker&&modal==Window::Album&&albumPage==2){
                    defer([this,file=drop.front()]{importArt(file);});
                }else if(!busy()&&!picker&&modal==Window::AutoMix){
                    defer([this,files=drop]{djFiles(files);});
                }else if(!busy()&&!picker&&modal==Window::Queue){
                    defer([this,files=drop]{queueFiles(std::move(files));});
                }else if(!busy()&&!picker&&modal==Window::Reference){
                    defer([this,files=drop]{importReferences(files);});
                }else if(!busy()&&!picker&&modal==Window::Path){
                    std::snprintf(manualPath,sizeof manualPath,"%s",utf8(drop.front()).c_str());
                }else if(!busy()&&!picker&&modal==Window::Media){
                    defer([this,file=drop.front()]{
                        std::error_code ec;
                        if(fs::is_directory(file,ec))mediaScan(file);else mediaChoose(file);
                    });
                }else if(!busy()&&!picker&&modal==Window::Zones){
                    defer([this,files=drop]{zoneLoad(files);});
                }else if(!busy()&&!picker&&modal==Window::Sampler){
                    auto* t=doc.track(samplerTrack);
                    int key=t&&editingPads?padKey:-1;
                    if(key>=0)for(int i=0;i<16;++i)if(padRects[i].has(where))key=padBank+i;
                    defer([this,files=drop,id=samplerTrack,key]{loadPads(files,id,key);});
                }else if(!busy()&&!picker&&modal==Window::None&&tabId==Tab::Devices&&
                         effect()&&effect()->type==Fx::Convolution&&spaceView.area.has(where)&&
                         spaceView.device==selectedSlot&&supported(drop.front())){
                    defer([this,id=selectedSlot,file=drop.front()]{loadIR(id,file);});
                }else if(!busy()&&!picker&&modal==Window::None){
                    Id onto=0;double at=0;int scene=-1;
                    if(laneArea.has(where)){
                        if(session){
                            int i=sessionScroll+int((where.x-laneArea.x)/std::max(1.f,laneArea.w/std::max(1,int(laneArea.w/151))));
                            if(i>=0&&i<int(doc.tracks.size()))onto=doc.tracks[i].id;
                            scene=clamp(sceneScroll+int((where.y-laneArea.y)/48),0,63);
                        }else if(auto* t=underTrack(where.y)){onto=t->id;at=snap(atX(where.x));}
                    }
                    defer([this,files=drop,onto,at,scene]{receive(files,onto,at,scene);});
                }
                drop.clear();
            }
        };
        SDL_Event e;
        while(SDL_PollEvent(&e))event(e);
        int w,h,sw,sh;
        SDL_GetWindowSizeInPixels(window,&w,&h);SDL_GetWindowSize(window,&sw,&sh);
        if(w>0&&h>0&&sw>0&&sh>0&&(!(SDL_GetWindowFlags(window)&SDL_WINDOW_MINIMIZED)||testing)){
            scale=std::max(.4f,std::min({(testing?1.f:SDL_GetWindowDisplayScale(window))*prefs.scale*.01f,w/1080.f,h/650.f}));
            rx=w/(scale*sw);ry=h/(scale*sh);
            paint(scale,w,h);
            if(testing&&!probe.active&&!refresh){
                screenshot(fmt("%02d",capture));
                if(++capture>limit)break;
                setScreenshot(capture);refresh=true;
            }else refresh=false;
            SDL_RenderPresent(renderer);
        }else{
            clock=now();dt=.1f;
            try{dispatch();}catch(const std::exception& err){fail(err.what());}
        }
        if(testing&&!probe.active)continue;
        double finished=now();
        const bool hidden=(SDL_GetWindowFlags(window)&SDL_WINDOW_MINIMIZED)!=0;
        bool playing=transport.playing(),record=recording();
        if(playing||record||down||busy()||catalog.player.active())activeThrough=finished+1.25;
        bool idle=finished>activeThrough&&finished-lastInteraction>1&&modal!=Window::Performance&&
            !(modal==Window::Settings&&settingsPage==7)&&!probe.active;
        if(!hidden)cadence.sample(start,finished);
        cadence.idle=hidden||idle;
        int fps=cadence.budget(finished,prefs.fps,prefs.eco,prefs.adaptive,playing,transport.load(),transport.glitches());
        if(hidden)fps=playing||record?12:4;
        else if(busy())fps=std::min(fps,24);
        else if(idle)fps=6;
        if(probe.active){
            if(probe.tick(start,finished,prefs.eco)){stop();return 0;}
        }
        const auto due=cadence.next(start,finished,fps);
        while(!quit&&!midi.ready()){
            double remaining=due-now();
            if(remaining<=0)break;
            int ms=int(std::ceil(remaining*1000));
            if(midi.active())ms=std::min(ms,3);
            if(!SDL_WaitEventTimeout(&e,ms))continue;
            event(e);
            // Wake immediately for a click, key, file drop, or local control
            // message. A high-polling-rate mouse alone must not flood the GPU.
            if(idle||hidden||(e.type!=SDL_EVENT_MOUSE_MOTION&&e.type!=SDL_EVENT_WINDOW_MOUSE_ENTER&&
                e.type!=SDL_EVENT_WINDOW_MOUSE_LEAVE&&e.type!=SDL_EVENT_WINDOW_EXPOSED))break;
        }
    }
    return 0;
}
}
