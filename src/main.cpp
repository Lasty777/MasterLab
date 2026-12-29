#include "ui/studio.hpp"
#include <SDL3/SDL_main.h>

int main(int argc,char** argv){
    ml::string_view mode=argc>1?argv[1]:"";
    bool test=mode=="--snapshot"||mode=="--selftest"||mode=="--selftest-gpu";
    if(test)SDL_SetHint(SDL_HINT_AUDIO_DRIVER,"dummy");
    SDL_SetHint(SDL_HINT_APP_NAME,"MasterLab");
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH,"1");
    SDL_SetAppMetadata("MasterLab","2.0.0","studio.masterlab.Desktop");
    SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI,"composition");
    if(!SDL_Init(SDL_INIT_VIDEO|SDL_INIT_AUDIO|SDL_INIT_EVENTS)){
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"MasterLab",SDL_GetError(),nullptr);
        return 2;
    }
    SDL_Window* win{};SDL_Renderer* render{};
    int result=0;
    try{
        auto paths=ml::Paths::discover();
        SDL_Rect display{0,0,1440,900};
        SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(),&display);
        int w=std::min(1610,display.w-64),h=std::min(990,display.h-62);
        if(test&&mode!="--snapshot"){w=1366;h=768;}
        else if(test){
            w=argc>3?ml::clamp(std::atoi(argv[3]),850,3840):1536;
            h=argc>4?ml::clamp(std::atoi(argv[4]),530,2160):940;
        }
        SDL_WindowFlags flags=SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIDDEN|SDL_WINDOW_HIGH_PIXEL_DENSITY;
#ifndef __APPLE__
        flags|=SDL_WINDOW_BORDERLESS;
#endif
        win=SDL_CreateWindow("MasterLab",std::max(800,w),std::max(500,h),flags);
        if(!win)throw ml::Error(SDL_GetError());
        SDL_SetWindowMinimumSize(win,std::min(display.w-24,950),std::min(display.h-24,578));
        ml::Preferences initial;
        ml::string loadError;
        if(!test)try{initial.read(paths);}catch(const std::exception& e){loadError=e.what();}
        const bool software=test?mode!="--selftest-gpu":initial.software;
        render=SDL_CreateRenderer(win,software?"software":nullptr);
        if(!render)render=SDL_CreateRenderer(win,software?nullptr:"software");
        if(!render)throw ml::Error(SDL_GetError());
        SDL_SetRenderVSync(render,0);
        auto app=std::make_unique<ml::ui::Studio>(std::move(paths),win,render,test,std::move(initial),std::move(loadError));
        result=app->run(argc,argv);
    }catch(const std::exception& e){
        if(!test)SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"MasterLab",e.what(),win);
        else SDL_Log("MasterLab: %s",e.what());
        result=1;
    }
    if(render)SDL_DestroyRenderer(render);
    if(win)SDL_DestroyWindow(win);
    SDL_Quit();
    return result;
}
