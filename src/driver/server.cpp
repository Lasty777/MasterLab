#include "backend.hpp"
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <iostream>
#ifdef _WIN32
#include <windows.h>
#include <objbase.h>
#endif
int main(int argc,char** argv){
    using namespace ml;
    if(argc!=3||string_view(argv[1])!="--device")return 2;
#ifdef _WIN32
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    auto com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
#endif
    int result=1;
    try{
        plug::Channel pipe(argv[2]);
        auto& packet=*reinterpret_cast<card::Packet*>(pipe.data->state);
        try{
            if(packet.tag!=card::protocol||packet.bytes!=sizeof(packet)||!pipe.parentAlive())
                throw Error("Incompatible audio process");
            english=pipe.data->mode!=0;
            result=card::serve(pipe,packet,plug::str(pipe.data->location));
        }catch(const std::exception& e){
            plug::copy(pipe.data->error,e.what());
            packet.fault.store(uint32_t(card::Fault::Stopped),std::memory_order_release);
            pipe.post(plug::Signal::Ready);pipe.post(plug::Signal::Done);
        }
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';}
#ifdef _WIN32
    if(SUCCEEDED(com))CoUninitialize();
#endif
    return result;
}
