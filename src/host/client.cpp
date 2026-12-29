#include "protocol.hpp"
#include "process.hpp"
#include <set>

namespace ml::plug {
bool isPlugin(const Path& file) {
    auto x=ext(file);
#ifdef _WIN32
    return x==".vst3"||x==".dll";
#elif __APPLE__
    return x==".vst3"||x==".vst";
#else
    return x==".vst3"||x==".so";
#endif
}
Path binaryIn(const Path& file){
    if(!fs::is_directory(file))return file;
    auto contents=file/"Contents";
#ifdef _WIN32
    for(auto arch:{"x86_64-win","x86-win","i386-win"}){
        auto direct=contents/arch/file.filename();
        if(fs::is_regular_file(direct))return direct;
        if(fs::is_directory(contents/arch))
            for(auto& it:fs::directory_iterator(contents/arch))
                if(ext(it.path())==".vst3"&&it.is_regular_file())return it.path();
    }
#elif __APPLE__
    auto dir=contents/"MacOS";
    auto direct=dir/file.stem();
    if(fs::is_regular_file(direct))return direct;
    if(fs::is_directory(dir))
        for(auto& it:fs::directory_iterator(dir))if(it.is_regular_file()&&!utf8(it.path().filename()).starts_with('.'))return it.path();
#else
#if defined(__aarch64__)
    auto dir=contents/"aarch64-linux";
#else
    auto dir=contents/"x86_64-linux";
#endif
    auto direct=dir/file.stem();direct+=".so";
    if(fs::is_regular_file(direct))return direct;
    if(fs::is_directory(dir))
        for(auto& it:fs::directory_iterator(dir))
            if(ext(it.path())==".so"&&it.is_regular_file())return it.path();
#endif
    throw Error("No compatible binary in "+utf8(file.filename()));
}
int architecture(const Path& file) {
    auto bin=binaryIn(file);
    if(!fs::is_regular_file(bin))throw Error("Plug-in file is missing");
#if defined(_WIN32)
    std::ifstream f(bin,std::ios::binary);
    uint16_t dos{},machine{};uint32_t off{},sig{};
    f.read(reinterpret_cast<char*>(&dos),2);
    f.seekg(0x3c);f.read(reinterpret_cast<char*>(&off),4);
    if(dos==0x5a4d && off<16777216){
        f.seekg(off);f.read(reinterpret_cast<char*>(&sig),4).read(reinterpret_cast<char*>(&machine),2);
        if(sig==0x4550&&machine==0x14c)return 32;
        if(sig==0x4550&&machine==0x8664)return 64;
    }
    throw Error("Unsupported Windows plug-in architecture");
#else
    return sizeof(void*)*8;
#endif
}
vector<Path> standardFolders() {
    vector<Path> dirs;
    auto add=[&](const char* parent,const char* rel){
        auto dir=SDL_getenv(parent);
#ifdef _WIN32
        // The SDL environment uses case-sensitive keys even on Windows.
        if(!dir){
            char** values=SDL_GetEnvironmentVariables(SDL_GetEnvironment());
            if(values){
                auto n=std::strlen(parent);
                for(auto it=values;*it;++it)if(!SDL_strncasecmp(*it,parent,n)&&(*it)[n]=='='&&(*it)[n+1]){
                    dirs.push_back(path(*it+n+1)/rel);break;
                }
                SDL_free(values);
            }
            return;
        }
#endif
        if(dir&&*dir)dirs.push_back(path(dir)/rel);
    };
#ifdef _WIN32
    add("CommonProgramFiles","VST3");add("CommonProgramFiles(x86)","VST3");
    add("LOCALAPPDATA","Programs/Common/VST3");
    for(auto* root:{"ProgramFiles","ProgramFiles(x86)"}) {
        add(root,"VstPlugins");add(root,"Steinberg/VstPlugins");add(root,"Common Files/VST2");
    }
#elif __APPLE__
    dirs={"/Library/Audio/Plug-Ins/VST","/Library/Audio/Plug-Ins/VST3"};
    add("HOME","Library/Audio/Plug-Ins/VST");add("HOME","Library/Audio/Plug-Ins/VST3");
#else
    dirs={"/usr/lib/vst","/usr/local/lib/vst","/usr/lib/vst3","/usr/local/lib/vst3","/usr/lib/x86_64-linux-gnu/vst","/usr/lib/x86_64-linux-gnu/vst3"};
    add("HOME",".vst");add("HOME",".vst3");
#endif
    return dirs;
}
vector<Path> candidates(const vector<Path>& folders){
    std::set<Path> paths;
    for(const auto& folder:folders){
        std::error_code ec;
        if(isPlugin(folder)){paths.insert(folder);continue;}
        if(!fs::is_directory(folder,ec))continue;
        fs::recursive_directory_iterator it(folder,fs::directory_options::skip_permission_denied,ec),end;
        for(;it!=end&&!ec;it.increment(ec)){
            if(it.depth()>12){it.disable_recursion_pending();continue;}
            if(!isPlugin(it->path()))continue;
            if(it->is_directory(ec))it.disable_recursion_pending();
            paths.insert(it->path().lexically_normal());
        }
    }
    return {paths.begin(),paths.end()};
}

struct Bridge::Impl {
    Channel ipc;
    Wire* w{ipc.data};
    ChildProcess proc;
    std::atomic<bool> bad{false};
    std::mutex controls;
    bool started{};
    int64_t expectedFrame{-1},continuous{};
    std::array<uint16_t,128> held{};
    Impl(const Path& dir,const Info& info,bool probe,int rate,int timeout) {
        const auto location=utf8(fs::absolute(info.file));
        if(location.size()>=sizeof w->location)throw Error("Plug-in path is too long");
        copy(w->location,location);copy(w->uid,info.uid);
        w->kind=info.kind;w->rate=rate;w->probe=probe;
        auto exe=executable(dir,info.bits==32?"MasterLabHost32":"MasterLabHost");
        proc.start(exe,{"--channel",ipc.token});
        auto deadline=now()+timeout*.001;
        while(!ipc.wait(Signal::Ready,15)){
            // A probe may post Ready and exit between a timed wait and the
            // process-status check. Drain its last signal before reporting an exit.
            if(proc.done()){
                if(ipc.wait(Signal::Ready,0)&&(!w->ready||probe))break;
                throw Error(fmt("Plug-in host exited during startup (code %d)",proc.result()));
            }
            if(now()>deadline){
                if(ipc.wait(Signal::Ready,0))break;
                throw Error("Plug-in timed out");
            }
        }
        if(!w->ready)throw Error(str(w->error).empty()?"Unsupported plug-in":str(w->error));
        started=!probe;
        if(probe)proc.wait(100);
    }
    ~Impl() {
        if(started && !proc.done()){
            w->command=Command::Quit;ipc.post(Signal::Control);proc.wait(400);
        }
    }
    bool call(Command cmd,int wait=1500) {
        if(bad||proc.done()){bad=true;return false;}
        w->command=cmd;
        ipc.post(Signal::Control);
        for(int elapsed=0;elapsed<wait;elapsed+=20) {
            if(ipc.wait(Signal::Response,20))return w->ok!=0;
            if(proc.done())break;
        }
        bad=true;
        return false;
    }
};
Bridge::Bridge(std::unique_ptr<Impl> instance):p(std::move(instance)){}
Bridge::~Bridge()=default;
vector<Info> Bridge::inspect(const Path& programDir,const Path& file,int timeoutMs){
    if(!isPlugin(file))throw Error("Expected a VST2 or VST3 plug-in");
    Info info;info.file=fs::absolute(file);
    info.kind=ext(file)==".vst3"?Kind::Vst3:Kind::Vst2;
    info.bits=architecture(file);
    Impl instance(programDir,info,true,48000,timeoutMs);
    vector<Info> result;
    auto* w=instance.w;
    for(int i=0;i<clamp(w->classCount,0,maxClasses);++i){
        auto& desc=w->classes[i];
        info.name=str(desc.name);info.vendor=str(desc.vendor);info.uid=str(desc.uid);
        info.instrument=desc.instrument!=0;
        if(info.name.empty())info.name=utf8(file.stem());
        result.push_back(info);
    }
    if(result.empty())throw Error("No audio plug-ins in module");
    return result;
}
shared_ptr<Bridge> Bridge::create(const Path& programDir,const Info& info,int rate,std::span<const uint8_t> state){
    if(!isPlugin(info.file)||!fs::exists(info.file))throw Error("Plug-in file is unavailable");
    auto base=info;
    base.bits=architecture(base.file);
    auto br=shared_ptr<Bridge>(new Bridge(std::make_unique<Impl>(programDir,base,false,rate,30000)));
    if(!state.empty()&&!br->restore(state))throw Error("Plug-in rejected the saved state");
    return br;
}
bool Bridge::hasSidechain()const{return p->w->auxiliary!=0;}
bool Bridge::process(Frame* audio,int n,int64_t frame,double bpm,const MidiBuffer& notes,bool offline,
                     std::span<const Change> changes,const Frame* side,BeatClock clock){
    auto* w=p->w;
    if(p->bad||n<1||n>blockMax)return false;
    for(int i=0;i<n;++i){w->in[0][i]=audio[i].l;w->in[1][i]=audio[i].r;}
    w->frame=frame;w->bpm=bpm;w->samples=n;w->transport=1;
    w->clock=clock;w->continuous=p->continuous;p->continuous+=n;
    w->hasSide=side&&w->auxiliary;
    if(w->hasSide)for(int i=0;i<n;++i){w->side[0][i]=side[i].l;w->side[1][i]=side[i].r;}
    w->changeCount=int(std::min<size_t>(changes.size(),maxEvents));
    if(w->changeCount)std::memcpy(w->changes,changes.data(),w->changeCount*sizeof(Change));
    w->eventCount=0;
    if(p->expectedFrame!=frame){
        for(int i=0;i<128;++i)if(p->held[i]){
            for(int ch=0;ch<16&&w->eventCount<maxEvents;++ch)if(p->held[i]&(1u<<ch))
                w->events[w->eventCount++]={0,uint8_t(128|ch),uint8_t(i),0,0};
            p->held[i]=0;
        }
    }
    for(int i=0;i<notes.count&&w->eventCount<maxEvents;++i){
        auto e=notes.events[i];
        int type=e.status&240;
        auto bit=uint16_t(1u<<(e.status&15));
        if((type==128||type==144)&&e.key<128){
            if(type==144&&e.value)p->held[e.key]|=bit;
            else p->held[e.key]&=~bit;
        }else if(type==176&&(e.key==120||e.key==123)){
            // VST3 instruments don't necessarily implement CC 120 / 123.
            // Send real note-offs to the plug-in for every tracked key.
            for(int key=0;key<128;++key)if(p->held[key]&bit){
                if(w->eventCount>=maxEvents)break;
                w->events[w->eventCount++]={e.sample,uint8_t(128|(e.status&15)),uint8_t(key),0,0};
                p->held[key]&=~bit;
            }
        }
        if(w->eventCount<maxEvents)w->events[w->eventCount++]=e;
    }
    p->expectedFrame=frame+n;
    p->ipc.post(Signal::Process);
    if(!p->ipc.wait(Signal::Done,offline?5000:120)||!w->good){
        p->bad=true;return false;
    }
    for(int i=0;i<n;++i) audio[i]={clamp(finite(w->out[0][i]),-64.f,64.f),clamp(finite(w->out[1][i]),-64.f,64.f)};
    return true;
}
bool Bridge::prepare(int rate,bool offline) {
    std::lock_guard lock(p->controls);
    p->w->rate=rate;p->w->mode=offline;
    return p->call(Command::Prepare,10000);
}
bool Bridge::openEditor(){std::lock_guard lock(p->controls);return p->call(Command::OpenEditor,12000);}
bool Bridge::closeEditor(){std::lock_guard lock(p->controls);return p->call(Command::CloseEditor);}
bool Bridge::hasEditor() const {return p->w->editor!=0;}
bool Bridge::editorOpen() const {return p->w->editorOpen!=0;}
int Bridge::parameterCount() const {return clamp(p->w->numParameters,0,65536);}
int Bridge::latency() const {return clamp(p->w->latency,0,768000);}
int Bridge::revision() const {return p->w->revision;}
bool Bridge::editorMove(EditorMove& out){
    if(!p->w->edits.pop(out))return false;
    if(out.index<0||out.index>=parameterCount()||out.phase<EditPhase::Begin||out.phase>EditPhase::End||
       !std::isfinite(out.before)||!std::isfinite(out.value)){
        // Ignore invalid or obsolete parameter slots from a reconfigured editor.
        out.index=-1;
    }else{
        out.before=clamp(out.before,0.f,1.f);out.value=clamp(out.value,0.f,1.f);
        out.name[sizeof(out.name)-1]=0;
    }
    return true;
}
uint32_t Bridge::lostEdits(){
    auto& pipe=p->w->edits;
    return pipe.lost.load(std::memory_order_relaxed)?pipe.lost.exchange(0):0;
}
void Bridge::forgetEdits(){
    auto& pipe=p->w->edits;
    auto h=pipe.head.load(std::memory_order_acquire);
    if(pipe.tail.load(std::memory_order_relaxed)!=h)pipe.tail.store(h,std::memory_order_release);
    if(pipe.lost.load(std::memory_order_relaxed))pipe.lost.store(0,std::memory_order_relaxed);
}
bool Bridge::healthy() const {return !p->bad&&p->w->alive!=0;}
string Bridge::message() const {return str(p->w->error);}
vector<Parameter> Bridge::parameters(int start) {
    std::lock_guard lock(p->controls);
    p->w->index=start;
    if(!p->call(Command::Parameters))return {};
    return {p->w->params,p->w->params+clamp(p->w->returned,0,pageSize)};
}
bool Bridge::set(int index,float value) {
    std::lock_guard lock(p->controls);
    p->w->index=index;p->w->value=clamp(value,0.f,1.f);
    return p->call(Command::Set);
}
vector<uint8_t> Bridge::save(bool program,int32_t* version) {
    std::lock_guard lock(p->controls);
    p->w->index=0;
    if(!p->call(program?Command::SaveProgram:Command::Save,10000))throw Error("Plug-in state could not be saved");
    if(version)*version=p->w->index;
    int n=p->w->stateSize;
    if(n<0||n>maxState)throw Error("Invalid plug-in state size");
    return {p->w->state,p->w->state+n};
}
bool Bridge::restore(std::span<const uint8_t> state){
    if(state.size()>maxState)return false;
    if(state.empty())return true;
    std::lock_guard lock(p->controls);
    p->w->stateSize=int(state.size());
    std::memcpy(p->w->state,state.data(),state.size());
    return p->call(Command::Restore,10000);
}
}
