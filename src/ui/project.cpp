#include "studio.hpp"
#include "audio/space.hpp"
namespace ml::ui {
namespace {
void SDLCALL selectedDialog(void* user,const char*const* files,int){
    auto d=std::unique_ptr<std::shared_ptr<Dialog>>(static_cast<std::shared_ptr<Dialog>*>(user));
    auto& p=**d;
    if(!files)p.error=string(tr("Выбор файла — ","File dialog — "))+SDL_GetError();
    else for(int i=0;files[i];++i)p.files.push_back(path(files[i]));
    p.done=true;
}
string warnings(const vector<string>& v){
    string out;
    for(const auto& item:v){if(out.size()>16000){out+="\n…";break;}out+=item+"\n";}
    return out;
}
}
void Studio::choose(Pick type,string label,string extensions,Path start,bool multi,FileCallback fn){
    if(picker)return;
    picker=make_shared<Dialog>();
    pickerKind=type;
    if(type==Pick::Save){
        // Native overwrite prompts refer to the unmodified path. Check again if we append a suffix.
        selected=[this,fn=std::move(fn),suffix="."+extensions](Files files){
            auto& target=files.front();
            if(ext(target)!=suffix&&!(suffix==".mid"&&ext(target)==".midi")){
                target+=path(suffix);
                if(fs::exists(target)){
                    ask(tr("Заменить файл?","Replace file?"),utf8(target),
                        [fn,target]{fn({target});},tr("Заменить","Replace"));
                    return;
                }
            }
            fn(std::move(files));
        };
    }else selected=std::move(fn);
    auto& p=*picker;
    p.initial=utf8(start);p.label=std::move(label);p.extensions=std::move(extensions);
    p.filters[0]={p.label.c_str(),p.extensions.c_str()};
    p.filters[1]={tr("Все файлы","All files"),"*"};
    auto* handle=new shared_ptr<Dialog>(picker);
    const char* initial=p.initial.empty()?nullptr:p.initial.c_str();
    if(type==Pick::Open)SDL_ShowOpenFileDialog(selectedDialog,handle,window,p.filters,2,initial,multi);
    if(type==Pick::Save)SDL_ShowSaveFileDialog(selectedDialog,handle,window,p.filters,1,initial);
    if(type==Pick::Folder)SDL_ShowOpenFolderDialog(selectedDialog,handle,window,initial,multi);
    live=false;
}
void Studio::savePrefs(){
    if(testing)return;
    prefs.volume=monitor.gainDb;prefs.defaultGrid=grid;
    prefs.save(paths);
}
void Studio::backupNow(){
    if(testing||!dirty)return;
    lastWrite=now();
    doc.capturePlugins(false);
    saveProject(doc,backup,false);
    lastBackup=revision;backedUp=true;
}
void Studio::abandon(Action fn){
    if(recordMidi||recorder.active()||recordingSession){stop();return;}
    if(!dirty||!prefs.confirmExit){fn();return;}
    ask(tr("Сохранить изменения?","Save your changes?"),doc.title,
        [this,fn]{save(false,false,fn);},tr("Сохранить","Save"),{},tr("Отмена","Cancel"),
        fn,tr("Не сохранять","Discard"));
}
void Studio::newDocument(){
    Project fresh;
    fresh.rate=prefs.rate;fresh.target=prefs.target;fresh.ceiling=prefs.ceiling;
    for(auto& slot:fresh.master.fx)if(slot.type==Fx::Limiter)slot.p[1]=fresh.ceiling;
    setDocument(std::move(fresh));
}
void Studio::setDocument(Project data,Path file,bool modified){
    controller.reset();
    catalog.player.stop();catalog.requestPlay=false;catalog.measuredVersion=-1;
    transport.stop();panic();captured.clear();transport.replay().clear();recall={};
    monitor={};monitor.gainDb=prefs.volume;listenInputs={};prefs.record.monitor=false;
    liveRun=wasPlaying=keyboard=recordMidi=recordingSession=session=automation=expand=false;
    scenePlan.clear();slotDrag=0;tempoPreview=0;commitTempoAt=0;
    edit={};doc=std::move(data);document=std::move(file);history.clear();mixFocus=-1;prunedRevision=-1;masterOnly=false;transport.forgetIfStopped();
    if(backedUp&&!modified){std::error_code ec;fs::remove(backup,ec);backedUp=false;}
    dirty=modified;graphDirty=true;lastBackup=-1;revision=1;
    lastWrite=lastChange=now();lastSelected.clear();pluginChanges.clear();
    macro={};dj={};comparePlugin={};plugSearch={};lastVstMoves.clear();crossWrite=false;
    desk={};writer={};
    queueUi.region=0;queueUi.initialized=false;queueUi.formats=false;
    albumFiles.clear();albumScroll=queueScroll=0;routeGroup=0;routeScroll=0;
    rackId=selectedSlot=0;laneScroll=sceneScroll=sessionScroll=mixerScroll=0;
    auxIndex=auxPair=auxScroll=0;auxSource=0;
    tabId=Tab::Devices;tool=Tool::Select;envelopes.clear();
    cursor=pauseAt=0;spectrumSource=spectrumOther=0;spectrumFollow=false;
    spectrumFrom=0;spectrumTo=1;meters.reset(doc.rate);meters.hasReference=false;
    report={};refMeasureRevision=-1;matchRange=matchMany=false;hasScan=false;waves.clear();miniatures.clear();syncReference();
    learnBus=0;recentCC=-1;sessionLog.clear();selectedNotes.clear();originalNotes.clear();motion={};drag={};
    navigator={};loopDrag={};archives={};focusBus(0);fit();
    if(!doc.tracks.empty()){
        edit.track=doc.tracks.front().id;
        if(!doc.tracks.front().clips.empty())edit.clip=doc.tracks.front().clips.front().id;
    }
    SDL_SetWindowTitle(window,(doc.title+" — MasterLab").c_str());
}
void Studio::load(Path file,bool restore){
    if(file.empty()){
        choose(Pick::Open,"MasterLab","mlab",document.parent_path(),false,[this](Files files){load(files.front());});
        return;
    }
    abandon([this,file,restore]{
        stop();
        job(tr("Открываю проект","Opening project"),[this,file,restore](const Progress& cb){
            auto result=loadProject(file,paths,prefs,cb);
            return [this,file,restore,r=std::move(result)]()mutable{
                bool starter=!restore&&file.parent_path().lexically_normal()==(paths.data/"Templates").lexically_normal();
                bool archived=archive::managed(paths,file);
                setDocument(std::move(r.project),restore||starter||archived?Path{}:file,restore||archived);
                if(restore)backedUp=true;
                else if(archived)message(tr("Открыта копия версии","Opened a version as a copy"));
                else if(!starter)prefs.remember(file);
                else message(tr("Новый проект из шаблона","New project from template"));
                if(!r.warnings.empty()){
                    auto assets=media::inventory(doc);
                    if(std::any_of(assets.begin(),assets.end(),[](auto& a){return a.missing;}))
                        ask(tr("Нужно проверить файлы","Review project media"),warnings(r.warnings),
                            [this]{openMedia();},tr("Найти файлы","Find files"),{},tr("Позже","Later"));
                    else info(tr("Открыто с предупреждениями","Opened with warnings"),warnings(r.warnings));
                }
                if(r.warnings.empty()&&std::any_of(doc.references.begin(),doc.references.end(),[](auto& item){return bool(item.src);}))
                    scanReferences(false);
            };
        });
    });
}
void Studio::save(bool as,bool collect,Action done){
    auto write=[this,collect,done=std::move(done)](Files files){
        Path file=files.front();
        if(ext(file)!=".mlab")file+=path(".mlab");
        if(archive::managed(paths,file)){
            message(tr("Выберите папку вне истории версий","Choose a location outside the project history"),true);return;
        }
        auto copy=doc;
        if(document.empty()||copy.title==utf8(document.stem()))copy.title=utf8(file.stem());
        job(collect?tr("Собираю проект с аудио","Collecting audio and project"):tr("Сохраняю проект","Saving project"),
            [this,file,collect,done,data=std::move(copy)](const Progress& cb)mutable{
                auto title=data.title;
                data.capturePlugins(true);
                // Keep the most recent successfully saved plug-in state available after a host crash.
                vector<std::pair<Id,Slot>> captured;
                data.eachBus([&](Bus& bus){
                    for(auto& f:bus.fx)if(f.plugin&&f.state)captured.emplace_back(bus.id,f);
                });
                string warning;
                try{archive::preserve(paths,file,prefs.archiveSlots);}
                catch(const std::exception&){warning=tr("Сохранено, но предыдущую версию записать не удалось. Проверьте место и папку истории.",
                    "Saved, but the previous version could not be kept. Check storage and the history folder.");}
                if(collect)collectProject(std::move(data),file,cb);
                else saveProject(std::move(data),file,false);
                return [this,file,collect,done,title,warning,captured=std::move(captured)]{
                    for(auto& [id,saved]:captured)if(auto* b=doc.bus(id))
                        if(auto* slot=findSlot(b->fx,saved.id);slot&&saved.plugin==slot->plugin)slot->state=saved.state;
                    prefs.remember(file);
                    if(!collect){
                        document=file;doc.title=title;dirty=false;
                        if(backedUp){std::error_code ec;fs::remove(backup,ec);backedUp=false;}
                        SDL_SetWindowTitle(window,(title+" — MasterLab").c_str());
                    }
                    if(!warning.empty())message(warning,true,8);
                    else message((collect?tr("Создана копия с медиафайлами · ","Collected a copy · "):tr("Сохранено · ","Saved · "))+utf8(file.filename()));
                    if(done)done();
                };
            },collect);
    };
    if(as||collect||document.empty()){
        auto folder=document.empty()?prefs.renderPath:document.parent_path();
        auto name=safeName(doc.title)+(collect?" - Media":"")+".mlab";
        choose(Pick::Save,"MasterLab","mlab",folder/path(name),false,write);
    }else write({document});
}
void Studio::rememberChange(string change){
    if(recordMidi&&change.empty())return;
    if(change.empty())change=tr("Изменение","Edit");
    history.push(doc,edit,std::move(change));updateProject();
}
void Studio::updateProject(){
    dirty=true;graphDirty=true;
    if(modal!=Window::Reference){hasScan=false;mixFocus=-1;}
    else if(refMeasureRevision==revision)++refMeasureRevision;
    lastChange=now();++revision;
}
void Studio::publish(bool force){
    if(!force&&(!transport.playing()||cuePlay))return;
    if(!force&&now()-lastPublish<(prefs.eco?.04:.016))return;
    normalizeSelection();
    if(doc.rate!=meters.rate)meters.reset(doc.rate);
    monitor.tail=effectTail(doc);
    auto liveMonitor=monitor;liveMonitor.hardware=true;
    liveMonitor.motionBus=modal==Window::Motion?bus().id:0;
    graphDirty=false;
    if(writer.active.empty())transport.publish(doc,liveMonitor);
    else{
        auto liveProject=doc;
        writeOverride(liveProject);
        transport.publish(liveProject,liveMonitor);
    }
    lastPublish=now();
}
void Studio::normalizeSelection(){
    auxPair=clamp(auxPair,0,std::max(0,int(doc.returns.size())-2));
    std::erase_if(envelopes,[this](auto& e){
        return !doc.bus(e.first)||(isSend(e.second.target)&&sendIndex(e.second.target)>=int(doc.returns.size()));
    });
    if(!track()){edit.track=0;edit.clip=0;}
    if(edit.clip&&!current())edit.clip=0;
    if(!doc.bus(rackId))rackId=0;
    if(!effect())focusBus(rackId);
    if(monitor.armed&&!doc.track(monitor.armed)){panic();keyboard=false;monitor.armed=0;}
    std::erase_if(monitor.session,[this](auto l){return !doc.track(l.track)||(!l.stop&&!doc.find(l.clip).second);});
    if(!doc.ref().src&&monitor.mode==Monitor::Mode::Reference)monitor.mode=Monitor::Mode::Master;
}
void Studio::undo(bool redo){
    if(recorder.active()||recordMidi||recordingSession||busy())return;
    closeWriting();writer.turns.clear();
    auto finish=[this,redo,before=doc.inputs](const string& name){
        if(name.empty())return;
        if(before!=doc.inputs)listenInputs={};
        normalizeSelection();updateProject();waves.clear();miniatures.clear();refreshParams=true;syncReference();
        if(auto* t=track();t&&!session){
            int index=int(t-doc.tracks.data());
            int visible=std::max(1,int(laneArea.h/laneH));
            laneScroll=clamp(laneScroll,std::max(0,index-visible+1),index);
        }
        if(!current()||!current()->midi){
            if(tabId==Tab::Steps||tabId==Tab::Piano)tabId=current()?Tab::Clip:Tab::Devices;
            selectedNotes.clear();notesVisible=false;
        }
        message(string(redo?tr("Повтор · ","Redo · "):tr("Отмена · ","Undo · "))+name);
    };
    if(!history.needsReload(redo)){
        finish(redo?history.redo(doc,edit):history.undo(doc,edit));return;
    }
    // Restoring a deleted external device can involve licensing and preset loading.
    auto stack=make_shared<History>(std::move(history));history={};
    job(tr("Восстанавливаю плагины","Restoring plug-ins"),[this,stack,redo,finish,work=doc,state=edit](const Progress&)mutable{
        vector<string> problems;
        auto loader=[&](Slot& fx){
            Chain list{fx};reconnect(list,work.rate,paths,prefs,problems);fx=std::move(list.front());
        };
        auto name=redo?stack->redo(work,state,loader):stack->undo(work,state,loader);
        return [this,stack,work=std::move(work),state,finish,name,problems=std::move(problems)]()mutable{
            history=std::move(*stack);doc=std::move(work);edit=state;finish(name);
            if(!problems.empty())info(tr("Некоторые плагины недоступны","Some plug-ins are offline"),warnings(problems));
        };
    },false);
}
void Studio::importFiles(Id onto,double where){
    choose(Pick::Open,tr("Аудио, видео, MIDI и SFZ","Audio, video, MIDI and SFZ"),mediaFilter()+";mid;midi;sfz",prefs.mediaPath,true,
        [this,onto,where](Files v){receive(std::move(v),onto,where);});
}
void Studio::receive(Files files,Id onto,double where,int scene){
    if(files.empty())return;
    auto first=files.front();
    if(ext(first)==".sfz"){
        if(files.size()!=1){message(tr("Импортируйте один SFZ за раз","Open one SFZ instrument at a time"),true);return;}
        openZones(onto?onto:Id(-1));
        if(modal==Window::Zones)zoneLoad(std::move(files));
        return;
    }
    if(isDJList(first)){djOpen(first);return;}
    if(ext(first)==".mlab"){load(first);return;}
    if(ext(first)==".mlp"){loadRack(first);return;}
    if(plug::isPlugin(first)){
        ask(tr("Проверить плагины?","Scan these plug-ins?"),tr("Добавляйте плагины только из доверенных источников. При сканировании запускается код плагина.","Only add trusted plug-ins. Scanning executes code from these files."),
            [this,files]{scan(files,true);},tr("Проверить","Scan"));return;
    }
    if(fs::is_directory(first)){browser=true;browse(first);return;}
    if(auto* t=doc.track(onto);t&&t->frozen){message(tr("Сначала разморозьте дорожку","Unfreeze the track first"),true);return;}
    prefs.mediaPath=first.parent_path();
    const int stream=importStream;importStream=0;
    const bool empty=doc.duration()==0;
    const bool video=isVideo(first);
    auto label=video?tr("Извлекаю аудио из видео","Extracting audio from video"):tr("Читаю медиафайлы","Importing media");
    job(label,[this,files=std::move(files),empty,onto,where,scene,stream](const Progress& cb){
        vector<Track> loaded;vector<string> errors;Timebase timing=doc;int sampleRate{};
        for(size_t i=0;i<files.size();++i){
            auto f=fs::absolute(files[i]);
            try{
                if(doc.tracks.size()+loaded.size()>=maxTracks&&(!onto||!loaded.empty()))
                    throw Error(tr("Лимит дорожек","Track limit"));
                auto sub=[&](float v){progress(cb,(i+v)/files.size());};
                if(ext(f)==".mid"||ext(f)==".midi"){
                    auto midi=readMidi(f,empty&&loaded.empty()&&!timing.tempoMap?Timebase(0):timing);
                    if(empty&&loaded.empty()&&!timing.tempoMap)timing=static_cast<const Timebase&>(midi);
                    for(auto& t:midi.tracks) {
                        if(doc.tracks.size()+loaded.size()>=maxTracks)break;
                        for(auto& c:t.clips)c.moveTo(c.start+where,timing);
                        loaded.push_back(std::move(t));
                    }
                }else {
                    if(isVideo(f)&&!prefs.videoImport)throw Error(tr("Импорт видео выключен в настройках","Enable video import in settings"));
                    int ch=isVideo(f)?stream:0;
                    auto src=importMedia(f,paths,sub,ch);
                    if(!sampleRate)sampleRate=src->rate;
                    auto& t=loaded.emplace_back();t.name=utf8(f.stem());
                    auto clip=Clip::audio(src,where);clip.stream=ch;clip.scene=scene<0?0:scene;
                    t.clips.push_back(std::move(clip));
                }
            }catch(const Cancelled&){throw;}
            catch(const std::exception& e){errors.push_back(utf8(f.filename())+" — "+e.what());}
            progress(cb,float(i+1)/files.size());
        }
        return [this,data=std::move(loaded),errors=std::move(errors),timing,sampleRate,empty,onto,scene]()mutable{
            if(!data.empty()){
                rememberChange(tr("Импорт","Import"));
                if(empty){static_cast<Timebase&>(doc)=timing;if(prefs.askRate&&sampleRate>=22050&&sampleRate<=192000)doc.rate=sampleRate;}
                bool first=true;
                for(auto& track:data){
                    auto* dest=first?doc.track(onto):nullptr;
                    if(!dest){
                        if(doc.tracks.size()>=maxTracks)break;
                        dest=&doc.addTrack(track.name);dest->instrument=track.instrument;dest->midiChannel=track.midiChannel;dest->mpeMode=track.mpeMode;
                    }
                    for(auto& c:track.clips){
                        c.scene=dest->freeScene();
                        if(scene>=0){putOnScene(*dest,c,scene);c.sessionOnly=true;}
                        if(first){edit.track=dest->id;edit.clip=c.id;first=false;}
                        dest->clips.push_back(std::move(c));
                    }
                    dest->sort();
                }
                if(empty||autoFit)fit();
                if(empty&&doc.tracks.size()==1&&document.empty())doc.title=doc.tracks[0].name;
                if(auto* c=current();c&&c->midi){focusBus(edit.track);tabId=Tab::Piano;}
                if(meters.rate!=doc.rate)meters.reset(doc.rate);
                message(fmt(tr("Импортировано дорожек · %d","Imported tracks · %d"),int(data.size())));
            }
            if(!errors.empty())info(tr("Проблемы импорта","Import issues"),warnings(errors));
        };
    });
}
void Studio::relink(Id id){
    auto c=doc.find(id).second;
    if(!c||c->midi)return;
    if(!c->src&&!c->file.empty()){openMedia();return;}
    choose(Pick::Open,tr("Найти источник","Locate source"),mediaFilter(),c->file.parent_path(),false,[this,id](Files files){
        auto file=files.front();
        job(tr("Замена файла","Replacing media"),[this,id,file](const Progress& cb){
            auto s=importMedia(file,paths,cb);
            return [this,id,s]{
                editClip(id,tr("Замена файла","Replace file"),[s](Clip& c){
                    c.warp.reset();c.tuning.reset();c.file=s->file;c.src=s;c.stream=0;if(c.offset>=s->duration())c.offset=0;c.constrain();
                });
            };
        });
    });
}
void Studio::importReference(Path file){
    if(file.empty()){
        choose(Pick::Open,tr("Референсы","References"),mediaFilter(),prefs.mediaPath,true,[this](Files files){importReferences(std::move(files));});return;
    }
    importReferences({file});
}
}
