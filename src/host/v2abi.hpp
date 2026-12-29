#pragma once
#include <cstddef>
#include <cstdint>

// Binary boundary for legacy 2.x plug-ins. No legacy SDK is needed.
namespace ml::plug::v2 {
struct Unit;
using intptr=std::intptr_t;
using Exchange=intptr(*)(Unit*,int32_t,int32_t,intptr,void*,float);
using Process=void(*)(Unit*,float**,float**,int32_t);
using Entry=Unit*(*)(Exchange);
struct Unit {
    int32_t magic;
    Exchange send;
    Process legacy;
    void (*set)(Unit*,int32_t,float);
    float (*get)(Unit*,int32_t);
    int32_t programs,parameters,inputs,outputs,flags;
    intptr reserved[2];
    int32_t latency,realTimeQuality,offlineQuality;
    float ratio;
    void* instance;
    void* user;
    int32_t id,version;
    Process render;
    void (*render64)(Unit*,double**,double**,int32_t);
    char extension[56];
};
static_assert(sizeof(Unit)==(sizeof(void*)==8?192:144));
constexpr int32_t signature=0x56737450;
struct Area{int16_t top,left,bottom,right;};
struct Transport {
    double frame,rate,nanos,ppq,bpm,bar,loopStart,loopEnd;
    int32_t numerator,denominator,smpteOffset,smpteRate,clock,flags;
};
struct Note {
    int32_t type,size,offset,flags,length,position;
    uint8_t bytes[4],detune,offVelocity,reserved[2];
};
static_assert(sizeof(Note)==32);
struct Messages {
    int32_t count;
    intptr reserved;
    Note* entries[512];
};
enum Op:int32_t {
    Init=0,Close=1,Program=2,CurrentProgram=3,ParamLabel=6,ParamDisplay=7,ParamName=8,
    Rate=10,BlockSize=11,Power=12,Rect=13,OpenEditor=14,CloseEditor=15,Idle=19,
    GetChunk=23,SetChunk=24,Midi=25,Category=35,Name=45,Vendor=47,Product=48,
    Version=58,NextShell=70,Start=71,Stop=72
};
}
