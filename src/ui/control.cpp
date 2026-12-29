#include "control_state.hpp"
#include "control/field.hpp"
namespace ml::ui {
using ctl::J;
Studio::ControlState::ControlState(Studio& studio):s(studio){
    session=s.testing?"test-"+ctl::uid(serial):"studio";
    folder=s.paths.data/"Exchange";
#ifdef _WIN32
    binary=s.paths.binary/"MasterLabCtl.exe";
#else
    binary=s.paths.binary/"MasterLabCtl";
#endif
    sample(0);
}
void Studio::ControlState::log(string name,string detail,int code,string id){
    events.push_front({std::move(name),std::move(detail),std::move(id),now(),code});
    if(events.size()>48)events.pop_back();
    scroll=0;
}
void Studio::ControlState::setFolder(Path value){
    auto old=folder;
    std::error_code ec;
    fs::create_directories(value,ec);
    auto path=fs::canonical(value,ec);
    if(ec||!fs::is_directory(path)||utf8(path).starts_with("//")||utf8(path).starts_with("\\\\"))
        throw Error(tr("Выберите локальную папку для обмена","Choose a local exchange folder"));
    folder=std::move(path);
    if(old!=folder){serial=newId();log(tr("Папка обмена","Exchange folder"),utf8(folder.filename()));}
}
void Studio::ControlState::clearResults(){
    privateJobs.clear();weights.clear();results.clear();latest.clear();selected.clear();
}
void Studio::ControlState::updateAccess(Access level){
    if(level==access)return;
    if(level==Access::Files)setFolder(folder);
    // Unused sessions consume no descriptor, timer, IPC thread or network port.
    bool same=draft.outcome&&draft.version==version();
    endpoint.reset();access=Access::Off;serial=newId();
    clearResults();lastCheck.clear();checkVersion.clear();
    if(draft.outcome){draft.local=true;if(same)draft.version=version();}
    if(level!=Access::Off){
        endpoint=std::make_unique<ctl::Endpoint>(session,[]{
            SDL_Event e{};e.type=SDL_EVENT_USER;SDL_PushEvent(&e);
        });
    }
    access=level;
    log(tr("Локальный доступ","Local access"),ctl::accessName(level));
}
string Studio::ControlState::version()const{
    // Include current selection and immediate VST edits even before the next
    // periodic UI refresh. Advancing the playhead alone preserves this version.
    uint64_t stamp=s.edit.track*31+s.edit.clip;
    stamp=stamp*31+s.selectedSlot;
    s.doc.eachBus([&](Bus& b){for(auto& m:b.fx)if(m.plugin)stamp=stamp*65537+uint64_t(m.plugin->revision());});
    return ctl::uid(serial)+"-"+std::to_string(s.revision)+"-"+std::to_string(stamp);
}
ctl::Context Studio::ControlState::context(bool manual,bool withPlugins)const{
    ctl::Context env;
    env.paths=s.paths;env.folder=folder;env.deferCommit=true;
    if(withPlugins)env.plugins=s.prefs.plugins;
    env.access=manual?(localFiles||access==Access::Files?Access::Files:Access::Edit):access;
    env.track=s.edit.track;env.clip=s.edit.clip;env.slot=s.selectedSlot;
    env.allowVideo=s.prefs.videoImport;
    env.version=version();
    return env;
}
J Studio::ControlState::status()const{
    J status={{"ok",true},{"api",1},{"version",version()},{"access",ctl::accessName(access)},
        {"project",ctl::overview(s.doc)},{"unsaved",s.dirty},{"busy",s.busy()||bool(s.picker)},{"recording",s.recording()},
        {"transport",{{"playing",s.transport.playing()},{"seconds",s.transport.playing()?s.transport.position():s.edit.cursor}}},
        {"selection",{{"track",ctl::uid(s.edit.track)},{"bus",ctl::uid(s.bus().id)},{"clip",ctl::uid(s.edit.clip)},
            {"device",ctl::uid(s.selectedSlot)},{"from",s.edit.a},{"to",s.edit.b}}},
        {"undo",s.history.canUndo()},{"redo",s.history.canRedo()},{"active_job",privateJobs.contains(active)?"":active},{"last_job",privateJobs.contains(latest)?"":latest},
        {"levels",ctl::report(s.meters.report)}};
    auto cost=s.cadence.latest();
    status["performance"]={{"frame_fps",cost.fps},{"frame_median_ms",cost.median},{"frame_p95_ms",cost.p95},
        {"drawing_cap",s.cadence.cap},{"idle",s.cadence.idle},{"renderer",SDL_GetRendererName(s.renderer)},
        {"dsp_ratio",s.transport.load()},{"underruns",s.transport.glitches()}};
    if(access==Access::Files)status["exchange"]=utf8(folder);
    if(!active.empty()&&!privateJobs.contains(active))status["progress"]=s.progressValue.load();
    if(draft.outcome&&!draft.local)status["proposal"]={{"id",draft.id},{"label",draft.label},
        {"valid",draft.version==status["version"].get_ref<const string&>()},{"listening",draft.listening&&s.cuePlay}};
    return status;
}
void Studio::ControlState::complete(const string& id,J result,string info){
    bool ok=result.value("ok",false);
    auto line=ok?info:result.value("error",string("Error"));
    result["state"]=ok?"done":result.value("code",string{})=="cancelled"?"cancelled":"failed";
    result["id"]=id;result["version"]=version();
    for(auto& row:events)if(row.id==id){
        row.status=ok?1:-1;row.detail=line;break;
    }
    weights.push_front(ctl::encode(result).size());
    results.emplace_front(id,std::move(result));
    size_t size=0;
    for(auto bytes:weights)size+=bytes;
    while(!results.empty()&&(results.size()>12||size>8*1024*1024)){
        size-=weights.back();weights.pop_back();
        privateJobs.erase(results.back().first);results.pop_back();
    }
    if(!selected.empty()&&selected==latest)selected.clear();
    latest=id;active.clear();detail=line;success=ok;
    if(s.modal!=Window::Control)s.message(line,!ok,ok?3.5:7);
}
void Studio::ControlState::start(const J& input,ctl::Context env,bool manual){
    auto name=ctl::word(input,"action");
    auto label=ctl::word(input,"label",string(tr("Сценарий","Script")),120);
    bool reopen=s.modal==Window::Control;
    auto id=ctl::uid(newId());
    auto count=input.contains("ops")?input.at("ops").size():0;
    string note=count?fmt(tr("Операций · %d","Operations · %d"),int(count)):label;
    if(draft.outcome&&name=="stage"&&!manual)throw ctl::Fault("Review the existing proposal before staging another mix","busy");
    stopReview();
    auto before=s.doc;
    s.job(tr("Выполняю сценарий","Running script"),[this,input,id,name,label,reopen,manual,env=std::move(env),copy=std::move(before)]
        (const Progress& cb)mutable->Action{
        try{
            auto data=make_shared<ctl::Outcome>(ctl::run(std::move(copy),env,input,cb));
            return [this,id,name,label,reopen,manual,initial=env.version,data,jobs=name=="stage"?input.at("ops"):J()]{
                try{
                    auto& result=data->data;
                    string msg;
                    if(data->project){
                        if(initial!=version())throw ctl::Fault("The project changed during the operation. Read status and check the new version.","conflict");
                        if(name=="stage"){
                            resetReview();
                            draft.id=result.at("proposal").get<string>();
                            draft.label=label;draft.version=initial;
                            draft.local=manual;draft.outcome=data;draft.ops=jobs;
                            tab=3;
                            msg=tr("Вариант готов. Сравнение A/B · Ctrl + Shift + Y","Mix preview ready · Ctrl + Shift + Y");
                        }else{
                            stopReview();
                            commit(*data,label);
                            result["committed"]=true;
                            msg=fmt(tr("Применено операций · %d    Ctrl + Z для отмены","Applied %d operations    Ctrl + Z to undo"),int(result.at("changes").size()));
                        }
                    }else if(name=="check"){
                        msg=fmt(tr("Проверено операций · %d    Проект не изменён","Checked %d operations    Project unchanged"),int(result.at("changes").size()));
                        if(manual){checkVersion=initial;lastCheck=editor.data();}
                    }else if(name=="measure"&&result.at("measurements").contains("output")){
                        auto& m=result["measurements"]["output"];
                        msg=fmt("%.2f LUFS    %.2f dBTP    %.2f LU LRA",m["lufs_i"].get<double>(),m["true_peak_dbtp"].get<double>(),m["lra_lu"].get<double>());
                    }else if(name=="save_copy")msg=tr("Копия проекта готова","Project copy ready");
                    else if(name=="export")msg=tr("Экспорт завершён","Export complete");
                    else msg=tr("Измерение завершено","Analysis complete");
                    if(reopen)s.show(Window::Control);
                    complete(id,std::move(result),msg);
                }catch(const std::exception& e){if(reopen)s.show(Window::Control);complete(id,ctl::failure(e),{});}
            };
        }catch(const std::exception& e){
            auto error=ctl::failure(e);
            if(dynamic_cast<const Cancelled*>(&e))error["code"]="cancelled";
            return [this,id,reopen,error=std::move(error)]{
                if(reopen)s.show(Window::Control);
                complete(id,error,{});
            };
        }
    });
    active=id;
    if(manual)privateJobs.insert(id);
    log(manual?string(tr("Сценарий","Script"))+" · "+name:name,note,0,id);
}
J Studio::ControlState::live(const J& j,const ctl::Context& env){
    auto action=ctl::word(j,"action");
    if(action=="transport"){
        auto cmd=ctl::choice(j,"command","play pause stop seek scene arrangement");
        if(cmd==0){
            ctl::ensure(s.doc.duration()>0||!s.monitor.session.empty(),"No audio or MIDI to play");
            if(j.contains("seconds"))s.seek(ctl::number(j,"seconds",0,s.doc.duration()));
            s.play();
        }else if(cmd==1){if(s.transport.playing())s.pause();}
        else if(cmd==2)s.stop(true);
        else if(cmd==3)s.seek(ctl::number(j,"seconds",0,86400));
        else if(cmd==4){s.session=true;s.launch(ctl::whole(j,"scene",0,63));}
        else{s.arrangementReturn();s.session=false;}
    }else if(action=="history"){
        bool redo=ctl::choice(j,"command","undo redo")==1;
        ctl::ensure(redo?s.history.canRedo():s.history.canUndo(),redo?"Nothing to redo":"Nothing to undo");
        int prev=s.revision;
        s.undo(redo);
        if(s.busy()){
            pendingHistory=prev;active=ctl::uid(newId());
            log(action,ctl::word(j,"command"),0,active);
            return {{"ok",true},{"id",active},{"state","running"},{"version",env.version}};
        }
        SDL_SetWindowTitle(s.window,(s.doc.title+" — MasterLab").c_str());
    }else{
        ctl::Script control(s.doc,env,j);
        Id bus=0,device=0,clip=0;
        if(j.contains("bus"))bus=control.bus(j).id;
        if(j.contains("device")){
            auto [b,m]=control.deviceById(j);
            ctl::ensure(!bus||bus==b.id,"Device belongs to another bus");bus=b.id;device=m.id;
        }
        if(j.contains("clip")){
            auto [t,c]=control.clip(j);
            ctl::ensure(!bus||bus==t.id,"Clip belongs to another bus");bus=t.id;clip=c.id;
        }
        constexpr Tab views[]={Tab::Devices,Tab::Mixer,Tab::Spectrum,Tab::Spectrogram,Tab::Loudness,Tab::Piano,Tab::Steps,Tab::Clip};
        Tab tab=j.contains("tab")?views[ctl::choice(j,"tab",ctl::tabs)]:device?Tab::Devices:clip?(s.doc.find(clip).second->midi?Tab::Piano:Tab::Clip):s.tabId;
        if(tab==Tab::Steps||tab==Tab::Piano||tab==Tab::Clip){
            auto* target=clip?s.doc.find(clip).second:s.current();
            ctl::ensure(target&&(tab==Tab::Clip||target->midi),"Select a compatible clip");
        }
        if(bus){
            s.focusBus(bus);
            if(s.doc.track(bus)&&s.edit.track!=bus){s.edit.track=bus;s.edit.clip=0;s.edit.clear();}
        }
        if(device)s.focusFx(device);
        if(clip)s.selectClip(clip,true);
        s.tabId=tab;
    }
    log(action,j.contains("command")?ctl::word(j,"command"):ctl::word(j,"tab",string("focus")));
    return status();
}
J Studio::ControlState::request(const J& j,bool manual){
    string action="json";
    try{
        action=ctl::word(j,"action",48);
        auto env=context(manual,j.contains("ops")||(action=="inspect"&&ctl::word(j,"view",string("overview"))=="plugins"));
        ctl::validateRequest(env,j);
        if(action=="status")return status();
        if(action=="describe")return ctl::language(ctl::word(j,"op",string{}));
        if(action=="job"||action=="cancel"){
            auto id=ctl::word(j,"id",80);
            if(!manual&&privateJobs.contains(id))throw ctl::Fault("Unknown job in this session","not_found");
            if(active==id){
                if(action=="cancel"){
                    ctl::ensure(s.progressCancellable,"The current operation cannot be cancelled");
                    s.cancel=true;
                }
                return {{"id",id},{"state","running"},{"progress",s.progressValue.load()},{"ok",true},{"version",env.version}};
            }
            for(auto& [key,v]:results)if(key==id)return v;
            throw ctl::Fault("Unknown job in this session","not_found");
        }
        if(action=="inspect"){
            auto view=ctl::word(j,"view",string("overview"));
            if(view=="meters"){
                auto& m=s.meters;
                J scope={{"source",m.traceId?ctl::uid(m.traceId):"master"},{"fft_size",m.analyzer.size()},
                    {"rate",m.rate},{"mode",ctl::optionAt(m.fftMode,"stereo mid side left right")},
                    {"valid",m.traceData&&m.freshFFT},{"frozen",m.frozen},{"output_peaks",J::array()}};
                if(m.traceData&&m.freshFFT){
                    for(auto& p:m.analyzer.resonances(Analyzer::Post,8))scope["output_peaks"].push_back(ctl::localPeak(p));
                }
                return {{"ok",true},{"version",env.version},{"levels",ctl::report(m.report)},
                    {"peak_l",m.peakL},{"peak_r",m.peakR},{"gain_reduction",m.reduction},{"correlation",m.correlation},{"scope",std::move(scope)}};
            }
            if(view=="params"&&s.busy())throw ctl::Fault("Wait for the current job before reading plug-in parameters","busy");
            auto data=ctl::inspectProject(s.doc,env,j);
            log("inspect",view);
            return data;
        }
        if(s.busy()||s.picker||s.recording()||(s.modal!=Window::None&&s.modal!=Window::Control)||s.menuOpen()||
            !active.empty()||(!manual&&(s.down||s.drag.key||s.numericPending||s.commitTempoAt>0)))
            throw ctl::Fault("Studio is busy. Finish editing, close other dialogs or stop recording first.","busy");
        if(action=="review")return review(j,manual);
        if(action=="history"||action=="transport"||action=="focus"){
            stopReview();
            return live(j,env);
        }
        start(j,env,manual);
        return {{"ok",true},{"state","running"},{"id",active},{"version",env.version}};
    }catch(const std::exception& e){
        auto error=ctl::failure(e);
        error["version"]=version();
        log(action,e.what(),-1);return error;
    }
}
void Studio::ControlState::poll(){
    if(pendingHistory>=0&&!s.busy()){
        auto prev=std::exchange(pendingHistory,-1);
        auto key=active;
        if(prev==s.revision)complete(key,{{"ok",false},{"error","Unable to restore history"}},{});
        else{
            SDL_SetWindowTitle(s.window,(s.doc.title+" — MasterLab").c_str());
            complete(key,{{"ok",true},{"action","history"}},tr("Восстановлено","Restored"));
        }
    }
    if(draft.listening&&!s.cuePlay)draft.listening=false;
    if(!endpoint)return;
    endpoint->poll([this](string&& packet){
        try{return ctl::encode(request(ctl::parse(packet)));}
        catch(const std::exception& e){return ctl::encode(ctl::failure(e));}
    });
}
void Studio::openControl(){
    if(!controller)controller=make_shared<ControlState>(*this);
    if(controller->draft.outcome)controller->tab=3;
    show(Window::Control);
}
void Studio::pollControl(){controller->poll();}
string Studio::testControlLink()const{return controller&&controller->endpoint?controller->session:string{};}
void Studio::controlBadge(float& end){
    bool linked=controller&&controller->endpoint;
    bool ready=controller&&controller->draft.outcome;
    bool on=linked||ready;
    R b{end-(on?66.f:34.f),5,on?64.f:32.f,30};
    auto tint=ready?pal.accent:on?(controller->access==ctl::Access::Files?pal.gold:pal.mint):pal.text;
    if(button(b,ic::Bot,ready?"A/B":on?tr("ИИ","AI"):"",on?Active:Plain,tr("ИИ и скрипты · Ctrl + Shift + Y","AI & Scripts · Ctrl + Shift + Y"),on?14:17,tint)){
        if(ready)controller->tab=3;
        openControl();
    }
    if(linked&&context(b))controller->updateAccess(ctl::Access::Off);
    end-=b.w+6;
}
}
