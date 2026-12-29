#include "render_queue.hpp"
#include "workers.hpp"
#include <SDL3/SDL_thread.h>

namespace ml {
namespace {
template<class T>bool ready(std::future<T>& f) {
    return f.valid()&&f.wait_for(std::chrono::milliseconds(0))==std::future_status::ready;
}
Path reportName(Path p){p+=".txt";return p;}
// Publish without replacing a pre-existing path, even if another simultaneous
// render or an external application created it while the project was rendering.
bool publishNew(const Path& source,const Path& dest) {
    std::error_code err;
    fs::create_hard_link(source,dest,err);
    if(!err)return true;
    if(err==std::errc::file_exists||fs::exists(dest))return false;
    // Volumes without hardlinks, for example exFAT.
    return fs::copy_file(source,dest,fs::copy_options::skip_existing);
}
Path publishOutput(const Path& source,const Path& folder,const string& name,int format,bool report){
    auto stem=safeName(name);
    for(int i=1;i<100000;++i){
        auto dest=folder/path(stem+(i==1?string{}:fmt(" (%d)",i))+formats[format].suffix);
        if(report&&fs::exists(reportName(dest)))continue;
        if(!publishNew(source,dest))continue;
        if(report&&!publishNew(reportName(source),reportName(dest)))
            throw Error(string(tr("Аудио сохранено, имя отчёта занято — ","Audio saved, report name already exists — "))+utf8(dest));
        return dest;
    }
    throw Error(tr("Слишком много одноимённых файлов","Too many files with the same name"));
}
}
void RenderPreset::validate(){
    mask&=(1u<<formats.size())-1u;
    if(!mask)mask=1u<<clamp(settings.format,0,int(formats.size()-1));
    settings.format=std::countr_zero(mask);
    switch(settings.rate){
        case 0:case 8000:case 11025:case 16000:case 22050:case 24000:case 32000:
        case 44100:case 48000:case 88200:case 96000:case 176400:case 192000:break;
        default:settings.rate=0;
    }
    settings.span.tail=clamp(finite(settings.span.tail),0.,30.);
    settings.span.start=std::max(0.,finite(settings.span.start));
    settings.span.end=std::max(0.,finite(settings.span.end));
    target=clamp(finite(target),-36.f,-5.f);
    ceiling=clamp(finite(ceiling),-12.f,0.f);
}
RenderPlan RenderPlan::capture(Project p,RenderPreset preset,Path folder,bool external){
    if(folder.empty()||!fs::is_directory(folder))throw Error(tr("Выберите папку экспорта","Choose an output folder"));
    preset.validate();
    p.versions={};p.references={};p.referenceIndex=0;
    p.target=preset.target;p.ceiling=preset.ceiling;
    if(external){
        for(auto& slot:p.master.fx)if(slot.sidechain&&slot.enabled&&!p.master.bypass)
            throw Error(tr("Отключите внешний сайдчейн на мастере для обработки отдельных файлов",
                           "Disconnect external sidechains on the master before processing individual files"));
        p.tracks.clear();p.groups.clear();p.markers.clear();p.returns={};p.loop=false;
        p.master.solo=false;p.master.lanes.clear();
        preset.settings.span.start=preset.settings.span.end=0;
    }else{
        if(p.duration()<=0)throw Error(tr("В проекте нет аудио","The project has no audio"));
        for(auto& t:p.tracks)t.takes.clear();
    }
    p.eachBus([&](Bus& bus){
        const auto* t=p.track(bus.id);
        for(auto& slot:bus.fx)if(slot.type==Fx::Plugin){
            if(slot.enabled&&!bus.bypass&&!(t&&t->frozen)){
                if(slot.missing())throw Error(slot.name()+tr(" — проверьте подключение плагина"," — plug-in is offline"));
                slot.state=make_shared<vector<uint8_t>>(slot.plugin->save());
                slot.detachedForRender=true;
            }
            slot.plugin.reset();
        }
    });
    return {make_shared<const Project>(std::move(p)),std::move(preset),fs::absolute(folder),external};
}
FolderScan FolderSource::read(const Path& root){
    FolderScan scan;
    for(const auto& item:fs::directory_iterator(root)){
        auto file=item.path();
        auto name=utf8(file.filename());
        if(name.empty()||name[0]=='.'||name.starts_with("ml-render-")||!supported(file))continue;
        std::error_code ec;
        if(!fs::is_regular_file(item.symlink_status(ec))||ec)continue;
        auto length=item.file_size(ec);
        if(ec)continue;
        auto modified=item.last_write_time(ec);
        if(!ec)scan.emplace(std::move(file),FolderStamp{length,modified});
    }
    return scan;
}
vector<Path> FolderSource::changed(const FolderScan& current,double time){
    vector<Path> result;
    std::erase_if(files,[&](auto& kv){return !current.contains(kv.first);});
    for(auto& [file,stamp]:current){
        auto [it,inserted]=files.try_emplace(file,Entry{stamp,time,!initialized&&!includeExisting});
        auto& item=it->second;
        if(!inserted&&item.stamp!=stamp)item={stamp,time,false};
        if(!item.sent&&stamp.bytes&&time-item.since>=2.0){
            item.sent=true;result.push_back(file);
        }
    }
    initialized=true;
    return result;
}
RenderQueue::Watch::Watch(RenderPlan p,Path location,bool include):
    plan(std::move(p)),root(std::move(location)),source(include),
    pending(std::async(std::launch::async,FolderSource::read,root)){}
RenderQueue::~RenderQueue(){shutdown();}
void RenderQueue::shutdown(){
    stopObserving();cancelAll();
    for(auto& task:entries)if(task->worker.valid()){
        try{task->result=task->worker.get();task->state=RenderState::Done;}
        catch(...){task->state=RenderState::Cancelled;}
    }
    unfinished=0;
    if(retiring.valid())retiring.wait();
}
void RenderQueue::add(const RenderPlan& plan,const vector<Path>& files){
    if(!plan.mix||plan.external==files.empty())throw Error(tr("Выберите файлы или проект","Choose source files or a project"));
    if(entries.size()+std::max<size_t>(1,files.size())*plan.preset.count()>maxJobs)clear();
    if(entries.size()+std::max<size_t>(1,files.size())*plan.preset.count()>maxJobs)
        throw Error(tr("Очередь заполнена","Render queue is full"));
    auto insert=[&](const Path& source){
        string title=source.empty()?plan.mix->title:utf8(source.stem());
        for(int i=0;i<int(formats.size());++i)if(plan.preset.mask&(1u<<i)){
            auto t=std::make_unique<RenderJob>();
            t->input=source;t->format=i;t->plan=plan;
            t->name=title+" - Master";
            if(plan.preset.count()>1)t->name+=" - "+string(formats[i].name);
            entries.push_back(std::move(t));++unfinished;
        }
    };
    if(files.empty())insert({});
    else for(const auto& file:files)insert(file);
}
void RenderQueue::observe(RenderPlan plan,Path root,bool include){
    if(!plan.external||!plan.mix||!fs::is_directory(root))throw Error(tr("Выберите папку с исходниками","Choose an input folder"));
    if(fs::equivalent(root,plan.folder))throw Error(tr("Папки входа и экспорта должны различаться","Choose a separate output folder"));
    if(observing()||(retiring.valid()&&!ready(retiring)))throw Error(tr("Дождитесь остановки чтения папки","Wait for the folder scan to stop"));
    watch=std::make_unique<Watch>(std::move(plan),fs::absolute(root),include);
}
void RenderQueue::stopObserving(){
    if(watch)retiring=std::move(watch->pending);
    watch.reset();
}
void RenderQueue::updateFolder(bool video){
    if(!watch)return;
    try{
        if(ready(watch->pending)){
            auto files=watch->source.changed(watch->pending.get(),now());
            if(!video)std::erase_if(files,[](auto& f){return isVideo(f);});
            if(!files.empty())add(watch->plan,files);
            watch->next=now()+1.;
        }
        if(!watch->pending.valid()&&now()>=watch->next)
            watch->pending=std::async(std::launch::async,FolderSource::read,watch->root);
    }catch(const std::exception& e){warning=e.what();stopObserving();}
}
void RenderQueue::pause(bool value){
    {std::lock_guard lock(guard);hold=value;}
    changed.notify_all();
}
void RenderQueue::cancel(JobNumber id){
    {std::lock_guard lock(guard);
        for(auto& t:entries)if(t->id==id||!id){
            if(t->state==RenderState::Waiting){t->state=RenderState::Cancelled;--unfinished;}
            if(t->state==RenderState::Running)t->cancel=true;
        }
    }
    changed.notify_all();
}
void RenderQueue::cancelAll(){cancel(0);}
void RenderQueue::clear(){std::erase_if(entries,[](auto& t){return !t->pending();});}
void RenderQueue::retry(JobNumber id){
    for(auto& t:entries)if(t->id==id&&(t->state==RenderState::Cancelled||t->state==RenderState::Failed)){
        t->cancel=false;t->progress=0;t->state=RenderState::Waiting;++unfinished;t->error.clear();t->duration=0;
    }
}
void RenderQueue::advance(JobNumber id){
    auto waiting=[](auto& t){return t->state==RenderState::Waiting;};
    auto it=std::find_if(entries.begin(),entries.end(),[&](auto& t){return t->id==id&&waiting(t);});
    if(it!=entries.end())std::rotate(std::find_if(entries.begin(),it,waiting),it,it+1);
}
int RenderQueue::pending()const{
    return unfinished;
}
int RenderQueue::running()const{
    return int(std::count_if(entries.begin(),entries.end(),[](auto& t){return t->state==RenderState::Running;}));
}
float RenderQueue::fraction()const{
    float value=0;int n=0;
    for(auto& t:entries)if(t->pending()){value+=t->progress.load();++n;}
    return value/std::max(n,1);
}
RenderResult RenderQueue::run(RenderJob& t,const Paths& paths){
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
    AudioWorkers::background(true);
    auto step=[&](float v){
        if(t.cancel)throw Cancelled();
        if(hold){
            std::unique_lock lock(guard);
            changed.wait(lock,[&](){return !hold||t.cancel;});
            if(t.cancel)throw Cancelled();
        }
        t.progress=std::max(t.progress.load(),v);
    };
    step(0);
    Project p=*t.plan.mix;
    RenderOptions settings=t.plan.preset.settings;
    settings.format=t.format;
    float start=0;
    if(t.plan.external){
        auto src=importMedia(t.input,paths,[&](float x){step(.15f*x);});
        p.addTrack(utf8(t.input.stem())).clips.emplace_back(Clip::audio(src));
        start=.15f;
    }
    TemporaryFile work(t.plan.folder/(".mlq-"+std::to_string(newId())+formats[t.format].suffix));
    TemporaryFile txt(reportName(work.name));
    auto scan=exportMix(std::move(p),paths,work.name,settings,[&](float x){step(std::lerp(start,.999f,x));});
    step(.999f);
    Path dest=publishOutput(work.name,t.plan.folder,t.name,t.format,settings.report);
    t.progress=1;
    return {std::move(scan),std::move(dest)};
}
void RenderQueue::poll(const Paths& paths,int workers,bool video){
    updateFolder(video);
    if(!unfinished)return;
    int available=clamp(workers,1,4);
    for(auto& p:entries)if(p->state==RenderState::Running){
        auto& t=*p;
        if(!ready(t.worker)){--available;continue;}
        try{
            t.result=t.worker.get();
            t.state=RenderState::Done;
            t.plan.mix.reset();
        }catch(const Cancelled&){t.state=RenderState::Cancelled;}
        catch(const std::exception& e){t.error=e.what();t.state=RenderState::Failed;}
        catch(...){t.error=tr("Ошибка рендера","Render failed");t.state=RenderState::Failed;}
        --unfinished;t.duration=now()-t.started;
    }
    if(hold||available<=0)return;
    for(auto& p:entries)if(p->state==RenderState::Waiting){
        auto& t=*p;t.started=now();
        try{
            t.worker=std::async(std::launch::async,[this,&t,paths]{return run(t,paths);});
            t.state=RenderState::Running;
        }catch(const std::exception& e){t.error=e.what();t.state=RenderState::Failed;--unfinished;}
        if(--available<=0)break;
    }
}
}