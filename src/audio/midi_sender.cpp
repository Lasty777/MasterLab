#include "midi_sender.hpp"
#include "midi_port.hpp"
#include <condition_variable>
#include <SDL3/SDL.h>

namespace ml {
// Merge sorted per-track messages with the clock without reordering a quick
// tap, a bank select pair or controllers sharing the timestamp of a note.
void MidiSequencer::process(MidiPackets& result,const MidiWires& block,int port,SyncMode mode){
    result.count=0;
    const auto& src=block.outputs[port];
    const auto start=block.at;
    const auto stop=start+block.size;
    const bool jump=next!=start;
    next=stop;
    std::array<int,16> index{};
    for(int ch=0;ch<16;++ch){
        Stamp current{src[ch].track,src[ch].revision,src[ch].transpose,src[ch].mpe};
        // Status zero is an internal release request. It is never transmitted.
        if(previous[ch].track&&(jump||current!=previous[ch])){
            if(previous[ch].mpe){for(int k=0;k<16;++k)result.add(0,0,uint8_t(k));}
            else result.add(0,0,uint8_t(ch));
        }
        previous[ch]=current;
    }
    const auto period=block.beat*block.rate/24.;
    bool ticks=mode!=SyncMode::Off&&block.sync&&period>=1&&std::isfinite(period)&&stop>0;
    if(running&&(!ticks||(jump&&mode==SyncMode::Position))){
        if(mode>=SyncMode::Start)result.add(0,0xfc);
        running=false;
    }
    auto first=std::max<int64_t>(0,start);
    auto* clock=block.timing;
    int64_t pulse=ticks?int64_t(std::ceil(clock?clock->quarter((first-.5)/block.rate)*24.-1e-10:(first-.5)/period)):0;
    auto tick=[&]()->int64_t{
        if(!ticks)return stop;
        if(clock)return frames(clock->seconds(pulse/24.),block.rate);
        return std::llround(pulse*period);
    };
    auto nextClock=tick();
    while(nextClock<first&&ticks){++pulse;nextClock=tick();}
    auto begin=ticks&&!running&&mode>=SyncMode::Start;
    running=ticks;
    for(;;){
        int64_t sample=nextClock;
        int which=-1;
        for(int ch=0;ch<16;++ch){
            auto& lane=src[ch];auto* b=lane.events;
            if(!lane.track||!b||index[ch]>=b->count)continue;
            auto at=start+clamp(b->events[index[ch]].sample,0,block.size-1);
            if(at<sample){sample=at;which=ch;}
        }
        // Insert transport messages before the first tick, even if a
        // count-in crosses zero between two audio callbacks.
        if(begin){
            if(first<stop&&first<=sample){
                if(mode==SyncMode::Position&&first>0){
                    auto spp=clamp<int64_t>(pulse/6,0,16383);
                    result.add(int(first-start),0xf2,uint8_t(spp&127),uint8_t(spp>>7));
                    result.add(int(first-start),0xfb);
                }else result.add(int(first-start),0xfa);
                begin=false;
            }
        }
        if(sample>=stop)break;
        int offset=int(sample-start);
        if(which<0){
            result.add(offset,0xf8);++pulse;nextClock=tick();continue;
        }
        auto& lane=src[which];
        auto e=lane.events->events[index[which]++];
        auto type=e.status&0xf0;
        if(type<0x80||type>=0xf0||e.key>=128||e.value>=128)continue;
        if(type==0x80||type==0x90||type==0xa0){
            int note=e.key+lane.transpose;if(note<0||note>127)continue;
            e.key=uint8_t(note);
        }
        if(e.member()&&!lane.mpe&&type!=0x80&&type!=0x90)continue;
        result.add(offset,lane.mpe?e.status:uint8_t(type|which),e.key,e.value);
    }
}
namespace {
struct ActiveChannel {
    std::array<uint8_t,128> held{};
    bool sustain{},bend{},touched{};
};
struct Scheduled {
    double seconds{};
    MidiEvent message;
    uint64_t generation{};
};
}
struct MidiOutputs::Port {
    static constexpr unsigned mask=32767;
    MidiDestination options;
    MidiSendMessage driver;
    MidiSequencer sequencer;
    MidiPackets batch;
    std::array<Scheduled,mask+1> events;
    std::atomic<unsigned> head{},tail{},sent{},missed{};
    std::atomic<uint64_t> generation{1};
    std::atomic<double> start{},last{};
    std::atomic<bool> done{},failed{};
    std::array<ActiveChannel,16> channels{};
    bool started{};
    std::mutex guard;
    std::condition_variable changed;
    std::thread worker;
    Port(MidiDestination v,MidiSendMessage endpoint):options(std::move(v)),driver(std::move(endpoint)){
        if(!driver)throw Error(tr("Ошибка доступа к MIDI-выходу","MIDI output access failed"));
        worker=std::thread([this]{run();});
    }
    ~Port(){
        done=true;changed.notify_one();
        if(worker.joinable())worker.join();
    }
    MidiOutputStatus status()const{
        return {true,failed.load(),sent.load(),(head.load()-tail.load())&mask,missed.load(),last.load()};
    }
    void reset(){
        start.store(0,std::memory_order_release);
        generation.fetch_add(1,std::memory_order_acq_rel);
        sequencer={};
        changed.notify_one();
    }
    void submit(const MidiWires& b,int slot,double before){
        if(failed)return;
        sequencer.process(batch,b,slot,options.sync);
        if(!batch.count)return;
        auto at=head.load(std::memory_order_relaxed),r=tail.load(std::memory_order_acquire);
        if(unsigned(batch.count)>((r-at-1)&mask)){
            // Drop old timestamps and release held notes before taking any
            // more messages. Never block playback on a stalled MIDI driver.
            auto previous=start.load();
            ++missed;reset();start.store(previous);return;
        }
        auto sequence=generation.load(std::memory_order_acquire);
        for(int i=0;i<batch.count;++i){
            auto& e=batch.data[i];
            events[at]={before+double(e.sample)/b.rate+options.shift*.001,e,sequence};at=(at+1)&mask;
        }
        head.store(at,std::memory_order_release);
        changed.notify_one();
    }
    void send(uint8_t status,uint8_t a=0,uint8_t b=0){
        try{
            if(!driver({0,status,a,b})){failed=true;return;}
            if(status!=0xf8)last=now();
            ++sent;
        }catch(...){failed=true;}
    }
    void release(int ch){
        auto& state=channels[ch];if(!state.touched)return;
        if(state.sustain)send(0xb0|ch,64,0);
        for(int key=0;key<128;++key)for(int n=state.held[key];n>0;--n)send(0x80|ch,uint8_t(key),0);
        send(0xb0|ch,123,0);
        if(state.bend)send(0xe0|ch,0,64);
        state={};
    }
    void silence(){
        if(started){send(0xfc);started=false;}
        for(int i=0;i<16;++i)release(i);
    }
    void deliver(MidiEvent e){
        auto s=e.status;
        if(!s){release(e.key);return;}
        if(s<0xf0){
            auto& c=channels[s&15];auto& held=c.held[e.key];
            c.touched=true;
            switch(s&0xf0){
                case 0x90:
                    if(e.value){if(held<255)++held;break;}
                    [[fallthrough]];
                case 0x80:if(held)--held;break;
                case 0xb0:
                    if(e.key==64)c.sustain=e.value>=64;
                    if(e.key==120||e.key==123)c.held.fill(0);
                    if(e.key==121)c.sustain=c.bend=false;
                    break;
                case 0xe0:c.bend=e.key!=0||e.value!=64;break;
            }
        }else if(s==0xfa||s==0xfb)started=true;
        else if(s==0xfc)started=false;
        send(e.status,e.key,e.value);
    }
    void run(){
        SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH);
        uint64_t active=1;
        std::unique_lock lock(guard);
        while(!done&&!failed){
            auto id=generation.load(std::memory_order_acquire);
            if(id!=active){silence();active=id;}
            auto i=tail.load(std::memory_order_relaxed);
            if(i==head.load(std::memory_order_acquire)){
                changed.wait_for(lock,std::chrono::milliseconds(8),[&]{
                    return done||generation.load()!=active||head.load()!=i;
                });continue;
            }
            auto event=events[i];
            if(event.generation!=active){
                if(generation.load(std::memory_order_acquire)==active)tail.store((i+1)&mask,std::memory_order_release);
                continue;
            }
            auto origin=start.load(std::memory_order_acquire);
            if(!origin){changed.wait_for(lock,std::chrono::milliseconds(2));continue;}
            auto delay=origin+event.seconds-now();
            if(delay>.0018){
                changed.wait_for(lock,std::chrono::duration<double>(std::min(.01,delay-.0013)));
                continue;
            }
            if(delay>0)SDL_DelayPrecise(uint64_t(delay*1e9));
            if(generation.load(std::memory_order_acquire)!=active||done)continue;
            deliver(event.message);
            tail.store((i+1)&mask,std::memory_order_release);
        }
        silence();
    }
};
MidiOutputs::MidiOutputs()=default;
MidiOutputs::~MidiOutputs()=default;
void MidiOutputs::configure(const MidiDestinations& config,const MidiSwitches& on,const MidiConnect& opener){
    std::array<std::unique_ptr<Port>,midiOutputCount> next;
    std::array<int,midiOutputCount> reuse;reuse.fill(-1);
    // Acquire every new endpoint first. A failed selection leaves the
    // old configuration intact and keeps exclusive WinMM handles usable.
    for(int i=0;i<midiOutputCount;++i)if(on[i]){
        const auto& dest=config[i];
        if(dest.name.empty()||!std::isfinite(dest.shift)||std::abs(dest.shift)>200)
            throw Error(tr("Выберите устройство и задержку от −200 до 200 мс","Choose a device and a delay between −200 and 200 ms"));
        for(int j=0;j<i;++j)if(on[j]&&config[j].name==dest.name)
            throw Error(tr("Назначьте разные MIDI-выходы","Choose different MIDI outputs"));
        for(int j=0;j<midiOutputCount;++j)if(ports[j]&&!ports[j]->failed&&ports[j]->options.name==dest.name)reuse[i]=j;
        if(reuse[i]<0)next[i]=std::make_unique<Port>(dest,opener?opener(dest.name):openMidiOutput(dest.name));
    }
    for(int i=0;i<midiOutputCount;++i)if(reuse[i]>=0){
        next[i]=std::move(ports[reuse[i]]);
        next[i]->reset();next[i]->options=config[i];
    }
    ports=std::move(next);epoch=0;
    connected=std::any_of(ports.begin(),ports.end(),[](auto& p){return bool(p);});
}
MidiOutputStatus MidiOutputs::status(int port)const{
    return port>=0&&port<midiOutputCount&&ports[port]?ports[port]->status():MidiOutputStatus{};
}
void MidiOutputs::stop(){
    epoch=0;
    for(auto& port:ports)if(port)port->reset();
}
void MidiOutputs::schedule(const MidiWires& b,double before){
    for(int i=0;i<midiOutputCount;++i)if(ports[i])ports[i]->submit(b,i,before);
}
double MidiOutputs::extra()const{
    double delay=0;
    for(auto& port:ports)if(port)delay=std::max(delay,.001*port->options.shift);
    return delay;
}
void MidiOutputs::anchor(double at){
    epoch=at;
    for(auto& port:ports)if(port){port->start.store(epoch,std::memory_order_release);port->changed.notify_one();}
}
void MidiOutputs::adjust(double at){
    if(!epoch)return;
    // Keep clock jitter from individual device callbacks out of the pulse
    // train, but re-anchor promptly if the audio device stalled.
    auto drift=at-epoch;
    epoch+=std::abs(drift)>.1?drift:clamp(drift*.01,-.00015,.00015);
    for(auto& port:ports)if(port)port->start.store(epoch,std::memory_order_release);
}
}
