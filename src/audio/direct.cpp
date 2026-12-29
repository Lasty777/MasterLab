#include "transport.hpp"
#include "time_shift.hpp"
#include "driver/wire.hpp"
#include "process.hpp"
#ifdef _WIN64
#include <windows.h>
#endif

namespace ml::card {
vector<string> names(){
    vector<string> result;
#ifdef _WIN64
    HKEY registry{};
    if(RegOpenKeyExW(HKEY_LOCAL_MACHINE,L"SOFTWARE\\ASIO",0,KEY_READ|KEY_WOW64_64KEY,&registry)==ERROR_SUCCESS){
        for(DWORD i=0;i<512;++i){
            wchar_t key[256]{};
            DWORD length=256;
            auto rc=RegEnumKeyExW(registry,i,key,&length,nullptr,nullptr,nullptr,nullptr);
            if(rc==ERROR_NO_MORE_ITEMS)break;
            if(rc==ERROR_SUCCESS&&length>0){
                wchar_t guid[64]{};
                DWORD size=sizeof(guid);
                if(RegGetValueW(registry,key,L"CLSID",RRF_RT_REG_SZ,nullptr,guid,&size)==ERROR_SUCCESS&&guid[0]==L'{')
                    result.push_back(utf8(Path(key)));
            }
        }
        RegCloseKey(registry);
    }
    std::sort(result.begin(),result.end());
#endif
    return result;
}
namespace {
using plug::Signal;
using Pipe=shared_ptr<plug::Channel>;
struct Instance {
    Pipe link=make_shared<plug::Channel>();
    ChildProcess child;
    Packet* io{};
    explicit Instance(const string& name,Mode mode){
        if(name.empty()||name.size()>768)throw Error(tr("Выберите ASIO-интерфейс","Select an ASIO interface"));
        plug::copy(link->data->location,name);
        link->data->mode=english?1:0;
        io=new (link->data->state) Packet;
        io->mode=mode;
    }
    void open(const Progress& progress={}){
        auto path=executable(ml::path(SDL_GetBasePath()),"MasterLabIO");
        child.start(path,{"--device",link->token});
        double until=now()+12;
        bool panel=io->mode==Mode::Panel;
        bool replied=false;
        while(!replied){
            replied=link->wait(Signal::Ready,30);
            if(!replied&&child.done()){
                replied=link->wait(Signal::Ready,0);
                if(!replied)throw Error(tr("Процесс ASIO завершился","The ASIO process closed"));
            }
            if(!replied&&!panel&&now()>until)throw Error(tr("Драйвер ASIO не отвечает","The ASIO driver is not responding"));
            if(progress)progress(panel?0.f:float(clamp(1.-(until-now())/12.,0.,.98)));
        }
        if(!link->data->ready){
            auto why=plug::str(link->data->error);
            throw Error(why.empty()?tr("Ошибка запуска ASIO","ASIO initialization failed"):why);
        }
        auto& r=io->report;
        if(r.rate<8000||r.rate>384000||r.block<=0||r.block>maxPeriod||r.outputs<2||r.inputs<0)
            throw Error(tr("Некорректный ответ драйвера","Invalid audio driver response"));
    }
    ~Instance(){
        if(io){io->quit.store(1,std::memory_order_release);link->post(Signal::Control);}
        child.wait(700);
    }
    Descriptor description(const string& name)const{
        auto& r=io->report;
        Descriptor d{name,r.rate,r.preferred,std::min(r.inputs,maxPorts),std::min(r.outputs,maxPorts),
            r.minimum,r.maximum,r.granularity,r.inputLatency,r.outputLatency};
        for(int i=0;i<maxPorts;++i){
            d.inputNames[i]=plug::str(r.input[i]);d.outputNames[i]=plug::str(r.output[i]);
        }
        return d;
    }
};
struct DeviceStream:Instance {
    string name;
    int requested{},main{},cue{};
    std::atomic<bool> playback{},preview{};
    DeviceStream(const AudioOptions& opt,int inputs,uint32_t mask):Instance(opt.asio.name,Mode::Stream){
        name=opt.asio.name;
        io->block=requested=opt.nativeBuffer?0:opt.block;
        io->mainPair=main=opt.mainPair;io->cuePair=cue=opt.cuePair;
        io->mask=mask;io->inputs=inputs;
        open();
    }
    static shared_ptr<DeviceStream> acquire(const AudioOptions& opt,int inputs,uint32_t mask){
        static std::mutex guard;
        static std::weak_ptr<DeviceStream> live;
        std::lock_guard lock(guard);
        if(auto active=live.lock()){
            if(active->name!=opt.asio.name||active->main!=opt.mainPair||active->cue!=opt.cuePair||
               active->requested!=(opt.nativeBuffer?0:opt.block)||mask)
                throw Error(tr("Остановите предпрослушивание перед сменой ASIO или записью",
                               "Stop preview before changing the ASIO interface or recording"));
            return active;
        }
        auto device=make_shared<DeviceStream>(opt,inputs,mask);
        live=device;return device;
    }
};
struct Dispose {
    void operator()(SDL_AudioStream* stream)const{if(stream)SDL_DestroyAudioStream(stream);}
};
using Converter=std::unique_ptr<SDL_AudioStream,Dispose>;
Converter convert(int channels,int from,int to){
    if(from==to)return {};
    SDL_AudioSpec in{SDL_AUDIO_F32,channels,from},out{SDL_AUDIO_F32,channels,to};
    Converter result(SDL_CreateAudioStream(&in,&out));
    if(!result)throw Error(SDL_GetError());
    return result;
}
void checkFault(const Packet& s,const plug::Channel& link){
    auto code=Fault(s.fault.load(std::memory_order_acquire));
    switch(code){
    case Fault::Ok:return;
    case Fault::Stopped:{
        auto msg=plug::str(link.data->error);
        if(!msg.empty())throw Error(msg);
        break;
    }
    case Fault::Rate:throw Error(tr("Частота ASIO изменилась. Запустите снова.","ASIO sample rate changed. Restart playback."));
    case Fault::Buffer:throw Error(tr("Некорректный блок ASIO","Invalid ASIO buffer"));
    case Fault::Reset:throw Error(tr("Изменилась конфигурация ASIO. Запустите снова.","ASIO configuration changed. Restart playback."));
    case Fault::LostClock:throw Error(tr("Синхронизация ASIO потеряна. Перезапустите воспроизведение.","ASIO lost sync. Restart playback."));
    }
    throw Error(tr("Процесс ASIO остановлен","ASIO process stopped"));
}
int convertFrames(int samples,int from,int to){
    return int((int64_t(samples)*to+from-1)/from);
}
}
Descriptor query(const string& name,bool panel,const Progress& cb){
    Instance instance(name,panel?Mode::Panel:Mode::Probe);
    instance.open(cb);
    return instance.description(name);
}
struct Input::Impl {
    Pipe pipe;
    Packet* io{};
    int rate{},channels{};
    uint32_t mask{};
    Converter converter;
    std::array<float,2048*8> data{};
    bool done{};
    int latency{};
    double applied{};
    vector<std::unique_ptr<TimeShift>> alignment;
    void compensate(float* dest,int n){
        if(alignment.empty())return;
        for(int start=0;start<channels;start+=2){
            auto& shift=*alignment[start/2];bool stereo=start+1<channels;
            for(int i=0;i<n;++i){
                auto* f=dest+i*channels+start;
                auto result=shift.tick({f[0],stereo?f[1]:0.f});
                f[0]=result.l;if(stereo)f[1]=result.r;
            }
        }
    }
};
Input::Input(int rate,int channels,uint32_t mask):p(std::make_unique<Impl>()){
    if(!mask||channels<1||channels>maxPorts||mask>=(1u<<channels))
        throw Error(tr("Укажите входные каналы ASIO","Select ASIO input channels"));
    p->mask=mask;p->channels=channels;p->rate=rate;
}
Input::~Input()=default;
uint32_t Input::mask()const{return p->mask;}
int Input::compensation()const{return p->latency;}
double Input::appliedFrames()const{return p->applied;}
bool Input::overflow()const{return p->io&&p->io->record.missed.load()!=0;}
int Input::read(float* out,int frames,bool end){
    if(!p->io)throw Error("ASIO input is disconnected");
    auto& io=*p->io;
    if(!p->converter)return io.record.pull(out,frames,p->channels,io.in);
    auto* stream=p->converter.get();
    int bytes=p->channels*int(sizeof(float));
    while(!p->done&&SDL_GetAudioStreamAvailable(stream)<frames*bytes){
        int count=io.record.pull(p->data.data(),2048,p->channels,io.in);
        if(!count){
            if(end){p->done=true;if(!SDL_FlushAudioStream(stream))throw Error(SDL_GetError());}
            break;
        }
        if(!SDL_PutAudioStreamData(stream,p->data.data(),count*bytes))throw Error(SDL_GetError());
    }
    int got=SDL_GetAudioStreamData(stream,out,frames*bytes);
    if(got<0)throw Error(SDL_GetError());
    p->compensate(out,got/bytes);
    return got/bytes;
}
struct Stream::Impl {
    shared_ptr<DeviceStream> device;
    Packet* io{};
    Ring* ring{};
    float* buffer{};
    Converter converter;
    bool browser{},started{};
    int project{},stride{};
    uint32_t lastTick{},baseMissed{};
    double checked{};
    std::array<float,blockMax*4> packed{};
    std::array<float,2048*4> converted{};
    void write(const float* data,int n){
        if(ring->push(data,n,stride,buffer)!=n)
            throw Error(tr("Переполнение очереди ASIO","ASIO playback queue overflow"));
    }
    void pump(){
        if(!converter)return;
        int bytes=int(sizeof(float))*stride;
        for(;;){
            int result=SDL_GetAudioStreamData(converter.get(),converted.data(),2048*bytes);
            if(result<0)throw Error(SDL_GetError());
            if(!result)break;
            write(converted.data(),result/bytes);
        }
    }
    void check(){
        checkFault(*io,*device->link);
        if(!started)return;
        auto t=io->tick.load(std::memory_order_relaxed);
        auto now=ml::now();
        if(t!=lastTick){lastTick=t;checked=now;}
        if(now-checked>std::max(2.5,io->report.block*3./io->report.rate))
            throw Error(tr("Нет сигнала синхронизации от ASIO","ASIO clock has stalled"));
    }
    void stop(){
        if(started){
            started=false;
            uint32_t token=ring->enable.fetch_add(1,std::memory_order_release)+1;
            double deadline=now()+clamp(3.*io->report.block/io->report.rate,.15,1.6);
            while(ring->ack.load(std::memory_order_acquire)!=token){
                if(io->fault.load()||now()>deadline){
                    uint32_t ok=0;
                    io->fault.compare_exchange_strong(ok,uint32_t(Fault::LostClock));
                    throw Error(tr("ASIO не подтвердил остановку","ASIO did not acknowledge stop"));
                }
                device->link->wait(Signal::Done,4);
            }
        }
        // A timed-out driver could still be touching a block. Its mapping is
        // retired with the child. Never recycle unacknowledged ring storage.
        if(ring->ack.load(std::memory_order_acquire)!=ring->enable.load(std::memory_order_acquire))return;
        ring->read.store(ring->write.load(std::memory_order_acquire),std::memory_order_release);
        ring->draining=0;
        if(converter)SDL_ClearAudioStream(converter.get());
    }
};
Stream::Stream(const AudioOptions& opt,int rate,Input* input,bool preview):p(std::make_unique<Impl>()){
    p->device=DeviceStream::acquire(opt,input?input->p->channels:0,input?input->mask():0);
    auto& s=*p;
    auto& io=*s.device->io;
    s.io=&io;s.browser=preview;
    s.project=rate;s.stride=preview?2:4;
    s.ring=preview?&io.preview:&io.master;
    s.buffer=preview?io.cue:io.out;
    s.converter=convert(s.stride,rate,io.report.rate);
    if(input){
        auto& capture=*input->p;
        capture.converter=convert(capture.channels,io.report.rate,capture.rate);
        capture.alignment.clear();capture.latency=0;capture.applied=0;capture.done=false;
        if(opt.compensateIO){
            // Convert both delays together. Rounding each endpoint up can
            // shift the new take by almost two project frames.
            double lag=double(io.report.inputLatency+io.report.outputLatency)*rate/io.report.rate;
            capture.applied=lag;capture.latency=int(std::lround(lag));
            double adjust=clamp(capture.latency-lag,-.49999999,.49999999);
            if(std::abs(adjust)>1.e-7){
                for(int i=0;i<capture.channels;i+=2)
                    capture.alignment.emplace_back(std::make_unique<TimeShift>(adjust));
                capture.latency+=capture.alignment.front()->latency();
            }
        }
        capture.pipe=s.device->link;
        capture.io=&io;
    }
    if((preview?s.device->preview:s.device->playback).exchange(true))
        throw Error(tr("Интерфейс ASIO уже занят","ASIO interface already in use"));
}
Stream::~Stream(){
    try{p->stop();}catch(...){}
    (p->browser?p->device->preview:p->device->playback)=false;
}
int Stream::rate()const{return p->io->report.rate;}
int Stream::period()const{return p->io->report.block;}
int Stream::framesPerPeriod()const{return convertFrames(period(),rate(),p->project);}
int Stream::inputDelay()const{return convertFrames(p->io->report.inputLatency,rate(),p->project);}
int Stream::outputDelay()const{return convertFrames(p->io->report.outputLatency,rate(),p->project);}
int Stream::queued(){
    p->check();
    return convertFrames(p->ring->available(),rate(),p->project);
}
void Stream::wait(int ms){p->device->link->wait(Signal::Done,ms);}
void Stream::start(){
    if(p->started)return;
    checkFault(*p->io,*p->device->link);
    p->started=true;p->baseMissed=p->ring->missed;
    p->checked=now();p->ring->enable.fetch_add(1,std::memory_order_release);
    p->io->begin.store(1,std::memory_order_release);
    p->device->link->post(Signal::Control);
}
void Stream::stop(){p->stop();}
int Stream::misses()const{return int(p->ring->missed.load()-p->baseMissed);}
void Stream::put(std::span<const Frame> mix,std::span<const Frame> cue){
    int n=int(mix.size());
    if(n>blockMax||(!cue.empty()&&mix.size()!=cue.size()))throw Error("Invalid output block");
    auto* data=p->packed.data();
    if(p->browser)std::memcpy(data,mix.data(),mix.size_bytes());
    else for(int i=0;i<n;++i){
        data[i*4]=mix[i].l;data[i*4+1]=mix[i].r;
        data[i*4+2]=cue.empty()?0:cue[i].l;data[i*4+3]=cue.empty()?0:cue[i].r;
    }
    if(p->converter){
        if(!SDL_PutAudioStreamData(p->converter.get(),data,n*p->stride*int(sizeof(float))))throw Error(SDL_GetError());
        p->pump();
    }else p->write(data,n);
}
void Stream::flush(){
    p->ring->draining.store(1,std::memory_order_release);
    if(p->converter){
        if(!SDL_FlushAudioStream(p->converter.get()))throw Error(SDL_GetError());
        p->pump();
    }
}
}
