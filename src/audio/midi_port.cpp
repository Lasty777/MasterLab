#include "midi_port.hpp"
#include <thread>
#include <chrono>
#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#elif defined(__APPLE__)
#include <dlfcn.h>
#else
#include <alsa/asoundlib.h>
#include <dlfcn.h>
#endif

namespace ml {
namespace {
void addPort(vector<MidiPortInfo>& output,string label,int64_t address){
    if(label.empty())label="MIDI";
    auto inUse=[&](const string& text){
        return std::any_of(output.begin(),output.end(),[&](auto& device){return device.name==text;});
    };
    auto name=label;
    for(int n=2;inUse(name);++n)name=label+" ("+std::to_string(n)+")";
    output.push_back({std::move(name),address});
}
#if defined(__APPLE__)
// Legacy CoreMIDI short-message input remains available on macOS 12+.
// The framework is optional at runtime, including for SDK-free cross builds.
struct CoreMidi {
    using Ref=uint32_t;
    using Obj=const void*;
    using Read=void(*)(const void*,void*,void*);
    using Status=int32_t;
    void* dll=dlopen("/System/Library/Frameworks/CoreMIDI.framework/CoreMIDI",RTLD_LAZY|RTLD_LOCAL);
    void* cf=dlopen("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation",RTLD_LAZY|RTLD_LOCAL);
    template<class T>T load(void* module,const char* key){
        return module?reinterpret_cast<T>(dlsym(module,key)):nullptr;
    }
    auto count()const->size_t{return getCount?getCount():0;}
    size_t(*getCount)()=load<decltype(getCount)>(dll,"MIDIGetNumberOfSources");
    Ref(*source)(size_t)=load<decltype(source)>(dll,"MIDIGetSource");
    size_t(*destCount)()=load<decltype(destCount)>(dll,"MIDIGetNumberOfDestinations");
    Ref(*destination)(size_t)=load<decltype(destination)>(dll,"MIDIGetDestination");
    Status(*output)(Ref,Obj,Ref*)=load<decltype(output)>(dll,"MIDIOutputPortCreate");
    void*(*initPackets)(void*)=load<decltype(initPackets)>(dll,"MIDIPacketListInit");
    void*(*addPacket)(void*,size_t,void*,uint64_t,size_t,const uint8_t*)=load<decltype(addPacket)>(dll,"MIDIPacketListAdd");
    Status(*send)(Ref,Ref,const void*)=load<decltype(send)>(dll,"MIDISend");
    bool sends()const{return ok()&&output&&destCount&&destination&&initPackets&&addPacket&&send;}
    Obj* display=load<Obj*>(dll,"kMIDIPropertyDisplayName");
    Status(*read)(Ref,Obj,Obj*)=load<decltype(read)>(dll,"MIDIObjectGetStringProperty");
    Obj(*make)(Obj,const char*,uint32_t)=load<decltype(make)>(cf,"CFStringCreateWithCString");
    bool(*utf)(Obj,char*,long,uint32_t)=load<decltype(utf)>(cf,"CFStringGetCString");
    void(*release)(Obj)=load<decltype(release)>(cf,"CFRelease");
    Status(*create)(Obj,void*,void*,Ref*)=load<decltype(create)>(dll,"MIDIClientCreate");
    Status(*input)(Ref,Obj,Read,void*,Ref*)=load<decltype(input)>(dll,"MIDIInputPortCreate");
    Status(*connect)(Ref,Ref,void*)=load<decltype(connect)>(dll,"MIDIPortConnectSource");
    Status(*disconnect)(Ref,Ref)=load<decltype(disconnect)>(dll,"MIDIPortDisconnectSource");
    Status(*dispose)(Ref)=load<decltype(dispose)>(dll,"MIDIPortDispose");
    Status(*destroy)(Ref)=load<decltype(destroy)>(dll,"MIDIClientDispose");
    bool ok()const{return source&&read&&display&&release&&make&&utf&&create&&input&&connect&&disconnect&&dispose&&destroy;}
};
CoreMidi& core(){static CoreMidi instance;return instance;}
#elif defined(__linux__)
// Bind the local ALSA library only when the user requests MIDI devices.
// This keeps file editing and output functional on Pulse-only installations.
struct Alsa {
    void* lib=dlopen("libasound.so.2",RTLD_LAZY|RTLD_LOCAL);
    bool ok=lib;
    template<class T>T bind(const char* name){
        auto* p=lib?dlsym(lib,name):nullptr;
        if(!p)ok=false;
        return reinterpret_cast<T>(p);
    }
#define ML_ALSA(f) decltype(&snd_seq_##f) f=bind<decltype(f)>("snd_seq_" #f)
    ML_ALSA(open); ML_ALSA(close); ML_ALSA(client_id); ML_ALSA(set_client_name);
    ML_ALSA(create_simple_port); ML_ALSA(connect_from); ML_ALSA(connect_to); ML_ALSA(event_output_direct); ML_ALSA(event_input);
    ML_ALSA(client_info_malloc);ML_ALSA(client_info_free);ML_ALSA(client_info_set_client);
    ML_ALSA(client_info_get_client);ML_ALSA(client_info_get_name);ML_ALSA(query_next_client);
    ML_ALSA(port_info_malloc);ML_ALSA(port_info_free);ML_ALSA(port_info_set_client);
    ML_ALSA(port_info_set_port);ML_ALSA(port_info_get_port);ML_ALSA(port_info_get_name);
    ML_ALSA(port_info_get_capability);ML_ALSA(query_next_port);
#undef ML_ALSA
};
Alsa& alsa(){static Alsa instance;return instance;}
#endif
}

struct MidiPort::Impl {
    string label;
    static constexpr unsigned mask=2047;
    std::array<MidiEvent,mask+1> events{};
    std::atomic<unsigned> head{},tail{};
    std::atomic<bool> dropped{},disconnected{};
    void push(uint8_t status,uint8_t key,uint8_t value){
        if(status<0x80||status>=0xf0||key>=128||value>=128)return;
        auto at=head.load(std::memory_order_relaxed),next=(at+1)&mask;
        if(next==tail.load(std::memory_order_acquire)){dropped=true;return;}
        events[at]={0,status,key,value};
        head.store(next,std::memory_order_release);
    }
    bool ready()const{return head.load(std::memory_order_acquire)!=tail.load(std::memory_order_relaxed)||dropped||disconnected;}
#ifdef _WIN32
    HMIDIIN input{};
    static void CALLBACK receive(HMIDIIN,UINT type,DWORD_PTR user,DWORD_PTR raw,DWORD_PTR){
        auto* p=reinterpret_cast<Impl*>(user);
        if(type==MIM_DATA||type==MIM_MOREDATA)p->push(uint8_t(raw),uint8_t(raw>>8),uint8_t(raw>>16));
        if(type==MIM_ERROR)p->dropped=true;
        if(type==MIM_CLOSE)p->disconnected=true;
    }
    bool start(int64_t id){
        auto result=midiInOpen(&input,UINT(id),DWORD_PTR(&receive),DWORD_PTR(this),CALLBACK_FUNCTION|MIDI_IO_STATUS);
        return result==MMSYSERR_NOERROR&&midiInStart(input)==MMSYSERR_NOERROR;
    }
    ~Impl(){if(input){midiInStop(input);midiInReset(input);midiInClose(input);}}
#elif defined(__APPLE__)
    CoreMidi::Ref client{},port{},endpoint{};
    MidiDecoder decoder;
    static void receive(const void* packets,void* context,void*){
        auto& self=*static_cast<Impl*>(context);
        auto* raw=static_cast<const unsigned char*>(packets);
        uint32_t count{};std::memcpy(&count,raw,4);raw+=4;
        for(uint32_t i=0;i<count;++i){
            uint16_t n{};std::memcpy(&n,raw+8,2);raw+=10;
            for(int j=0;j<n;++j)self.decoder.feed(raw[j],[&](auto a,auto b,auto c){self.push(a,b,c);});
            raw+=n;
#if defined(__aarch64__) || defined(__arm64__)
            raw=reinterpret_cast<const unsigned char*>((uintptr_t(raw)+3)&~uintptr_t(3));
#endif
        }
    }
    bool start(int64_t id){
        auto& a=core();if(!a.ok())return false;
        auto name=a.make(nullptr,"MasterLab",0x08000100u);
        if(!name)return false;
        endpoint=uint32_t(id);
        bool result=a.create(name,nullptr,nullptr,&client)==0&&a.input(client,name,receive,this,&port)==0&&a.connect(port,endpoint,nullptr)==0;
        a.release(name);return result;
    }
    ~Impl(){
        auto& a=core();
        if(port){a.disconnect(port,endpoint);a.dispose(port);}
        if(client)a.destroy(client);
    }
#else
    snd_seq_t* seq{};
    std::atomic<bool> stop{};
    std::thread thread;
    bool start(int64_t id){
        auto& api=alsa();
        if(!api.ok||api.open(&seq,"default",SND_SEQ_OPEN_DUPLEX,SND_SEQ_NONBLOCK)<0)return false;
        api.set_client_name(seq,"MasterLab");
        auto port=api.create_simple_port(seq,"MIDI In",SND_SEQ_PORT_CAP_WRITE|SND_SEQ_PORT_CAP_SUBS_WRITE,
                                          SND_SEQ_PORT_TYPE_APPLICATION|SND_SEQ_PORT_TYPE_MIDI_GENERIC);
        if(port<0||api.connect_from(seq,port,int(id>>16),int(id&65535))<0)return false;
        thread=std::thread([this]{
            while(!stop){
                snd_seq_event_t* e=nullptr;
                auto result=alsa().event_input(seq,&e);
                if(result<0||!e){
                    if(result==-ENOSPC)dropped=true;
                    else if(result<0&&result!=-EAGAIN&&result!=-EINTR){disconnected=true;break;}
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));continue;
                }
                auto& n=e->data.note;
                auto& c=e->data.control;
                switch(e->type){
                    case SND_SEQ_EVENT_NOTEON:push(144|n.channel,n.note,n.velocity);break;
                    case SND_SEQ_EVENT_NOTEOFF:push(128|n.channel,n.note,n.velocity);break;
                    case SND_SEQ_EVENT_KEYPRESS:push(160|n.channel,n.note,n.velocity);break;
                    case SND_SEQ_EVENT_PGMCHANGE:push(192|c.channel,uint8_t(c.value),0);break;
                    case SND_SEQ_EVENT_CHANPRESS:push(208|c.channel,uint8_t(c.value),0);break;
                    case SND_SEQ_EVENT_CONTROLLER:push(176|c.channel,uint8_t(c.param),uint8_t(c.value));break;
                    case SND_SEQ_EVENT_PITCHBEND:push(224|c.channel,(c.value+8192)&127,(c.value+8192)>>7);break;
                    case SND_SEQ_EVENT_PORT_UNSUBSCRIBED:disconnected=true;return;
                    default:break;
                }
            }
        });
        return true;
    }
    ~Impl(){stop=true;if(thread.joinable())thread.join();if(seq)alsa().close(seq);}
#endif
};
static vector<MidiPortInfo> listPorts(bool output){
    vector<MidiPortInfo> result;
#ifdef _WIN32
    if(output){
        auto n=midiOutGetNumDevs();
        for(unsigned i=0;i<n;++i){
            MIDIOUTCAPSW caps{};
            if(midiOutGetDevCapsW(i,&caps,sizeof(caps))==MMSYSERR_NOERROR)addPort(result,utf8(Path(caps.szPname)),i);
        }
    }else{
        auto n=midiInGetNumDevs();
        for(unsigned i=0;i<n;++i){
            MIDIINCAPSW caps{};
            if(midiInGetDevCapsW(i,&caps,sizeof(caps))==MMSYSERR_NOERROR)addPort(result,utf8(Path(caps.szPname)),i);
        }
    }
#elif defined(__APPLE__)
    auto& a=core();
    if(output?a.sends():a.ok())for(size_t i=0;i<(output?a.destCount():a.count());++i){
        auto src=output?a.destination(i):a.source(i);CoreMidi::Obj name=nullptr;
        if(src&&a.read(src,*a.display,&name)==0&&name){
            char label[2048]{};
            if(a.utf(name,label,sizeof(label),0x08000100u))addPort(result,label,src);
            a.release(name);
        }
    }
#else
    auto& a=alsa();snd_seq_t* seq=nullptr;
    std::error_code ec;
    if(!a.ok||!fs::exists("/dev/snd/seq",ec)||a.open(&seq,"default",SND_SEQ_OPEN_DUPLEX,SND_SEQ_NONBLOCK)<0)return result;
    snd_seq_client_info_t* client{};snd_seq_port_info_t* port{};
    if(a.client_info_malloc(&client)>=0&&a.port_info_malloc(&port)>=0){
        a.client_info_set_client(client,-1);
        while(a.query_next_client(seq,client)>=0){
            int id=a.client_info_get_client(client);
            if(id==a.client_id(seq)||id==SND_SEQ_CLIENT_SYSTEM)continue;
            a.port_info_set_client(port,id);a.port_info_set_port(port,-1);
            while(a.query_next_port(seq,port)>=0){
                auto caps=a.port_info_get_capability(port);
                unsigned need=output?SND_SEQ_PORT_CAP_WRITE|SND_SEQ_PORT_CAP_SUBS_WRITE:SND_SEQ_PORT_CAP_READ|SND_SEQ_PORT_CAP_SUBS_READ;
                if((caps&need)!=need)continue;
                auto* name=a.client_info_get_name(client);
                auto* label=a.port_info_get_name(port);
                if(name&&string_view(name)=="MasterLab")continue;
                string title=name?name:"MIDI";
                if(label&&title!=label)title+=" / "+string(label);
                addPort(result,title,int64_t(id)*65536+a.port_info_get_port(port));
            }
        }
    }
    if(client)a.client_info_free(client);
    if(port)a.port_info_free(port);
    a.close(seq);
#endif
    return result;
}
vector<MidiPortInfo> MidiPort::list(){return listPorts(false);}
vector<MidiPortInfo> listMidiOutputs(){return listPorts(true);}
MidiPort::MidiPort()=default;
MidiPort::~MidiPort()=default;
void MidiPort::open(string_view device){
    close();
    if(device.empty())return;
    for(auto& d:list())if(d.name==device){
        auto x=std::make_unique<Impl>();x->label=d.name;
        if(!x->start(d.address))throw Error(string(tr("Не удалось открыть MIDI-вход — ","Cannot open MIDI port — "))+d.name);
        p=std::move(x);return;
    }
    throw Error(string(tr("MIDI-устройство отключено — ","MIDI device is disconnected — "))+string(device));
}
void MidiPort::close(){p.reset();}
bool MidiPort::active()const{return p&&!p->disconnected;}
bool MidiPort::ready()const{return p&&p->ready();}
bool MidiPort::read(MidiEvent& e){
    if(!p)return false;
    auto i=p->tail.load(std::memory_order_relaxed);
    if(i==p->head.load(std::memory_order_acquire))return false;
    e=p->events[i];p->tail.store((i+1)&p->mask,std::memory_order_release);
    return true;
}
bool MidiPort::overflow(){return p&&p->dropped.exchange(false);}
string MidiPort::name()const{return p?p->label:string{};}
}

namespace ml {
namespace {
// This driver is invoked only by its private sender thread.
struct PhysicalMidiOut {
#ifdef _WIN32
    HMIDIOUT port{};
    bool open(int64_t id){
        return midiOutOpen(&port,UINT(id),0,0,CALLBACK_NULL)==MMSYSERR_NOERROR;
    }
    bool send(MidiEvent e){
        DWORD packet=DWORD(e.status)|(DWORD(e.key)<<8)|(DWORD(e.value)<<16);
        return midiOutShortMsg(port,packet)==MMSYSERR_NOERROR;
    }
    ~PhysicalMidiOut(){if(port)midiOutClose(port);}
#elif defined(__APPLE__)
    CoreMidi::Ref client{},port{},endpoint{};
    bool open(int64_t id){
        auto& api=core();if(!api.sends())return false;
        auto name=api.make(nullptr,"MasterLab",0x08000100u);
        if(!name)return false;
        endpoint=uint32_t(id);
        bool result=api.create(name,nullptr,nullptr,&client)==0&&api.output(client,name,&port)==0;
        api.release(name);return result;
    }
    bool send(MidiEvent e){
        auto& api=core();
        alignas(16) std::array<uint8_t,320> list;
        uint8_t bytes[]={e.status,e.key,e.value};
        auto n=e.status>=0xf8?1:(e.status&0xe0)==0xc0?2:3;
        auto* p=api.initPackets(list.data());
        return p&&api.addPacket(list.data(),list.size(),p,0,n,bytes)&&api.send(port,endpoint,list.data())==0;
    }
    ~PhysicalMidiOut(){
        if(port)core().dispose(port);
        if(client)core().destroy(client);
    }
#else
    snd_seq_t* seq{};
    int port{};
    bool open(int64_t id){
        auto& api=alsa();
        if(!api.ok||api.open(&seq,"default",SND_SEQ_OPEN_DUPLEX,SND_SEQ_NONBLOCK)<0)return false;
        api.set_client_name(seq,"MasterLab");
        port=api.create_simple_port(seq,"MIDI Out",SND_SEQ_PORT_CAP_READ|SND_SEQ_PORT_CAP_SUBS_READ,
                                         SND_SEQ_PORT_TYPE_APPLICATION|SND_SEQ_PORT_TYPE_MIDI_GENERIC);
        return port>=0&&api.connect_to(seq,port,int(id>>16),int(id&65535))>=0;
    }
    bool send(MidiEvent m){
        snd_seq_event_t ev{};
        snd_seq_ev_set_source(&ev,port);
        snd_seq_ev_set_subs(&ev);
        snd_seq_ev_set_direct(&ev);
        auto ch=m.status&15;
        if(m.status>=0xf0){
            switch(m.status){
                case 0xf2:ev.type=SND_SEQ_EVENT_SONGPOS;ev.data.control.value=m.key+(int(m.value)<<7);break;
                case 0xf8:ev.type=SND_SEQ_EVENT_CLOCK;break;
                case 0xfa:ev.type=SND_SEQ_EVENT_START;break;
                case 0xfb:ev.type=SND_SEQ_EVENT_CONTINUE;break;
                case 0xfc:ev.type=SND_SEQ_EVENT_STOP;break;
                default:return false;
            }
        }else switch(m.status&0xf0){
            case 0x80:snd_seq_ev_set_noteoff(&ev,ch,m.key,m.value);break;
            case 0x90:snd_seq_ev_set_noteon(&ev,ch,m.key,m.value);break;
            case 0xa0:snd_seq_ev_set_keypress(&ev,ch,m.key,m.value);break;
            case 0xb0:snd_seq_ev_set_controller(&ev,ch,m.key,m.value);break;
            case 0xc0:snd_seq_ev_set_pgmchange(&ev,ch,m.key);break;
            case 0xd0:snd_seq_ev_set_chanpress(&ev,ch,m.key);break;
            case 0xe0:snd_seq_ev_set_pitchbend(&ev,ch,m.key+(int(m.value)<<7)-8192);break;
            default:return false;
        }
        auto send=[&]{return alsa().event_output_direct(seq,&ev);};
        auto rc=send();
        for(int i=0;i<3&&(rc==-EAGAIN||rc==-EINTR);++i){
            std::this_thread::sleep_for(std::chrono::microseconds(200));rc=send();
        }
        return rc>=0;
    }
    ~PhysicalMidiOut(){if(seq)alsa().close(seq);}
#endif
};
}
MidiSendMessage openMidiOutput(string_view device){
    for(auto& d:listMidiOutputs())if(d.name==device){
        auto wire=make_shared<PhysicalMidiOut>();
        if(!wire->open(d.address))throw Error(string(tr("Не удалось открыть MIDI-выход — ","Cannot open MIDI output — "))+d.name);
        return [wire](const MidiEvent& e){return wire->send(e);};
    }
    throw Error(string(tr("MIDI-выход отключён — ","MIDI output disconnected — "))+string(device));
}
}
