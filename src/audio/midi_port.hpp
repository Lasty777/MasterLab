#pragma once
#include "midi_route.hpp"
namespace ml {
struct MidiPortInfo {
    string name;
    int64_t address{};
};
// Short message decoder for packed CoreMIDI data. Real-time status bytes
// may occur anywhere, even between the two data bytes of a note.
class MidiDecoder {
    uint8_t command{},data{},remaining{};
public:
    template<class Callback>void feed(uint8_t b,Callback&& out){
        if(b>=0xf8)return;
        if(b>=0x80){
            command=b<0xf0?b:0;
            remaining=(command&0xe0)==0xc0?1:2;
            data=0;return;
        }
        if(!command)return;
        if(remaining==2){data=b;remaining=1;return;}
        if((command&0xe0)==0xc0)out(command,b,uint8_t(0));
        else{out(command,data,b);remaining=2;}
    }
};
vector<MidiPortInfo> listMidiOutputs();
MidiSendMessage openMidiOutput(string_view device);
class MidiPort {
    struct Impl;
    std::unique_ptr<Impl> p;
public:
    MidiPort();
    ~MidiPort();
    static vector<MidiPortInfo> list();
    void open(string_view device);
    void close();
    bool active()const;
    bool ready()const;
    bool read(MidiEvent& e);
    bool overflow();
    string name()const;
};
}
