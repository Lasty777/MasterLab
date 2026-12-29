#include "ui/display_mode.hpp"
#include <iostream>

int main(){
    using namespace ml::ui::display;
    if(option("--windowed")!=Windowed||option("--maximized")!=Maximized||
       option("--fullscreen")!=Fullscreen||option("my project.mlab")!=-1)return 1;
    // Never open a window on the developer's desktop.
    SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER,"dummy",SDL_HINT_OVERRIDE);
    if(!SDL_Init(SDL_INIT_VIDEO)){std::cerr<<SDL_GetError();return 2;}
    SDL_Rect desktop{};
    if(!SDL_GetDisplayBounds(SDL_GetPrimaryDisplay(),&desktop))return 3;
    auto create=[](){return SDL_CreateWindow("Frame test",640,480,SDL_WINDOW_HIDDEN|SDL_WINDOW_RESIZABLE|SDL_WINDOW_BORDERLESS);};
    auto* window=create();
    if(!window||!show(window,Fullscreen))return 4;
    SDL_SyncWindow(window);SDL_PumpEvents();
    int w{},h{};SDL_GetWindowSize(window,&w,&h);
    std::cout<<"SDL driver "<<SDL_GetCurrentVideoDriver()<<", display "<<desktop.w<<"x"<<desktop.h
         <<", window "<<w<<"x"<<h<<", full "<<fullscreen(window)<<"\n";
    if(!fullscreen(window)||SDL_GetWindowFullscreenMode(window)!=nullptr)return 5;
    if(w!=desktop.w||h!=desktop.h)return 6;
    if(!toggle(window)||fullscreen(window))return 7;
    SDL_GetWindowSize(window,&w,&h);
    if(w!=640||h!=480)return 8;
    if(!toggle(window)||!fullscreen(window))return 9;
    SDL_DestroyWindow(window);
    window=create();
    if(!window||!show(window,Windowed)||fullscreen(window))return 10;
    SDL_GetWindowSize(window,&w,&h);
    if(w!=640||h!=480)return 11;
    SDL_DestroyWindow(window);
    window=create();
    if(!window||!show(window,Maximized)||fullscreen(window))return 12;
    SDL_DestroyWindow(window);
    SDL_Quit();
    std::cout<<"Launch flags, full desktop without changing video mode and restore OK\n";
}
