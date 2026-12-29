#include "host/v2abi.hpp"
#include <cstring>
#include <cstdlib>
#include <cmath>
using namespace ml::plug::v2;
static Unit unit{};
static float gain=.5f;
static bool note{},running{},held{};
static Messages* events{};
static Exchange host;
static intptr dispatch(Unit*,int op,int i,intptr v,void* p,float x) {
    switch(op){
    case Init:return 1;
#ifdef ML_FIXTURE_CHUNKS
    case GetChunk:{
        static float buf[2];
        buf[0]=gain;buf[1]=.9876f;
        *static_cast<void**>(p)=buf;return i?4:8;
    }
    case SetChunk:{
        if(v!=(i?4:8))return -1;
        std::memcpy(&gain,p,4);return 1;
    }
#endif
    case Power:running=v;return 1;
    case Name:std::strcpy(static_cast<char*>(p),"Lab gain 2");return 1;
    case Vendor:std::strcpy(static_cast<char*>(p),"Test");return 1;
    case ParamName:std::strcpy(static_cast<char*>(p),"Gain");return 1;
    case Midi:events=static_cast<Messages*>(p);note=events->entries[0]->bytes[0]==144;return 1;
    case Rect:{static Area rect{0,0,180,360};*static_cast<Area**>(p)=&rect;return 1;}
    case OpenEditor:
        if(!p)return 0;
        host(&unit,43,0,0,nullptr,0);
        gain=.625f;host(&unit,0,0,0,nullptr,gain);
        gain=.75f;host(&unit,0,0,0,nullptr,gain);
        host(&unit,44,0,0,nullptr,0);
        return 1;
    default:return 0;
    }
}
static void render(Unit*,float** in,float** out,int n){
    if(gain==0)std::_Exit(37); // Intentional child exit, tests crash containment.
    auto* tr=reinterpret_cast<Transport*>(host(&unit,7,0,0,nullptr,0));
    if(!running||!tr||tr->bpm<10||tr->rate<8000)return;
    if(n&&tr->bpm==120.375){
        int bits=0;
        for(int i=0;events&&i<events->count;++i){
            auto& e=*events->entries[i];auto* d=e.bytes;
            if(d[0]==225&&d[1]==0&&d[2]==80&&e.offset==5)bits|=1;
            if(d[0]==177&&d[1]==74&&d[2]==64&&e.offset==5)bits|=2;
            if(d[0]==209&&d[1]==96&&e.offset==5)bits|=4;
            if(d[0]==145&&d[1]==69&&e.offset==5)bits|=8;
            if(d[0]==146&&d[1]==69&&e.offset==12)bits|=16;
            if(d[0]==226&&d[2]==56&&e.offset==71)bits|=32;
            if(d[0]==129&&d[2]==72&&e.offset==99)bits|=64;
            if(d[0]==130&&d[2]==65&&e.offset==111)bits|=128;
        }
        out[0][0]=bits==255?.8125f:-bits;note=false;events=nullptr;return;
    }
    if(n&&tr->bpm==120.125){
        int next=0;
        for(int i=0;i<n;++i){
            while(events&&next<events->count&&events->entries[next]->offset==i){
                auto* raw=events->entries[next++]->bytes;
                if((raw[0]&240)==144)held=raw[2]!=0;
                if((raw[0]&240)==128)held=false;
            }
            out[0][i]=out[1][i]=held?.125f:0;
        }
        note=false;events=nullptr;return;
    }
    events=nullptr;
    if(n&&tr->frame>=4*44100&&tr->frame<4*44100+128&&tr->numerator==7&&tr->denominator==8){
        double dt=(tr->frame-4*44100)/44100.;
        bool ok=tr->bar==6&&std::abs(tr->ppq-(8.625+dt*(180+22.5*dt)/60))<1.e-10&&
            std::abs(tr->bpm-(180+45*dt))<1.e-10;
        out[0][0]=ok?.9375f:0.f;return;
    }
    if(n&&tr->bpm==119.875){
        out[0][0]=tr->numerator==7&&tr->denominator==8&&tr->loopStart==3.5&&tr->loopEnd==14.&&tr->bar==7.&&(tr->flags&12)==12?.875f:0.f;
        return;
    }
    for(int c=0;c<2;++c)for(int i=0;i<n;++i)out[c][i]=in[c][i]*gain+in[c+2][i]+(note?.125f:0.f);
    note=false;
}
#ifdef _WIN32
#define EXPORT __declspec(dllexport)
#else
#define EXPORT __attribute__((visibility("default")))
#endif
extern "C" EXPORT Unit* VSTPluginMain(Exchange callback){
    host=callback;
    if(host(nullptr,1,0,0,nullptr,0)<2400)return nullptr;
    unit.magic=signature;unit.id=0x4d4c4732;unit.version=1;unit.inputs=4;unit.outputs=2;
    unit.flags=17;unit.programs=1;unit.parameters=1;unit.send=dispatch;unit.render=render;
#ifdef ML_FIXTURE_CHUNKS
    unit.flags|=32;unit.id=0x46585432;
#endif
    unit.set=[](Unit* fx,int i,float v){
        gain=v;
        if(v==.375f)host(fx,0,i,0,nullptr,v);
    };
    unit.get=[](Unit*,int){return gain;};
    return &unit;
}
