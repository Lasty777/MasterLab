#include "backend.hpp"
#include <windows.h>
#include <objbase.h>

namespace ml::card {
Device::~Device(){
    if(driver)driver->lpVtbl->release(driver);
    if(window)DestroyWindow(HWND(window));
}
void Device::open(const string& name){
    // Accept a registered interface name, never a path from a project.
    if(name.empty()||name.size()>768||name.find_first_of("\\/")!=string::npos)
        throw Error(tr("Некорректное имя ASIO","Invalid ASIO interface name"));
    auto key=std::wstring(L"SOFTWARE\\ASIO\\")+path(name).wstring();
    wchar_t text[64]{};
    DWORD size=sizeof(text);
    auto rc=RegGetValueW(HKEY_LOCAL_MACHINE,key.c_str(),L"CLSID",RRF_RT_REG_SZ|RRF_SUBKEY_WOW6464KEY,nullptr,text,&size);
    CLSID cls{};
    if(rc!=ERROR_SUCCESS||text[0]!=L'{'||FAILED(CLSIDFromString(text,&cls)))
        throw Error(tr("Драйвер ASIO x64 не найден","Registered x64 ASIO driver was not found"));
    window=CreateWindowExW(0,L"STATIC",L"MasterLab ASIO",WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,
                           400,320,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!window)throw Error("Could not initialize the ASIO event window");
    if(FAILED(CoCreateInstance(cls,nullptr,CLSCTX_INPROC_SERVER,cls,reinterpret_cast<void**>(&driver))))
        throw Error(tr("Ошибка загрузки ASIO x64. Проверьте драйвер устройства.","Cannot load x64 ASIO. Check the device driver."));
}
void Device::pump(){
    MSG message{};
    for(int i=0;i<64&&PeekMessageW(&message,nullptr,0,0,PM_REMOVE);++i){
        if(message.message==WM_QUIT)throw Error("ASIO process was closed");
        TranslateMessage(&message);DispatchMessageW(&message);
    }
}
}
