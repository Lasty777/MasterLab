#pragma once
#include "v3helpers.hpp"
#include <pluginterfaces/vst/ivstphysicalui.h>
namespace ml::plug::v3 {
// VST3 instruments can expose either channel controller assignments or
// Note Expression. Prefer advertised note types to avoid moving a global knob.
class NoteEvents {
    static constexpr int axes=3;
    using Types=std::array<NoteExpressionTypeID,axes>;
    struct Voice {
        int32 id{-1};int16 key{-1},route{};
        std::array<int,axes> values{8192,64,0};
    };
    std::array<Voice,16> voices{};
    std::array<std::array<std::atomic<NoteExpressionTypeID>,axes>,16> types{};
    std::array<std::atomic<int16>,16> routes{};
    int32 serial{};
    static int axis(const MidiEvent& e){
        switch(e.status&240){
            case 224:return 0;
            case 176:if(e.key==74)return 1;break;
            case 208:return 2;
        }
        return -1;
    }
    void value(Events& dst,Event e,int ch,int index){
        auto& v=voices[ch];
        if(v.id<0)return;
        auto type=types[ch][index].load(std::memory_order_relaxed);
        if(type==kInvalidTypeID)return;
        int n=v.values[index];
        double normalized=n/127.;
        if(!index){
            auto pos=(n-8192)/(n<8192?8192.:8191.);
            normalized=.5+pos*(type==kTuningTypeID?.2:.5);
        }else if(index==1)normalized=.5+(n-64)/(n<64?128.:126.);
        e.type=Event::kNoteExpressionValueEvent;
        e.noteExpressionValue={type,v.id,clamp(normalized,0.,1.)};
        dst.addEvent(e);
    }
public:
    void reset(){voices={};}
    void refresh(IEditController* ctrl){
        auto* ne=query<INoteExpressionController>(ctrl,INoteExpressionController_iid);
        auto* mapping=query<INoteExpressionPhysicalUIMapping>(ctrl,INoteExpressionPhysicalUIMapping_iid);
        Types fallback{};fallback.fill(kInvalidTypeID);
        for(int ch=0;ch<16;++ch){
            Types ids{};ids.fill(kInvalidTypeID);
            if(ne){
                auto count=clamp<int32>(ne->getNoteExpressionCount(0,int16(ch)),0,256);
                for(int k=0;k<count;++k){
                    NoteExpressionTypeInfo info{};
                    if(ne->getNoteExpressionInfo(0,int16(ch),k,info)!=kResultOk)continue;
                    if(info.typeId==kTuningTypeID)ids[0]=info.typeId;
                    else if(info.typeId==kBrightnessTypeID)ids[1]=info.typeId;
                }
            }
            if(mapping){
                PhysicalUIMap map[axes]={{kPUIXMovement,kInvalidTypeID},{kPUIYMovement,kInvalidTypeID},{kPUIPressure,kInvalidTypeID}};
                PhysicalUIMapList list{axes,map};
                if(mapping->getPhysicalUIMapping(0,int16(ch),list)==kResultOk){
                    for(int i=0;i<axes;++i)if(map[i].noteExpressionTypeID!=kInvalidTypeID)ids[i]=map[i].noteExpressionTypeID;
                }
            }
            auto valid=[](const Types& a){return std::any_of(a.begin(),a.end(),[](auto id){return id!=kInvalidTypeID;});};
            int16 route=int16(ch);
            if(!ch)fallback=ids;
            else if(!valid(ids)&&valid(fallback)){route=0;ids=fallback;}
            for(int i=0;i<axes;++i)types[ch][i].store(ids[i],std::memory_order_relaxed);
            routes[ch].store(route,std::memory_order_relaxed);
        }
        release(mapping);release(ne);
    }
    bool mapped(const MidiEvent& e)const{
        int k=axis(e);
        return e.member()&&k>=0&&types[e.status&15][k].load(std::memory_order_relaxed)!=kInvalidTypeID;
    }
    void import(const Wire& w,Events& dst){
        dst.count=0;
        for(int i=0;i<std::min(w.eventCount,maxEvents);++i){
            auto& m=w.events[i];
            int16 ch=int16(m.status&15),key=int16(m.key);
            auto& voice=voices[ch];
            Event e{};e.sampleOffset=m.sample;e.busIndex=0;
            e.ppqPosition=(w.frame+m.sample)*w.bpm/(60.*w.rate);
            if((m.status&240)==144&&m.value){
                e.type=Event::kNoteOnEvent;
                if(m.member()){
                    if(serial==std::numeric_limits<int32>::max())serial=0;
                    voice.id=++serial;voice.key=key;
                    voice.route=routes[ch].load(std::memory_order_relaxed);
                    e.noteOn={voice.route,key,0.f,float(m.value)/127,0,voice.id};
                    dst.addEvent(e);
                    // VST3 requires a NoteOn before any value referring to its ID.
                    for(int k=0;k<axes;++k)value(dst,e,ch,k);
                    continue;
                }
                e.noteOn={ch,key,0.f,float(m.value)/127,0,-1};
            }else if((m.status&240)==128||(m.status&240)==144){
                e.type=Event::kNoteOffEvent;
                // Forced releases from seek / all-notes-off have no source flags.
                if(voice.id>=0&&voice.key==key){
                    e.noteOff={voice.route,key,float(m.value)/127,voice.id,0.f};
                    voice.id=-1;voice.key=-1;
                }else e.noteOff={ch,key,float(m.value)/127,-1,0.f};
            }else if((m.status&240)==160){
                e.type=Event::kPolyPressureEvent;
                e.polyPressure.channel=ch;e.polyPressure.pitch=key;e.polyPressure.pressure=float(m.value)/127;e.polyPressure.noteId=-1;
            }else{
                auto k=axis(m);
                if(k>=0&&m.member()){
                    voice.values[k]=k==0?(int(m.value)<<7)|m.key:k==1?m.value:m.key;
                    if(!(m.flags&MidiEvent::Initial))value(dst,e,ch,k);
                }
                continue;
            }
            dst.addEvent(e);
        }
    }
};
}
