#pragma once
#include <SDL3/SDL.h>
#include <string_view>

namespace ml::ui::display {
enum Launch { Fullscreen, Maximized, Windowed };

inline int option(std::string_view option){
    if(option=="--fullscreen")return Fullscreen;
    if(option=="--maximized")return Maximized;
    if(option=="--windowed")return Windowed;
    return -1;
}
inline bool fullscreen(SDL_Window* w){
    return (SDL_GetWindowFlags(w)&SDL_WINDOW_FULLSCREEN)!=0;
}
inline bool toggle(SDL_Window* w){
    return SDL_SetWindowFullscreen(w,!fullscreen(w));
}
inline bool show(SDL_Window* w,int mode){
    // SDL queues the initial state while the window is still hidden. Leave
    // the display mode unset to keep the current desktop size and refresh rate.
    if(mode==Fullscreen&&!SDL_SetWindowFullscreen(w,true))mode=Maximized;
    if(mode==Maximized)SDL_MaximizeWindow(w);
    if(!SDL_ShowWindow(w))return false;
#ifndef __APPLE__
    if(mode==Fullscreen&&!fullscreen(w)){
        // X11 may defer the request to its window manager.
        const bool synced=SDL_SyncWindow(w);
        if(synced&&!fullscreen(w))SDL_MaximizeWindow(w);
    }
#endif
    return true;
}
}
