#include "backend.hpp"
#include "pcm.hpp"
#include <SDL3/SDL.h>
#ifdef _WIN32
#include <windows.h>
#endif

namespace ml::card {
namespace {
// Most current drivers provide UTF-8, older Windows drivers use the local
// code page. Normalize strings before sharing them with the GUI / JSON.
template<size_t N> string driverText(const char (&buf)[N]){
    auto raw=plug::str(buf);
#ifdef _WIN32
    if(raw.empty())return {};
    wchar_t wide[N];
    int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,raw.data(),int(raw.size()),wide,int(N));
    if(!count)count=MultiByteToWideChar(CP_ACP,0,raw.data(),int(raw.size()),wide,int(N));
    if(!count)return {};
    char result[N*4];
    int n=WideCharToMultiByte(CP_UTF8,0,wide,count,result,int(sizeof result),nullptr,nullptr);
    return string(result,size_t(n));
#else
    return raw;
#endif
}
struct Engine {
    plug::Channel& pipe;
    Packet& shared;
    Device device;
    cwASIODriver* d{};
    const cwASIODriverVtbl* ops{};
    cwASIOCallbacks callbacks{};
    bool allocated{},started{},ready{};
    int count{};
    cwASIOBufferInfo ports[maxPorts+4]{};
    Codec format[maxPorts+4]{};
    int logical[maxPorts+4]{};
    alignas(64) float playback[maxPeriod*4]{},preview[maxPeriod*2]{},input[maxPeriod*maxPorts]{};
    static inline std::atomic<Engine*> running{};
    Engine(plug::Channel& link,Packet& data):pipe(link),shared(data){}
    ~Engine(){
        if(started)ops->stop(d);
        if(allocated)ops->disposeBuffers(d);
        running.store(nullptr,std::memory_order_release);
    }
    void require(cwASIOError rc,const char* operation){
        if(rc==ASE_OK)return;
        char text[128]{};
        ops->getErrorMessage(d,text);
        throw Error(fmt("ASIO %s (%ld)  ",operation,rc)+driverText(text));
    }
    void info(){
        auto& r=shared.report;
        long in=0,out=0,lo=0,hi=0,pref=0,grain=0;
        double rate=0;
        require(ops->getChannels(d,&in,&out),"getChannels");
        require(ops->getSampleRate(d,&rate),"getSampleRate");
        require(ops->getBufferSize(d,&lo,&hi,&pref,&grain),"getBufferSize");
        if(!std::isfinite(rate)||rate<8000||rate>384000)throw Error(tr("ASIO не сообщает частоту","Invalid ASIO sample rate"));
        if(in<0||out<2||in>8192||out>8192)throw Error(tr("ASIO требует стереовыход","ASIO needs a stereo output pair"));
        r.rate=int(std::lround(rate));r.inputs=int(in);r.outputs=int(out);
        r.minimum=int(lo);r.maximum=int(hi);r.preferred=int(pref);r.granularity=int(grain);
        r.block=chooseBlock(shared.block,r);
        if(!r.block)throw Error(tr("ASIO сообщает неподдерживаемый размер блока","Unsupported ASIO buffer size"));
        for(int input:{0,1})for(int i=0;i<std::min(maxPorts,input?r.inputs:r.outputs);++i){
            cwASIOChannelInfo desc{};desc.isInput=input;desc.channel=i;
            if(ops->getChannelInfo(d,&desc)==ASE_OK){
                plug::copy(input?r.input[i]:r.output[i],driverText(desc.name));
            }
        }
        latency();
    }
    void latency(){
        long capture=0,playback=0;
        if(ops->getLatencies(d,&capture,&playback)!=ASE_OK){capture=0;playback=shared.report.block;}
        shared.report.inputLatency=clamp(int(capture),0,shared.report.rate*2);
        shared.report.outputLatency=clamp(int(playback),0,shared.report.rate*2);
    }
    void port(bool input,int index,int sink){
        auto& r=shared.report;
        if(index<0||index>=std::min(input?r.inputs:r.outputs,maxPorts)||count>=maxPorts+4)
            throw Error(tr("На интерфейсе нет такого канала","Audio channel unavailable"));
        auto& port=ports[count];
        port.isInput=int(input);port.channelNum=index;
        cwASIOChannelInfo channel{};channel.channel=index;channel.isInput=int(input);
        require(ops->getChannelInfo(d,&channel),"getChannelInfo");
        auto codec=Codec::from(int(channel.type));
        if(!codec.bytes)throw Error(tr("Нужен ASIO-драйвер в режиме PCM","Set the ASIO interface to PCM"));
        format[count]=codec;logical[count]=sink;++count;
    }
    void process(int index){
        auto& s=shared;
        int n=s.report.block;
        if(index<0||index>1||n<1||n>maxPeriod){
            fail(Fault::Buffer);return;
        }
        auto live=s.master.consuming();
        auto audition=s.preview.consuming();
        int got=live?s.master.pull(playback,n,4,s.out):0;
        if(got<n){
            std::fill(playback+got*4,playback+n*4,0.f);
            if(live&&!s.master.draining.load(std::memory_order_relaxed))++s.master.missed;
        }
        if(audition){
            int size=s.preview.pull(preview,n,2,s.cue);
            auto* out=playback+(s.cuePair>=0?2:0);
            for(int i=0;i<size;++i){out[4*i]+=preview[2*i];out[4*i+1]+=preview[2*i+1];}
        }
        // Only selected physical inputs have buffers. All other slots stay zero.
        for(int i=0;i<count;++i){
            auto* mem=ports[i].buffers[index];
            if(!ports[i].isInput)format[i].write(mem,playback+logical[i],4,n);
            else if(live)format[i].read(input+logical[i],s.inputs,mem,n);
        }
        if(ready)ops->outputReady(d);
        if(live&&s.mask&&s.record.push(input,n,s.inputs,s.in)!=n)++s.record.missed;
        s.tick.fetch_add(1,std::memory_order_relaxed);
        pipe.post(plug::Signal::Done);
    }
    void fail(Fault reason){
        uint32_t ok=0;
        shared.fault.compare_exchange_strong(ok,uint32_t(reason));
        pipe.post(plug::Signal::Done);
    }
    static void swap(long index,cwASIOBool){
        if(auto* engine=running.load(std::memory_order_acquire))engine->process(int(index));
    }
    static cwASIOTime* timed(cwASIOTime* stamp,long index,cwASIOBool direct){
        swap(index,direct);return stamp;
    }
    static void rateChanged(double rate){
        if(auto* e=running.load(std::memory_order_acquire)){
            if(!std::isfinite(rate)||std::abs(rate-e->shared.report.rate)>.5)e->fail(Fault::Rate);
        }
    }
    static long message(long kind,long value,void*,double*){
        if(kind==kAsioSelectorSupported)
            return value==kAsioEngineVersion||value==kAsioResetRequest||value==kAsioResyncRequest||
                   value==kAsioLatenciesChanged||value==kAsioSupportsTimeInfo;
        if(kind==kAsioEngineVersion)return 2;
        if(kind==kAsioSupportsTimeInfo)return 1;
        if(auto* e=running.load(std::memory_order_acquire)){
            if(kind==kAsioResetRequest||kind==kAsioLatenciesChanged){e->fail(Fault::Reset);return 1;}
            if(kind==kAsioResyncRequest){e->fail(Fault::LostClock);return 1;}
        }
        return 0;
    }
    void setup(){
        auto& r=shared.report;
        if(shared.inputs<0||shared.inputs>maxPorts||shared.inputs>r.inputs||shared.mask>=(1u<<shared.inputs))
            throw Error(tr("Проверьте входы ASIO","Check the ASIO input selection"));
        for(int i=0;i<shared.inputs;++i)if(shared.mask&(1u<<i))port(true,i,i);
        auto a=shared.mainPair,b=shared.cuePair;
        if(a<0||a>=4||b<-1||b>=4||a==b)throw Error(tr("Проверьте выходы ASIO","Check the ASIO output pairs"));
        for(int i=0;i<2;++i)port(false,a*2+i,i);
        if(b>=0)for(int i=0;i<2;++i)port(false,b*2+i,2+i);
        callbacks={swap,rateChanged,message,timed};
        running.store(this,std::memory_order_release);
        auto allocate=[&](){return ops->createBuffers(d,ports,count,r.block,&callbacks);};
        auto rc=allocate();
        if(rc!=ASE_OK&&r.block!=r.preferred&&r.preferred>0&&r.preferred<=maxPeriod){
            r.block=r.preferred;
            for(auto& p:ports)p.buffers[0]=p.buffers[1]=nullptr;
            rc=allocate();
        }
        require(rc,"createBuffers");allocated=true;
        for(int i=0;i<count;++i)for(auto* p:ports[i].buffers){
            if(!p)throw Error("ASIO returned an empty buffer");
            if(!ports[i].isInput)std::memset(p,0,r.block*format[i].bytes);
        }
        latency();ready=ops->outputReady(d)==ASE_OK;
    }
    void open(const string& name){
        device.open(name);
        d=device.driver;
        if(!d||!d->lpVtbl)throw Error("ASIO driver did not load");
        ops=d->lpVtbl;
        if(!ops->init(d,device.window))throw Error(tr("Не удалось открыть интерфейс ASIO","ASIO initialization failed"));
        if(shared.mode==Mode::Panel)require(ops->controlPanel(d),"controlPanel");
        info();
        if(shared.mode==Mode::Stream)setup();
    }
    void run(){
        while(!shared.quit.load(std::memory_order_acquire)&&pipe.parentAlive()){
            device.pump();
            if(shared.fault.load(std::memory_order_acquire))break;
            if(!started&&shared.begin.load(std::memory_order_acquire)){
                require(ops->start(d),"start");
                started=true;
            }
            pipe.wait(plug::Signal::Control,12);
        }
    }
};
}
int serve(plug::Channel& pipe,Packet& data,const string& name){
    auto engine=std::make_unique<Engine>(pipe,data);
    engine->open(name);
    pipe.data->ready=1;
    pipe.post(plug::Signal::Ready);
    if(data.mode==Mode::Stream)engine->run();
    return 0;
}
}
