#include "transport.hpp"
#include "workers.hpp"
#include "take_writer.hpp"
#include "midi_sender.hpp"
#include "analyzer.hpp"
#include "audition.hpp"

namespace ml {
namespace {
struct StreamCloser {void operator()(SDL_AudioStream* stream)const{if(stream)SDL_DestroyAudioStream(stream);}};
using Stream=std::unique_ptr<SDL_AudioStream,StreamCloser>;
SDL_AudioDeviceID deviceId(bool capture,const string& name) {
    auto fallback=capture?SDL_AUDIO_DEVICE_DEFAULT_RECORDING:SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
    if(name.empty())return fallback;
    int count=0;
    auto* list=capture?SDL_GetAudioRecordingDevices(&count):SDL_GetAudioPlaybackDevices(&count);
    SDL_AudioDeviceID found=0;
    for(int i=0;i<count;++i) {
        const auto* label=SDL_GetAudioDeviceName(list[i]);
        if(label&&name==label){found=list[i];break;}
    }
    SDL_free(list);
    if(!found)throw Error(string(tr("Устройство отключено — ","Device unavailable — "))+name);
    return found;
}
void validateIO(const AudioOptions& opt) {
    if(opt.dual()&&opt.output.empty())
        throw Error(tr("Для Cue выберите основной выход по имени","Select the main output by name before enabling Cue"));
    if(opt.dual()&&!opt.separate()&&opt.mainPair==opt.cuePair)
        throw Error(tr("Для Cue нужна другая пара выходов","Cue needs a different pair of outputs"));
}
Stream streamFor(bool capture,int rate,const AudioOptions& config,AudioPort& port,bool headphones=false,bool multichannel=false){
    if(!capture)validateIO(config);
    string name=capture?config.input:headphones&&config.separate()?config.cueOutput:config.output;
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES,std::to_string(config.block).c_str());
    int pair=capture?config.inputPair:headphones&&config.dual()?config.cuePair:config.mainPair;
    int aux=!capture&&!headphones&&config.dual()&&!config.separate()?config.cuePair:-1;
    auto id=deviceId(capture,name);
    SDL_AudioSpec format{SDL_AUDIO_F32,2,rate};
    // Open using the physical layout to prevent implicit surround downmixing.
    SDL_AudioSpec device{};
    if((pair>=0||multichannel)&&SDL_GetAudioDeviceFormat(id,&device,nullptr)&&device.channels>=1&&device.channels<=8)
        format.channels=device.channels;
    Stream s(SDL_OpenAudioDeviceStream(id,&format,nullptr,nullptr));
    if(!s)throw Error(string(tr("Не удалось открыть аудиоустройство. ","Cannot open audio device. "))+SDL_GetError());
    if(!SDL_GetAudioStreamFormat(s.get(),capture?&device:nullptr,capture?nullptr:&device))
        throw Error(SDL_GetError());
    int channels=multichannel?device.channels:pair<0?2:std::max(device.channels,2);
    port={channels,multichannel?0:std::max(pair,0),aux};
    if(multichannel&&(channels<1||channels>maxInputs))throw Error(tr("Поддерживаются устройства с 1–8 входами","Choose a device with 1 to 8 inputs"));
    if((!multichannel&&!port.valid())||(!capture&&config.dual()&&device.channels<2))
        throw Error(fmt(tr("Выбранная пара недоступна на устройстве «%s». Каналов — %d.","Channel pair unavailable on %s. Channel count — %d."),name.c_str(),device.channels));
    if(channels!=format.channels){
        format.channels=channels;
        if(!SDL_SetAudioStreamFormat(s.get(),capture?nullptr:&format,capture?&format:nullptr))
            throw Error(SDL_GetError());
    }
    return s;
}
bool deliver(SDL_AudioStream* stream,const AudioPort& port,std::span<const Frame> mix,std::span<const Frame> cue={}){
    if(port.channels==2)return SDL_PutAudioStreamData(stream,mix.data(),int(mix.size_bytes()));
    SDL_AudioSpec output{};
    if(!SDL_GetAudioStreamFormat(stream,nullptr,&output)||output.channels!=port.channels)
        return SDL_SetError("Audio device layout changed");
    alignas(32) std::array<float,blockMax*8> packed;
    if(mix.size()>blockMax)return SDL_SetError("Audio block too large");
    port.pack(packed,mix,cue);
    return SDL_PutAudioStreamData(stream,packed.data(),int(mix.size())*port.frameBytes());
}
}
Audition::~Audition(){stop();}
void Audition::stop(){
    cancel=true;
    if(directWorker.joinable())directWorker.join();
    direct=false;
    if(stream)SDL_DestroyAudioStream(stream);
    stream=nullptr;src.reset();positionSamples=0;
}
double Audition::position()const{
    return src?double(positionSamples.load(std::memory_order_relaxed))/src->rate:0;
}
void SDLCALL Audition::callback(void* user,SDL_AudioStream* stream,int requested,int){
    auto& a=*static_cast<Audition*>(user);
    const auto& src=*a.src;
    if(a.flushed){
        if(!a.direct&&!SDL_GetAudioStreamQueued(stream))a.drained=true;
        return;
    }
    const int ramp=std::max(1,std::min(int(a.last/3),src.rate/250));
    int need=(requested+a.port.frameBytes()-1)/a.port.frameBytes();
    Frame chunk[1024];
    while(need>0){
        if(a.head==a.last){
            if(a.repeat.load(std::memory_order_relaxed)){
                a.head=a.first=0;
            }else{
                SDL_FlushAudioStream(stream);a.flushed=true;break;
            }
        }
        int count=int(std::min<int64_t>(std::min(need,1024),a.last-a.head));
        float gain=a.target.load(std::memory_order_relaxed);
        float step=(gain-a.previous)/std::max(count,1);
        for(int i=0;i<count;++i){
            auto pos=a.head++;
            float x=std::min(1.f,float(std::min(pos-a.first,a.last-pos-1))/ramp);
            a.previous+=step;
            auto sample=src.samples[pos]*(a.previous*x*a.level);
            chunk[i]={clamp(sample.l,-1.f,1.f),clamp(sample.r,-1.f,1.f)};
        }
        a.previous=gain;
        if(!deliver(stream,a.port,{chunk,size_t(count)})){a.drained=true;break;}
        need-=count;
    }
    a.positionSamples.store(a.head,std::memory_order_relaxed);
}
void Audition::play(shared_ptr<Source> s,const AudioOptions& opt,float gain,double start,bool loop){
    stop();
    if(!s||!s->count)return;
    Stream cue;
    direct=bool(opt.asio);
    if(direct){
        port={2,0,-1};
        SDL_AudioSpec from{SDL_AUDIO_F32,2,s->rate},to{SDL_AUDIO_F32,2,opt.asio.rate};
        cue.reset(SDL_CreateAudioStream(&from,&to));
        if(!cue)throw Error(SDL_GetError());
    }else cue=streamFor(false,s->rate,opt,port,true);
    level=opt.dual()?toGain(opt.room.cueDb):1.f;
    src=std::move(s);
    first=head=clamp<int64_t>(frames(start,src->rate),0,src->count-1);last=src->count;
    positionSamples=head;previous=target=clamp(gain,0.f,1.f);ratio=1;
    repeat=loop;flushed=false;drained=false;
    if(!SDL_SetAudioStreamGetCallback(cue.get(),callback,this)||(!direct&&!SDL_ResumeAudioStreamDevice(cue.get()))){
        string error=SDL_GetError();cue.reset();src.reset();throw Error(error);
    }
    stream=cue.release();error.clear();cancel=false;
    if(direct)directWorker=std::thread([this,opt]{
        try{playDirect(opt);}catch(const std::exception& e){error=e.what();}
        drained=true;
    });
}
void Audition::playDirect(const AudioOptions& opt){
    card::Stream output(opt,opt.asio.rate,nullptr,true);
    int target=std::max(2,opt.periods)*output.framesPerPeriod();
    bool started=false;
    std::array<Frame,blockMax> data;
    while(!cancel){
        int queued=output.queued();
        if(queued>=target){output.wait(3);continue;}
        int n=std::min(blockMax,std::max(128,output.framesPerPeriod()));
        int got=SDL_GetAudioStreamData(stream,data.data(),n*int(sizeof(Frame)));
        if(got<0)throw Error(SDL_GetError());
        if(!got&&flushed){
            output.flush();
            if(!started)output.start();
            while(!cancel&&output.queued())output.wait(4);
            return;
        }
        if(!got){SDL_Delay(1);continue;}
        output.put({data.data(),size_t(got)/sizeof(Frame)});
        if(!started&&output.queued()>=target){output.start();started=true;}
    }
}
void Audition::update(float gain,bool loop,float speed){
    if(!stream)return;
    if(drained){stop();if(!error.empty())throw Error(std::exchange(error,{}));return;}
    target=clamp(gain,0.f,1.f);repeat=loop;
    speed=clamp(speed,.5f,2.f);
    if(std::abs(speed-ratio)>.0001f&&SDL_SetAudioStreamFrequencyRatio(stream,speed))ratio=speed;
}

vector<DeviceInfo> devices(bool capture) {
    vector<DeviceInfo> v;
    int n=0;auto* ids=capture?SDL_GetAudioRecordingDevices(&n):SDL_GetAudioPlaybackDevices(&n);
    for(int i=0;i<n;++i){
        auto name=SDL_GetAudioDeviceName(ids[i]);
        SDL_AudioSpec spec{};int frames=0;SDL_GetAudioDeviceFormat(ids[i],&spec,&frames);
        if(name)v.push_back({name,spec.freq,frames,spec.channels});
    }
    SDL_free(ids);return v;
}

struct Transport::Impl {
    Replay recent;
    static constexpr int queueCapacity=64;
    std::array<VisualBlock,queueCapacity> queue;
    std::atomic<Id> inspectId{},compareId{};
    std::atomic<bool> profile{};
    std::atomic<float> focusHz{},focusQ{2};
    std::atomic<double> focusUntil{},deviceUntil{};
    std::atomic<Id> listenId{};
    std::atomic<AuditionMode> listenMode{};
    std::atomic<int> read{},write{},missed{},actualRate{},actualBuffer{};
    std::atomic<double> position{},timeline{};
    std::atomic<float> cpu{};
    std::atomic<bool> playing{};
    std::mutex guard;
    std::condition_variable changed;
    shared_ptr<MixGraph> plan;
    AudioOptions options;
    struct Command {
        bool play{},finish{},freeRun{},loop{},release{};
        double at{},loopA{},loopB{};
        int serial{},applied{};
    } state;
    MidiBuffer pending;
    MidiOutputs midiOut;
    string message;
    std::thread thread;
    Impl():thread([this]{run();}){}
    ~Impl() {
        {std::lock_guard lock(guard);state.finish=true;++state.serial;}
        changed.notify_all();
        if(thread.joinable())thread.join();
    }
    void push(const AudioBlock& block,int n){
        auto w=write.load(std::memory_order_relaxed),next=(w+1)%queueCapacity;
        if(next==read.load(std::memory_order_acquire))return;
        auto& dst=queue[w];dst.count=n;dst.levels=block.levels;
        if(!dst.source)std::copy_n(block.before.data(),n,dst.before.data());
        std::copy_n(block.master.data(),n,dst.master.data());
        write.store(next,std::memory_order_release);
    }
    void warn(string s){std::lock_guard lock(guard);message=std::move(s);}
    void run();
};
void Transport::Impl::run(){
    enableFloatMode();
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH);
    Stream output,headphones;
    std::unique_ptr<card::Stream> native;
    shared_ptr<card::Input> captureDevice;
    AudioPort primary,secondary;
    AudioOptions config;
    ListeningRoom room;
    shared_ptr<MixGraph> graph;
    int sr=0,last=-1,lag=0;
    int64_t head=0,carried=0,emitted=0;
    bool live=false,ending=false,started=false,warned=false,wrapped=false;
    double drainUntil=0;
    AudioBlock block;
    BandMonitor headphone;
    while(true)try{
        Command request;
        MidiBuffer notes;
        bool changedDevice=false;
        {
            std::unique_lock lock(guard);
            if(!state.finish&&!state.play&&last==state.serial){
                changed.wait_for(lock,std::chrono::milliseconds(1250),[&]{return state.finish||state.serial!=last||state.play;});
                if(!state.finish&&!state.play&&last==state.serial){
                    lock.unlock();output.reset();headphones.reset();native.reset();captureDevice.reset();graph.reset();
                    lock.lock();changed.wait(lock,[&]{return state.finish||state.serial!=last||state.play;});
                }
            }
            if(state.finish)break;
            request=state;
            if(!options.sameDevices(config)){changedDevice=true;config=options;}
            config.room=options.room;
            if(plan)graph=plan;
        }
        if(changedDevice){output.reset();headphones.reset();native.reset();captureDevice.reset();}
        if(!graph||!request.play){
            if(live)midiOut.stop();
            if(output&&live){SDL_PauseAudioStreamDevice(output.get());SDL_ClearAudioStream(output.get());}
            if(headphones&&live){SDL_PauseAudioStreamDevice(headphones.get());SDL_ClearAudioStream(headphones.get());}
            if(native){
                native->stop();
                if(captureDevice||request.release){native.reset();captureDevice.reset();}
            }
            if(request.release){output.reset();headphones.reset();}
            live=false;cpu=0;started=false;
            std::lock_guard lock(guard);
            state.applied=last=request.serial;playing=false;changed.notify_all();continue;
        }
        auto& recording=graph->monitor().recording;
        auto incoming=recording.feed?recording.feed->direct:nullptr;
        if(config.asio&&(!native||sr!=graph->rate()||incoming!=captureDevice)){
            output.reset();headphones.reset();native.reset();captureDevice.reset();
            sr=graph->rate();
            native=std::make_unique<card::Stream>(config,sr,incoming.get());
            captureDevice=std::move(incoming);
            actualRate=native->rate();actualBuffer=native->period();started=false;
            {std::lock_guard lock(guard);if(state.serial!=request.serial)continue;}
        }else if(!config.asio&&(!output||sr!=graph->rate())) {
            output.reset();headphones.reset();sr=graph->rate();
            output=streamFor(false,sr,config,primary);
            if(config.separate())headphones=streamFor(false,sr,config,secondary,true);
            SDL_AudioSpec spec{};int deviceFrames=0;
            SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(output.get()),&spec,&deviceFrames);
            actualRate=spec.freq;actualBuffer=deviceFrames;started=false;
        }
        if(last!=request.serial || !live){
            if(native)native->stop();
            else {SDL_PauseAudioStreamDevice(output.get());SDL_ClearAudioStream(output.get());}
            if(headphones){SDL_PauseAudioStreamDevice(headphones.get());SDL_ClearAudioStream(headphones.get());}
            graph->reset();headphone={};room={};
            if(live)midiOut.stop();
            emitted=0;
            head=frames(request.at,sr);carried=0;position=request.at;timeline=request.at;lag=graph->latency();
            live=true;playing=true;started=false;ending=false;warned=false;wrapped=false;missed=0;
            std::lock_guard lock(guard);
            state.applied=last=request.serial;changed.notify_all();
        }
        auto period=native?native->framesPerPeriod():clamp(config.block,64,blockMax);
        const int nBlock=clamp(period,native?8:64,blockMax);
        const int queueTarget=native?period*clamp(config.periods,1,8):
            std::max(nBlock*clamp(config.periods,2,8),actualBuffer.load()*2);
        int queued=native?native->queued():SDL_GetAudioStreamQueued(output.get());
        if(queued<0)throw Error(SDL_GetError());
        if(!native)queued/=primary.frameBytes();
        double ioDelay=native?double(native->outputDelay())/sr:double(actualBuffer.load())/std::max(1,actualRate.load());
        if(ending){
            if(queued==0&&now()>=drainUntil){
                std::lock_guard lock(guard);
                if(last==state.serial){state.play=false;position=graph->duration();playing=false;state.serial++;}
            }else SDL_Delay(2);
            continue;
        }
        if(queued>=queueTarget){
            if(native)native->wait(clamp(period*1000/sr,1,8));
            else SDL_Delay(unsigned(clamp(300*queued/sr,1,6)));
            continue;
        }
        if(native&&started)missed=native->misses();
        else if(!queued&&started)++missed;
        const auto& rec=graph->monitor().recording;
        const bool cycling=request.freeRun&&rec.loop&&rec.end>rec.start+.001;
        const bool loop=cycling||(!request.freeRun&&request.loop&&request.loopB>request.loopA+.001&&request.loopA<graph->duration());
        auto end=frames(cycling?rec.end:loop?request.loopB:graph->duration(),sr);
        lag=graph->latency();
        auto boundary=loop?end:end+lag;
        auto loopStart=loop?frames(cycling?rec.start:request.loopA,sr):0;
        if((!request.freeRun||cycling)&&head>=boundary) {
            if(loop){carried+=end-loopStart;head=loopStart;graph->wrap();wrapped=true;}
            else {
                if(native){native->flush();queued=native->queued();}
                else SDL_FlushAudioStream(output.get());
                if(headphones)SDL_FlushAudioStream(headphones.get());
                if(!started){
                    if(midiOut.active())midiOut.anchor(now()+ioDelay);
                    if(native)native->start();else SDL_ResumeAudioStreamDevice(output.get());
                    if(headphones)SDL_ResumeAudioStreamDevice(headphones.get());
                    started=true;
                }
                ending=true;drainUntil=now()+double(queued)/sr+ioDelay+midiOut.extra();continue;
            }
        }
        {
            std::lock_guard lock(guard);
            if(pending.count){
                notes.count=pending.count;std::copy_n(pending.events.begin(),notes.count,notes.events.begin());pending.count=0;
            }
        }
        int n=request.freeRun&&!cycling?nBlock:int(std::min<int64_t>(nBlock,boundary-head));
        if(n<=0)continue;
        double begin=now();
        auto& scope=queue[write.load(std::memory_order_relaxed)];
        scope.source=inspectId.load(std::memory_order_relaxed);
        scope.other=compareId.load(std::memory_order_relaxed);
        scope.audition=scope.source&&begin<deviceUntil.load(std::memory_order_acquire)&&
            scope.source==listenId.load(std::memory_order_relaxed)?listenMode.load(std::memory_order_relaxed):AuditionMode::Mix;
        scope.profile=profile.load(std::memory_order_relaxed)?&scope.times:nullptr;
        auto capture=scope.source||scope.other||scope.profile;
        if(!capture)scope.begin(head,lag);
        graph->render(head,n,block,notes.count?&notes:nullptr,capture?&scope:nullptr);
        if(midiOut.active()){
            MidiWires wires;
            graph->routeMidi(wires,head,n);
            if(started)midiOut.adjust(begin+double(queued-emitted)/sr+ioDelay);
            midiOut.schedule(wires,double(emitted+lag)/sr);
        }
        if(recent.armed()&&graph->monitor().hardware&&!rec.feed&&!rec.active){
            // Tap the master itself. Never record the microphone, browser,
            // metronome, PFL, room corrections or the headphone gain.
            int skip=int(clamp<int64_t>(lag-emitted,0,n));
            if(skip<n)recent.push(sr,request.serial,head+carried-lag+skip,graph->monitor().audition,
                {block.before.data()+skip,size_t(n-skip)},{block.master.data()+skip,size_t(n-skip)},
                loop?loopStart:0,loop?end:0);
        }
        emitted+=n;
        if(rec.print)rec.tap(head+carried-lag,sr,{block.master.data(),size_t(n)});
        if(!block.ok&&!warned){warn(tr("Плагин не ответил и переведён в обход","A plug-in stopped responding and was bypassed"));warned=true;}
        room.apply(block,n,sr,config.room,config.dual(),graph->monitor().mute);
        headphone.apply({block.listen.data(),size_t(n)},sr,
            begin<focusUntil.load(std::memory_order_relaxed)?focusHz.load(std::memory_order_relaxed):0,
            focusQ.load(std::memory_order_relaxed));
        auto cost=float((now()-begin)*sr/n);
        if(scope.profile)scope.times.elapsed=cost*scope.times.budget;
        cpu=cpu*.92f+cost*.08f;
        if(native)native->put({block.listen.data(),size_t(n)},{block.cue.data(),size_t(n)});
        else if(!deliver(output.get(),primary,{block.listen.data(),size_t(n)},{block.cue.data(),size_t(n)}))
            throw Error(SDL_GetError());
        if(headphones){
            // Two independent audio devices have independent sample clocks.
            // Keep the headphone queue bounded and compensate slow clock drift.
            int pending=SDL_GetAudioStreamQueued(headphones.get());
            if(pending<0)throw Error(SDL_GetError());
            pending/=secondary.frameBytes();
            if(pending>queueTarget+sr/4){SDL_ClearAudioStream(headphones.get());pending=0;}
            float diff=float(pending-queued);
            float adjustment=std::abs(diff)>nBlock?clamp(diff/(sr*2.f),-.004f,.004f):0.f;
            SDL_SetAudioStreamFrequencyRatio(headphones.get(),1+adjustment);
            if(!deliver(headphones.get(),secondary,{block.cue.data(),size_t(n)}))throw Error(SDL_GetError());
        }
        if(!started&&(native?native->queued():queued+n)>=queueTarget){
            if(midiOut.active())midiOut.anchor(now()+ioDelay);
            if(native)native->start();
            else if(!SDL_ResumeAudioStreamDevice(output.get()))throw Error(SDL_GetError());
            if(headphones&&!SDL_ResumeAudioStreamDevice(headphones.get()))throw Error(SDL_GetError());
            if(rec.feed&&!rec.feed->go.load(std::memory_order_relaxed)){
                int extra=captureDevice?captureDevice->compensation():0;
                rec.feed->graphLatency=lag+extra;rec.feed->go.store(true,std::memory_order_release);
            }
            started=true;
        }
        push(block,n);head+=n;
        auto heard=head-n-queued-lag-(native?native->outputDelay():0);
        auto unrolled=std::max(heard+carried,frames(request.at,sr));
        timeline=double(unrolled)/sr;
        if(cycling)heard=unrolled<end?unrolled:loopStart+(unrolled-loopStart)%(end-loopStart);
        else if(loop&&wrapped&&heard<loopStart){
            int64_t size=end-loopStart;
            heard=loopStart+(size-(loopStart-heard)%size)%size;
        }
        position=std::max(request.freeRun?request.at:0.,double(heard)/sr);
    }catch(const std::exception& e){
        midiOut.stop();
        output.reset();headphones.reset();native.reset();captureDevice.reset();live=false;playing=false;
        std::lock_guard lock(guard);
        message=e.what();state.play=false;state.applied=last=state.serial;changed.notify_all();
    }
}
Transport::Transport():p(std::make_unique<Impl>()){}
Transport::~Transport()=default;
void Transport::outputs(const MidiDestinations& config,const MidiSwitches& active,const MidiConnect& open){
    stop();
    std::lock_guard lock(p->guard);
    if(p->state.play||p->state.serial!=p->state.applied)throw Error(tr("Сначала остановите воспроизведение","Stop playback first"));
    p->midiOut.configure(config,active,open);
}
MidiOutputStatus Transport::midiOutput(int port)const{
    std::lock_guard lock(p->guard);
    return p->midiOut.status(port);
}
void Transport::monitoring(const RoomSettings& room){
    std::lock_guard lock(p->guard);p->options.room=room;
}
void Transport::configure(const AudioOptions& o){
    AudioWorkers::preference(o.threads);
    std::lock_guard lock(p->guard);
    bool reset=!p->options.sameDevices(o);
    p->options=o;
    if(reset){p->state.at=p->position;++p->state.serial;p->changed.notify_all();}
}
void Transport::publish(const Project& doc,const Monitor& monitor) {
    shared_ptr<MixGraph> previous;
    auto routed=monitor;
    {std::lock_guard lock(p->guard);previous=p->plan;
        if(routed.threads<0)routed.threads=p->options.threads;
        routed.privateClick=p->options.dual()&&p->options.room.privateClick;
        if(!p->options.dual())routed.pfl.clear();
    }
    auto plan=make_shared<MixGraph>(doc,routed,false,previous.get());
    {std::lock_guard lock(p->guard);p->plan=std::move(plan);p->state.loop=doc.loop;
     p->state.loopA=doc.loopStart;p->state.loopB=doc.loopEnd>doc.loopStart?doc.loopEnd:doc.duration();
     if(monitor.mode==Monitor::Mode::Reference&&doc.ref().region()&&doc.ref().src&&doc.duration()<=0){
         p->state.loop=true;p->state.loopA=0;p->state.loopB=doc.ref().length();
     }}
}
void Transport::play(double at,bool freeRun){
    std::lock_guard lock(p->guard);
    if(!p->plan)return;
    p->state.play=true;p->state.release=false;p->state.freeRun=freeRun;p->state.at=std::max(freeRun?-2048.:0.,at);
    p->position=p->state.at;p->timeline=p->state.at;p->playing=true;
    ++p->state.serial;p->changed.notify_all();
}
void Transport::seek(double at){
    std::lock_guard lock(p->guard);
    p->state.at=std::max(0.,at);p->position=p->state.at;
    ++p->state.serial;p->changed.notify_all();
}
void Transport::stop(bool wait){
    std::unique_lock lock(p->guard);p->state.play=false;p->playing=false;
    p->pending.count=0;++p->state.serial;p->changed.notify_all();
    if(wait)p->changed.wait_for(lock,std::chrono::milliseconds(2000),[&]{return p->state.applied==p->state.serial;});
}
void Transport::releaseDevices(){
    std::unique_lock lock(p->guard);
    p->state.play=false;p->playing=false;p->state.release=true;
    p->pending.count=0;++p->state.serial;p->changed.notify_all();
    if(!p->changed.wait_for(lock,std::chrono::seconds(4),[&]{return p->state.applied==p->state.serial;}))
        throw Error(tr("Аудиоустройство ещё занято","Audio device is still busy"));
}
void Transport::forgetIfStopped(){
    shared_ptr<MixGraph> old;
    {std::lock_guard lock(p->guard);if(!p->state.play)old=std::move(p->plan);}
}
void Transport::note(uint8_t key,uint8_t velocity){
    std::lock_guard lock(p->guard);p->pending.add(0,velocity?144:128,key,velocity);
}
void Transport::midi(MidiEvent event){
    std::lock_guard lock(p->guard);p->pending.add(0,event.status,event.key,event.value,event.flags);
}
void Transport::panic(){
    std::lock_guard lock(p->guard);p->pending.count=0;
    if(!p->state.play)return;
    for(int ch=0;ch<16;++ch){
        p->pending.add(0,uint8_t(176|ch),64,0);
        p->pending.add(0,uint8_t(176|ch),120,0);
        p->pending.add(0,uint8_t(224|ch),0,64);
    }
}
bool Transport::playing()const{return p->playing;}
double Transport::position()const{return p->position;}
double Transport::timeline()const{return p->timeline;}
float Transport::load()const{return p->cpu;}
int Transport::glitches()const{return p->missed;}
int Transport::deviceBuffer()const{return p->actualBuffer;}
int Transport::deviceRate()const{return p->actualRate;}
int Transport::latency()const{std::lock_guard lock(p->guard);return p->plan?p->plan->latency():0;}
void Transport::listenBand(float hz,float q){
    p->focusHz.store(hz,std::memory_order_relaxed);
    p->focusQ.store(q,std::memory_order_relaxed);
    p->focusUntil.store(hz>0?now()+.45:0,std::memory_order_relaxed);
}
void Transport::listenDevice(Id source,AuditionMode mode){
    p->listenId.store(source,std::memory_order_relaxed);
    p->listenMode.store(mode,std::memory_order_relaxed);
    p->deviceUntil.store(mode!=AuditionMode::Mix?now()+.45:0,std::memory_order_release);
}
Replay& Transport::replay(){return p->recent;}
void Transport::profile(bool enabled){p->profile.store(enabled,std::memory_order_relaxed);}
void Transport::inspect(Id source,Id other){
    p->inspectId.store(source,std::memory_order_relaxed);
    p->compareId.store(other,std::memory_order_relaxed);
}
bool Transport::pop(VisualBlock& block){
    int i=p->read.load(std::memory_order_relaxed);
    if(i==p->write.load(std::memory_order_acquire))return false;
    auto& src=p->queue[i];
    block.count=src.count;block.levels=src.levels;
    if(src.profile)block.times.copyFrom(src.times);
    else block.times.count=0;
    block.copyFrom(src,src.count);
    std::copy_n(src.master.data(),src.count,block.master.data());
    p->read.store((i+1)%Impl::queueCapacity,std::memory_order_release);return true;
}
string Transport::error(){
    std::lock_guard lock(p->guard);return std::exchange(p->message,{});
}

struct Recorder::Impl {
    std::thread worker;
    std::atomic<bool> stop{},failed{};
    std::atomic<int64_t> count{};
    std::array<std::atomic<float>,maxInputs> levels{};
    string error;
    Path file;
    int rate{};
    std::array<RecordPeak,2048> peaks{};
    std::array<RecordPeak,maxInputs> buckets{};
    std::atomic<int> read{},write{};
    void preview(std::span<const Frame> chunk,int lane=0){
        auto& bucket=buckets[lane];bucket.lane=lane;
        int64_t frame=count.load(std::memory_order_relaxed);
        int width=std::max(1,rate/100);
        for(auto f:chunk){
            bucket.low=std::min({bucket.low,f.l,f.r});
            bucket.high=std::max({bucket.high,f.l,f.r});
            if(++frame-bucket.first>=width){
                auto i=write.load(std::memory_order_relaxed),next=(i+1)%int(peaks.size());
                if(next!=read.load(std::memory_order_acquire)){
                    peaks[i]=bucket;
                    write.store(next,std::memory_order_release);
                }
                bucket={frame,0,0,lane};
            }
        }
    }
    ~Impl(){stop=true;if(worker.joinable())worker.join();}
};
Recorder::Recorder():p(std::make_unique<Impl>()){}
Recorder::~Recorder()=default;
void Recorder::start(Path file,int rate,const AudioOptions& config,const RecordOptions& options,const RecordRun& run){
    if(active())return;
    if(run.print&&!run.feed)throw Error(tr("Нет сигнала мастера","No master feed"));
    p=std::make_unique<Impl>();
    Stream input;
    AudioPort channels;
    const bool multiple=!run.inputs.empty();
    if(multiple&&(run.print||run.inputs.size()>maxInputs))throw Error(tr("Некорректный набор входов","Invalid input layout"));
    const bool probing=run.feed&&bool(run.feed->probe);
    if(probing&&(multiple||run.print||run.inputTrack||!file.empty()))
        throw Error(tr("Некорректная калибровка","Invalid calibration route"));
    if(!run.print&&config.asio){
        if(!run.feed)throw Error("ASIO recording needs a synchronized transport");
        int count=std::min(config.asio.inputs,maxInputs);
        if(count<1)throw Error(tr("Входы ASIO отсутствуют","No ASIO inputs"));
        channels={count,multiple?0:std::max(0,config.inputPair),-1};
        uint32_t mask=0;
        if(multiple){
            for(auto& row:run.inputs){
                row.validate(count);
                mask|=(row.route.stereo?3u:1u)<<row.route.channel;
            }
        }else if(count==1)mask=1;
        else{
            if(!channels.valid())throw Error(tr("Нет такой пары ASIO","ASIO input pair is unavailable"));
            mask=(options.channels==RecordChannels::Left?1u:options.channels==RecordChannels::Right?2u:3u)<<(channels.main*2);
        }
        run.feed->direct=make_shared<card::Input>(rate,count,mask);
    }else if(!run.print)input=streamFor(true,rate,config,channels,false,multiple);
    vector<std::unique_ptr<TakeWriter>> writers;
    if(multiple){
        for(const auto& route:run.inputs)route.validate(channels.channels);
        for(const auto& row:run.inputs)
            writers.push_back(std::make_unique<TakeWriter>(row.file,rate,!row.route.stereo));
        file=run.inputs.front().file;
    }else if(!probing)writers.push_back(std::make_unique<TakeWriter>(file,rate,!run.print&&options.channels!=RecordChannels::Stereo));
    p->file=std::move(file);p->rate=rate;
    const auto offset=frames(config.recordOffset*.001,rate);
    p->worker=std::thread([impl=p.get(),in=std::move(input),wr=std::move(writers),run,options,offset,rate,channels,multiple]{
        try{
            std::array<Frame,4096> samples;
            vector<float> input(!multiple&&channels.channels==2&&!(run.feed&&run.feed->direct)?0:samples.size()*channels.channels);
            auto emit=[&](std::span<const Frame> chunk){
                if(chunk.empty())return;
                if(run.feed&&run.feed->probe){
                    auto& tap=*run.feed->probe;
                    if(tap.size()+chunk.size()>size_t(rate)*6)throw Error(tr("Время калибровки истекло","Calibration timed out"));
                    for(auto frame:chunk)tap.push_back(frame.l);
                }else{wr.front()->write(chunk);impl->preview(chunk);}
                impl->count+=int64_t(chunk.size());
            };
            auto level=[&](float v,int channel=0){
                auto& peak=impl->levels[channel];peak=std::max(v,peak.load()*.9f);
            };
            if(run.print){
                for(;;){
                    const bool finishing=impl->stop.load();
                    auto n=run.feed->pop(samples);
                    if(n){
                        float peak=0;for(size_t i=0;i<n;++i)peak=std::max(peak,samples[i].peak());
                        level(peak);emit({samples.data(),n});
                    }else if(finishing)break;
                    else SDL_Delay(1);
                    if(run.feed->overflow)impl->failed=true;
                }
            }else{
                // Start the input clock together with the output device. On a
                // cold device the time required to open it can exceed a beat.
                while(run.feed&&!run.feed->go.load(std::memory_order_acquire)&&!impl->stop)SDL_Delay(1);
                if(impl->stop)return;
                auto* direct=run.feed?run.feed->direct.get():nullptr;
                if(!direct&&!SDL_ResumeAudioStreamDevice(in.get()))throw Error(SDL_GetError());
                const auto lag=run.feed?run.feed->graphLatency:0;
                int64_t skip=std::max<int64_t>(0,frames(run.lead,rate)+lag-offset);
                const float gain=toGain(options.gain);
                for(;;){
                    const bool finishing=impl->stop.load();
                    if(finishing&&!direct)SDL_PauseAudioStreamDevice(in.get());
                    auto* pcm=input.empty()?reinterpret_cast<float*>(samples.data()):input.data();
                    int n=0;
                    if(direct){
                        n=direct->read(pcm,int(samples.size()),finishing);
                        if(direct->overflow())impl->failed=true;
                    }else{
                        int count=SDL_GetAudioStreamData(in.get(),pcm,int(samples.size())*channels.frameBytes());
                        if(count<0)throw Error(SDL_GetError());
                        n=count/channels.frameBytes();
                    }
                    if(!multiple&&!input.empty()){
                        if(channels.channels==1)for(int i=0;i<n;++i)samples[i]={input[i],input[i]};
                        else channels.extract({samples.data(),size_t(n)},input);
                    }
                    if(!n){
                        if(finishing)break;
                        SDL_Delay(1);continue;
                    }
                    std::span<Frame> chunk{samples.data(),size_t(n)};
                    auto discard=std::min<int64_t>(n,skip);skip-=discard;
                    if(multiple){
                        SDL_AudioSpec actual{};
                        if(!direct&&(!SDL_GetAudioStreamFormat(in.get(),&actual,nullptr)||actual.channels!=channels.channels))
                            throw Error(tr("Число каналов на входе изменилось. Запись остановлена.","Input layout changed. Recording stopped."));
                        auto part=chunk.subspan(size_t(discard));
                        for(size_t i=0;i<run.inputs.size();++i){
                            auto& row=run.inputs[i];
                            level(row.extract(input,channels.channels,chunk),int(i));
                            if(row.monitor)row.monitor->push(chunk);
                            if(!part.empty()){
                                wr[i]->write(part);impl->preview(part,int(i));
                            }
                        }
                        impl->count+=int64_t(part.size());
                    }else{
                        level(inputStage(chunk,options.channels,gain));
                        if(run.feed&&run.inputTrack)run.feed->push(chunk);
                        emit(chunk.subspan(size_t(discard)));
                    }
                }
            }
            if(impl->count)for(auto& sink:wr)sink->finish();
            if(run.feed&&run.feed->direct&&run.feed->direct->overflow())
                throw Error(tr("Переполнение входного буфера ASIO. Сохранена неполная запись.","ASIO input overflow. A partial take was saved."));
            if(run.print&&run.feed->overflow)throw Error(tr("Диск не успел записать мастер. Неполный файл сохранён в Recordings.",
                "Master recording overrun. The partial file was saved in Recordings."));
        }catch(const std::exception& e){impl->error=e.what();impl->failed=true;}
    });
}
Path Recorder::finish(){
    if(!active())return {};
    p->stop=true;p->worker.join();
    if(!p->error.empty())throw Error(p->error);
    return p->count?p->file:Path{};
}
bool Recorder::failed()const{return p->failed;}
bool Recorder::pop(RecordPeak& peak){
    auto r=p->read.load(std::memory_order_relaxed);
    if(r==p->write.load(std::memory_order_acquire))return false;
    peak=p->peaks[r];p->read.store((r+1)%int(p->peaks.size()),std::memory_order_release);return true;
}
bool Recorder::active()const{return p->worker.joinable();}
float Recorder::peak(int lane)const{
    if(lane>=0&&lane<maxInputs)return p->levels[lane].load();
    float result=0;
    for(auto& peak:p->levels)result=std::max(result,peak.load());
    return result;
}
double Recorder::seconds()const{return p->rate?double(p->count)/p->rate:0.;}
}
