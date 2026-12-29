#pragma once
#include "common.hpp"
#include <SDL3/SDL.h>
namespace ml {
class ChildProcess {
    SDL_Process* child{};
    int exitCode{-1};
    bool finished{};
public:
    ChildProcess()=default;
    ChildProcess(const ChildProcess&)=delete;
    ~ChildProcess() {
        if(!child)return;
        if(!done()) {
            SDL_KillProcess(child,true);
            SDL_WaitProcess(child,true,&exitCode);
        }
        SDL_DestroyProcess(child);
    }
    void start(const Path& exe,const vector<string>& args,bool quiet=true) {
        if(child)throw Error("Process already started");
        if(!fs::is_regular_file(exe))throw Error("Missing component: "+utf8(exe.filename()));
        auto program=utf8(fs::absolute(exe));
        vector<const char*> argv{program.c_str()};
        for(auto& a:args)argv.push_back(a.c_str());
        argv.push_back(nullptr);
        auto props=SDL_CreateProperties();
        SDL_SetPointerProperty(props,SDL_PROP_PROCESS_CREATE_ARGS_POINTER,argv.data());
        SDL_SetNumberProperty(props,SDL_PROP_PROCESS_CREATE_STDIN_NUMBER,SDL_PROCESS_STDIO_NULL);
        if(quiet) {
            SDL_SetNumberProperty(props,SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER,SDL_PROCESS_STDIO_NULL);
            SDL_SetNumberProperty(props,SDL_PROP_PROCESS_CREATE_STDERR_NUMBER,SDL_PROCESS_STDIO_NULL);
        }
        child=SDL_CreateProcessWithProperties(props);
        SDL_DestroyProperties(props);
        if(!child)throw Error(utf8(exe.filename())+" — "+SDL_GetError());
    }
    bool done() {
        if(!child)return true;
        if(!finished)finished=SDL_WaitProcess(child,false,&exitCode);
        return finished;
    }
    int result() const{return exitCode;}
    void wait(int millis) {
        for(int ms=0;ms<millis && !done();ms+=5)SDL_Delay(5);
    }
};
inline Path executable(const Path& base,string name) {
#ifdef _WIN32
    name+=".exe";
#endif
    return base/path(name);
}
}
