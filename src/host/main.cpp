#include "effect.hpp"
#include <SDL3/SDL_main.h>
#include <iostream>
#ifdef _WIN32
#include <windows.h>
#include <objbase.h>
#elif __APPLE__
#include <dlfcn.h>
#else
#include <sys/resource.h>
#endif

namespace ml::plug {
#ifdef __APPLE__
template<class T>T symbol(const char* name){return reinterpret_cast<T>(dlsym(RTLD_DEFAULT,name));}
static void* cocoaBundle(const Path& file) {
    auto makeUrl=symbol<void*(*)(void*,const uint8_t*,long,bool)>("CFURLCreateFromFileSystemRepresentation");
    auto makeBundle=symbol<void*(*)(void*,void*)>("CFBundleCreate");
    auto release=symbol<void(*)(void*)>("CFRelease");
    if(!makeUrl||!makeBundle||!release)return nullptr;
    auto s=utf8(file);
    auto url=makeUrl(nullptr,reinterpret_cast<const uint8_t*>(s.data()),long(s.size()),true);
    if(!url)return nullptr;
    auto b=makeBundle(nullptr,url);release(url);return b;
}
#endif
Module::Module(Wire& w) {
    auto file=path(str(w.location));
    auto location=binaryIn(file);
    handle=SDL_LoadObject(utf8(location).c_str());
    if(!handle)throw Error(SDL_GetError());
    vst3=w.kind==Kind::Vst3;
    if(vst3) {
#ifdef _WIN32
        auto init=find<bool(*)()>("InitDll");
        initialized=!init||init();
#elif __APPLE__
        bundle=cocoaBundle(file);
        auto init=find<bool(*)(void*)>("bundleEntry");
        initialized=!init||init(bundle);
#else
        auto init=find<bool(*)(void*)>("ModuleEntry");
        initialized=!init||init(reinterpret_cast<void*>(handle));
#endif
        if(!initialized)throw Error("VST3 module did not initialize");
    }
}
Module::~Module(){
    if(vst3&&initialized) {
#ifdef _WIN32
        auto exit=find<bool(*)()>("ExitDll");
#elif __APPLE__
        auto exit=find<bool(*)()>("bundleExit");
#else
        auto exit=find<bool(*)()>("ModuleExit");
#endif
        if(exit)exit();
    }
    if(handle)SDL_UnloadObject(handle);
#ifdef __APPLE__
    if(bundle)if(auto release=symbol<void(*)(void*)>("CFRelease"))release(bundle);
#endif
}
void* Effect::nativeWindow(int width,int height) {
    if(!window) {
        auto title=str(w.classes[0].name)+"  ·  MasterLab";
        window=SDL_CreateWindow(title.c_str(),clamp(width,32,8192),clamp(height,32,8192),SDL_WINDOW_HIDDEN);
        if(!window)return nullptr;
    }
    auto props=SDL_GetWindowProperties(window);
#ifdef _WIN32
    return SDL_GetPointerProperty(props,SDL_PROP_WINDOW_WIN32_HWND_POINTER,nullptr);
#elif __APPLE__
    auto win=SDL_GetPointerProperty(props,SDL_PROP_WINDOW_COCOA_WINDOW_POINTER,nullptr);
    auto selector=symbol<void*(*)(const char*)>("sel_registerName");
    auto message=symbol<void*(*)(void*,void*)>("objc_msgSend");
    return win&&selector&&message?message(win,selector("contentView")):nullptr;
#else
    return reinterpret_cast<void*>(intptr_t(SDL_GetNumberProperty(props,SDL_PROP_WINDOW_X11_WINDOW_NUMBER,0)));
#endif
}
void Effect::resize(int x,int y) {
    if(window&&x>0&&y>0)SDL_SetWindowSize(window,clamp(x,32,8192),clamp(y,32,8192));
}
void Effect::show(){if(window){if(!SDL_getenv("MASTERLAB_TEST_HIDDEN")){SDL_ShowWindow(window);SDL_RaiseWindow(window);}w.editorOpen=1;}}
Effect::~Effect(){closeWindow();}
void Effect::closeWindow(){if(window)SDL_DestroyWindow(window);window=nullptr;w.editorOpen=0;editable.clear();}
void Effect::nativeEdit(uint32_t id,EditPhase phase,float value){
    // Processor notifications, host automation, state restoration and
    // mirrored controller values must never re-enter recorded automation.
    if(!SDL_IsMainThread()||!window||quiet||!std::isfinite(value))return;
    auto it=editable.find(id);
    if(it==editable.end())return;
    auto& m=it->second;
    if(phase==EditPhase::Begin)m.held=true;
    if(phase==EditPhase::End)m.held=false;
    EditorMove edge;
    edge.phase=phase;edge.id=id;edge.index=m.index;edge.before=m.previous;
    edge.value=phase==EditPhase::Value?clamp(value,0.f,1.f):m.previous;
    edge.held=m.held;edge.stamp=now();
    copy(edge.name,m.name);
    m.previous=edge.value;
    w.edits.push(edge);
}
void Effect::updateEditorValue(uint32_t id,float value){
    if(!window)return;
    if(auto it=editable.find(id);it!=editable.end()&&!it->second.held)it->second.previous=clamp(finite(value),0.f,1.f);
}
bool Effect::control(){
    struct Reset {bool& silent;~Reset(){silent=false;}} reset{quiet};
    quiet=w.command!=Command::OpenEditor&&w.command!=Command::CloseEditor;
    switch(w.command){
        case Command::OpenEditor:if(w.editorOpen){show();return true;}return editor(true);
        case Command::CloseEditor:return editor(false);
        case Command::Prepare:return prepare();
        case Command::SaveProgram:case Command::Save:w.stateSize=0;return save();
        case Command::Restore:return w.stateSize>0&&w.stateSize<=maxState&&restore();
        case Command::Set:if(w.index<0||w.index>=w.numParameters)return false;
            if(set(w.index,clamp(w.value,0.f,1.f))){++w.revision;return true;}return false;
        case Command::Parameters:
            w.returned=0;
            for(int i=std::max(0,w.index);i<std::min(w.numParameters,w.index+pageSize);++i){
                auto& a=w.params[w.returned];a={};a.index=i;
                if(param(i,a))++w.returned;
            }
            return true;
        default:return false;
    }
}
static int run(Channel& channel){
    Wire& w=*channel.data;
    if(!SDL_Init(SDL_INIT_VIDEO))throw Error(SDL_GetError());
    Module module(w);
    auto fx=w.kind==Kind::Vst3?loadVst3(module,w):loadVst2(module,w);
    if(!w.probe && (!fx||!fx->prepare()))throw Error("Plug-in rejected the audio format");
    w.alive=1;w.ready=1;channel.post(Signal::Ready);
    if(w.probe) return 0;
    std::atomic<bool> stop{false};
    std::mutex processor;
    std::thread audio([&]{
        SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH);
        while(!stop.load()){
            if(!channel.wait(Signal::Process,250))continue;
            if(stop.load())break;
            try {
                std::lock_guard lock(processor);
                w.good=w.samples>0 && w.samples<=blockMax&&fx->process();
            } catch(...) {w.good=0;}
            channel.post(Signal::Done);
        }
    });
    try {
        double check=0;
        while(true){
            if(now()>check){
                if(!channel.parentAlive())break;
                check=now()+.5;
            }
            SDL_Event e;
            while(SDL_PollEvent(&e)) {
                if(e.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED||e.type==SDL_EVENT_QUIT)fx->editor(false);
            }
            fx->idle();
            if(!channel.wait(Signal::Control,w.editorOpen?6:15))continue;
            if(w.command==Command::Quit)break;
            w.ok=0;
            try {
                std::unique_lock lock(processor,std::defer_lock);
                if(w.command==Command::Prepare||w.command==Command::Restore||w.command==Command::Save||w.command==Command::SaveProgram)lock.lock();
                w.ok=fx->control();
            }catch(const std::exception& e){copy(w.error,e.what());}
            channel.post(Signal::Response);
        }
    } catch(...) {copy(w.error,"Plug-in editor error");}
    stop=true;channel.post(Signal::Process);audio.join();w.alive=0;
    fx->editor(false);fx->shutdown();
    return 0;
}
}
int main(int argc,char** argv){
    using namespace ml::plug;
    if(argc!=3||std::strcmp(argv[1],"--channel")!=0)return 2;
#ifdef _WIN32
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    auto init=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
#elif defined(__linux__)
    rlimit core{0,0};setrlimit(RLIMIT_CORE,&core);
#endif
    int result=1;
    try {
        Channel link(argv[2]);
        try {result=run(link);}
        catch(const std::exception& e) {copy(link.data->error,e.what());link.data->ready=0;link.post(Signal::Ready);}
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';}
    SDL_Quit();
#ifdef _WIN32
    if(SUCCEEDED(init))CoUninitialize();
#endif
    return result;
}
