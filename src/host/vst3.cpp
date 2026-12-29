#include "effect.hpp"
#include "v3notes.hpp"
#if defined(__linux__)
#include <poll.h>
#endif

namespace ml::plug::v3 {
struct Buses {
    int aux{-1};
    vector<AudioBusBuffers> list;
    vector<vector<float*>> pointers;
    vector<vector<float>> buffers;
    vector<SpeakerArrangement> layouts;
    void describe(IComponent* c,IAudioProcessor* proc,BusDirection dir) {
        auto n=c->getBusCount(kAudio,dir);
        if(n<0||n>128)throw Error("Unsupported VST3 bus count");
        list.resize(n);pointers.resize(n);buffers.resize(n);layouts.resize(n);
        for(int i=0;i<n;++i) {
            proc->getBusArrangement(dir,i,layouts[i]);
            if(!i)layouts[i]=SpeakerArr::kStereo;
        }
    }
    void allocate(IComponent* c,BusDirection dir) {
        aux=-1;
        for(int i=0;i<int(list.size());++i){
            BusInfo info{};
            if(c->getBusInfo(kAudio,dir,i,info)!=kResultOk)throw Error("Cannot read VST3 audio buses");
            if(info.channelCount<0||info.channelCount>64)throw Error("Unsupported channel count");
            bool side=dir==kInput&&i>0&&aux<0&&info.busType==kAux&&info.channelCount>0&&info.channelCount<=2;
            if(c->activateBus(kAudio,dir,i,i==0||side)==kResultOk&&side)aux=i;
            auto& bus=list[i];bus.numChannels=info.channelCount;
            buffers[i].assign(size_t(bus.numChannels)*blockMax,0);
            auto& p=pointers[i];p.resize(bus.numChannels);
            for(int j=0;j<bus.numChannels;++j)p[j]=buffers[i].data()+j*blockMax;
            bus.channelBuffers32=p.data();bus.silenceFlags=i?~uint64(0):0;
        }
    }
    int channels() const{return list.empty()?0:list[0].numChannels;}
};

class Modern final:public Effect, public IHostApplication,public IComponentHandler,public IComponentHandler2,public IPlugFrame
#if defined(__linux__)
    ,public Linux::IRunLoop
#endif
{
    IPluginFactory* factory{};
    IComponent* component{};
    IAudioProcessor* processor{};
    IEditController* controller{};
    IConnectionPoint* compPoint{};
    IConnectionPoint* ctrlPoint{};
    IPlugView* view{};
    bool initialized{},separate{},active{},running{},attached{},resizeBusy{};
    int processMode{};
    Buses in,out;
    Events events,outEvents;
    NoteEvents perNote;
    Changes inputs,outputs;
    ParameterPipe toProcessor,toEditor;
    std::atomic<int> restart{};
    double lastDelayCheck{};
    // Only the controller thread queries IMidiMapping. Parameter IDs can be
    // updated by restartComponent while the audio thread is processing.
    std::array<std::atomic<ParamID>,16*130> assignments{};
    void refreshAssignments(){
        auto* map=query<IMidiMapping>(controller,IMidiMapping_iid);
        for(int ch=0;ch<16;ch++)for(int number=0;number<130;number++){
            ParamID id=kNoParamId;
            if(map&&map->getMidiControllerAssignment(0,int16(ch),CtrlNumber(number),id)!=kResultOk)id=kNoParamId;
            assignments[ch*130+number].store(id,std::memory_order_relaxed);
        }
        v3::release(map);
        perNote.refresh(controller);
    }
    void importControlChanges(int n){
        for(int i=0;i<std::min(w.eventCount,maxEvents);++i){
            auto& m=w.events[i];int number;double value;
            if(perNote.mapped(m))continue;
            switch(m.status&240){
            case 176:number=m.key&127;value=(m.value&127)/127.;break;
            case 208:number=kAfterTouch;value=(m.key&127)/127.;break;
            case 224:number=kPitchBend;value=((m.key&127)|((m.value&127)<<7))/16383.;break;
            default:continue;
            }
            auto id=assignments[(m.status&15)*130+number].load(std::memory_order_relaxed);
            if(id==kNoParamId)continue;
            inputs.add(id,value,clamp(m.sample,0,n-1));
            if(!w.mode)toEditor.push(id,value);
        }
    }
    void refreshLatency(){
        if(!processor)return;
        auto delay=int32(std::min<uint32>(processor->getLatencySamples(),768000));
        if(delay!=w.latency){w.latency=delay;++w.revision;}
    }
    void flushParameterEdits(){
        // While stopped, the processor has not yet seen edits made in the controller.
        // VST3 permits a zero-sample call for parameter delivery. The host command
        // handler excludes concurrent processing for state and lifecycle commands.
        if(!running||toProcessor.head.load()==toProcessor.tail.load())return;
        inputs.count=outputs.count=events.count=outEvents.count=0;
        toProcessor.drain([&](auto id,auto value){inputs.add(id,value);});
        ProcessContext ctx{};ctx.tempo=120;ctx.sampleRate=w.rate;
        ctx.timeSigNumerator=4;ctx.timeSigDenominator=4;
        ctx.state=ProcessContext::kTempoValid|ProcessContext::kTimeSigValid;
        ProcessData d;
        d.numSamples=0;d.processMode=processMode;d.symbolicSampleSize=kSample32;
        d.numInputs=int32(in.list.size());d.numOutputs=int32(out.list.size());
        d.inputs=in.list.data();d.outputs=out.list.data();
        d.processContext=&ctx;d.inputEvents=&events;d.outputEvents=&outEvents;
        d.inputParameterChanges=&inputs;d.outputParameterChanges=&outputs;
        if(processor->process(d)!=kResultOk){
            for(int i=0;i<inputs.count;++i){
                auto& q=inputs.list[i];
                if(q.count)toProcessor.push(q.id,q.points[q.count-1].value);
            }
        }
        refreshLatency();
    }
#if defined(__linux__)
    struct Watch {Linux::IEventHandler* handler;int fd;};
    struct Timer {Linux::ITimerHandler* handler;double period,next;};
    vector<Timer> timers;
    vector<Watch> watchers;
#endif
    IHostApplication* context(){return static_cast<IHostApplication*>(this);}
    void deactivate() {
        if(running)processor->setProcessing(false);
        if(active)component->setActive(false);
        running=false;active=false;
    }
    void syncController() {
        if(!controller||!separate)return;
        Stream state;
        if(component->getState(&state)==kResultOk){
            state.cursor=0;controller->setComponentState(&state);
        }
    }
public:
    explicit Modern(Wire& w):Effect(w){}
    ~Modern() override{shutdown();}
    tresult PLUGIN_API queryInterface(const TUID id,void** ret) override {
        if(!ret)return kInvalidArgument;
        *ret=nullptr;
        if(same(id,IHostApplication_iid)||same(id,FUnknown_iid))*ret=context();
        else if(same(id,IComponentHandler_iid))*ret=static_cast<IComponentHandler*>(this);
        else if(same(id,IComponentHandler2_iid))*ret=static_cast<IComponentHandler2*>(this);
        else if(same(id,IPlugFrame_iid))*ret=static_cast<IPlugFrame*>(this);
#if defined(__linux__)
        else if(same(id,Linux::IRunLoop_iid))*ret=static_cast<Linux::IRunLoop*>(this);
#endif
        return *ret?kResultOk:kNoInterface;
    }
    uint32 PLUGIN_API addRef() override {return 1;}
    uint32 PLUGIN_API release() override {return 1;}
    tresult PLUGIN_API getName(String128 name) override {
        std::copy_n(u"MasterLab",10,name);return kResultOk;
    }
    tresult PLUGIN_API createInstance(TUID cid,TUID interfaceId,void** ret) override {
        if(!ret)return kInvalidArgument;
        *ret=nullptr;
        if(same(cid,IMessage_iid)&&same(interfaceId,IMessage_iid))*ret=static_cast<IMessage*>(new Message());
        if(same(cid,IAttributeList_iid)&&same(interfaceId,IAttributeList_iid))*ret=static_cast<IAttributeList*>(new Attrs());
        return *ret?kResultOk:kNoInterface;
    }
    tresult PLUGIN_API beginEdit(ParamID id) override{nativeEdit(id,EditPhase::Begin);return kResultOk;}
    tresult PLUGIN_API performEdit(ParamID id,ParamValue value) override{
        if(!std::isfinite(value))return kInvalidArgument;
        if(SDL_IsMainThread()&&quiet)return kResultOk;
        nativeEdit(id,EditPhase::Value,float(value));
        toProcessor.push(id,value);++w.revision;return kResultOk;
    }
    tresult PLUGIN_API endEdit(ParamID id) override{nativeEdit(id,EditPhase::End);return kResultOk;}
    tresult PLUGIN_API restartComponent(int32 flags) override{restart.fetch_or(flags);return kResultOk;}
    tresult PLUGIN_API setDirty(TBool b) override{if(b)++w.revision;return kResultOk;}
    tresult PLUGIN_API requestOpenEditor(FIDString) override{return kNotImplemented;}
    tresult PLUGIN_API startGroupEdit() override{return kResultOk;}
    tresult PLUGIN_API finishGroupEdit() override{return kResultOk;}
    tresult PLUGIN_API resizeView(IPlugView* v,ViewRect* r) override {
        if(!r||v!=view||!window||resizeBusy)return kResultFalse;
        resizeBusy=true;resize(r->getWidth(),r->getHeight());v->onSize(r);resizeBusy=false;
        return kResultOk;
    }
#if defined(__linux__)
    tresult PLUGIN_API registerEventHandler(Linux::IEventHandler* h,Linux::FileDescriptor f) override{
        if(!h||f<0)return kInvalidArgument;
        watchers.push_back({h,f});return kResultOk;
    }
    tresult PLUGIN_API unregisterEventHandler(Linux::IEventHandler* h) override{
        std::erase_if(watchers,[=](auto w){return w.handler==h;});return kResultOk;
    }
    tresult PLUGIN_API registerTimer(Linux::ITimerHandler* h,Linux::TimerInterval ms) override{
        if(!h)return kInvalidArgument;
        timers.push_back({h,.001*std::max<uint64>(1,ms),now()+.001*ms});return kResultOk;
    }
    tresult PLUGIN_API unregisterTimer(Linux::ITimerHandler* h) override{
        std::erase_if(timers,[=](auto t){return t.handler==h;});return kResultOk;
    }
#endif
    void init(IPluginFactory* f){
        factory=f;
        if(auto* f3=query<IPluginFactory3>(factory,IPluginFactory3_iid)) {
            f3->setHostContext(context());f3->release();
        }
        auto* f2=query<IPluginFactory2>(factory,IPluginFactory2_iid);
        PFactoryInfo info{};factory->getFactoryInfo(&info);
        TUID selected{};
        const auto count=std::min<int32>(factory->countClasses(),2048);
        for(int32 i=0;i<count && w.classCount<maxClasses;++i) {
            PClassInfo c{};
            if(factory->getClassInfo(i,&c)!=kResultOk||str(c.category)!=kVstAudioEffectClass)continue;
            string uid=hex({reinterpret_cast<const uint8_t*>(c.cid),16});
            if(!w.probe && w.uid[0] && uid!=str(w.uid))continue;
            auto& d=w.classes[w.classCount++];
            copy(d.name,str(c.name));copy(d.vendor,str(info.vendor));copy(d.uid,uid);
            PClassInfo2 details{};
            if(f2&&f2->getClassInfo2(i,&details)==kResultOk){
                if(details.vendor[0])copy(d.vendor,str(details.vendor));
                d.instrument=str(details.subCategories).find("Instrument")!=string::npos;
            }
            if(!w.probe){std::memcpy(selected,c.cid,16);break;}
        }
        v3::release(f2);
        if(!w.classCount)throw Error("Audio processor class not found");
        if(w.probe)return;
        void* raw=nullptr;
        if(factory->createInstance(selected,IComponent_iid,&raw)!=kResultOk||!raw)throw Error("Cannot create VST3 component");
        component=static_cast<IComponent*>(raw);
        component->setIoMode(kSimple);
        if(component->initialize(context())!=kResultOk)throw Error("VST3 component initialization failed");
        initialized=true;
        processor=query<IAudioProcessor>(component,IAudioProcessor_iid);
        if(!processor||processor->canProcessSampleSize(kSample32)!=kResultOk)
            throw Error("VST3 requires unavailable sample precision");
        controller=query<IEditController>(component,IEditController_iid);
        if(!controller) {
            TUID cid{};
            raw=nullptr;
            if(component->getControllerClassId(cid)==kResultOk&&
               factory->createInstance(cid,IEditController_iid,&raw)==kResultOk&&raw) {
                controller=static_cast<IEditController*>(raw);
                if(controller->initialize(context())==kResultOk)separate=true;
                else v3::release(controller);
            }
        }
        if(controller){
            controller->setComponentHandler(this);
            if(separate){
                compPoint=query<IConnectionPoint>(component,IConnectionPoint_iid);
                ctrlPoint=query<IConnectionPoint>(controller,IConnectionPoint_iid);
                if(compPoint&&ctrlPoint){compPoint->connect(ctrlPoint);ctrlPoint->connect(compPoint);}
                syncController();
            }
            w.numParameters=clamp(controller->getParameterCount(),0,65536);
            w.editor=1;
        }
        w.hasInput=component->getBusCount(kAudio,kInput)>0;
        w.hasOutput=component->getBusCount(kAudio,kOutput)>0;
        if(!w.hasInput&&component->getBusCount(kEvent,kInput))w.classes[0].instrument=true;
    }
    bool prepare() override {
        deactivate();
        in.describe(component,processor,kInput);out.describe(component,processor,kOutput);
        if(out.list.empty())return false;
        processor->setBusArrangements(in.layouts.data(),int32(in.list.size()),out.layouts.data(),int32(out.list.size()));
        in.allocate(component,kInput);out.allocate(component,kOutput);
        w.auxiliary=in.aux>=0;
        if(out.channels()<1||out.channels()>2||in.channels()>2)return false;
        for(auto dir:{kInput,kOutput}) {
            int n=std::min(128,component->getBusCount(kEvent,dir));
            for(int i=0;i<n;++i)component->activateBus(kEvent,dir,i,i==0);
        }
        processMode=w.mode?kOffline:kRealtime;
        ProcessSetup setup{processMode,kSample32,blockMax,double(w.rate)};
        if(processor->setupProcessing(setup)!=kResultOk) {
            if(processMode==kRealtime)return false;
            setup.processMode=processMode=kRealtime;
            if(processor->setupProcessing(setup)!=kResultOk)return false;
        }
        if(component->setActive(true)!=kResultOk)return false;
        active=true;
        auto status=processor->setProcessing(true);
        if(status!=kResultOk&&status!=kNotImplemented)return false;
        perNote.reset();running=true;w.latency=int32(processor->getLatencySamples());refreshAssignments();
        return true;
    }
    bool process() override {
        if(!running)return false;
        const int n=w.samples;
        if(in.channels()==1){
            auto* p=in.pointers[0][0];
            for(int i=0;i<n;++i)p[i]=(w.in[0][i]+w.in[1][i])*.5f;
        }else if(in.channels()==2) {
            for(int i=0;i<2;++i)std::copy_n(w.in[i],n,in.pointers[0][i]);
        }
        if(!in.list.empty())in.list[0].silenceFlags=0;
        if(in.aux>=0){
            auto& bus=in.list[in.aux];
            bus.silenceFlags=w.hasSide?0:((uint64(1)<<bus.numChannels)-1);
            for(int ch=0;ch<bus.numChannels;++ch){
                auto* p=bus.channelBuffers32[ch];
                if(!w.hasSide)std::fill_n(p,n,0.f);
                else if(bus.numChannels==1)for(int i=0;i<n;++i)p[i]=.5f*(w.side[0][i]+w.side[1][i]);
                else std::copy_n(w.side[ch],n,p);
            }
        }
        out.list[0].silenceFlags=0;
        for(auto* p:out.pointers[0])std::fill_n(p,n,0.f);
        ProcessContext ctx{};
        ctx.sampleRate=w.rate;ctx.projectTimeSamples=w.frame;
        ctx.continousTimeSamples=w.continuous;ctx.tempo=w.bpm;
        ctx.projectTimeMusic=w.clock.position(w.frame,w.rate,w.bpm);
        auto& m=w.clock.meter;
        ctx.barPositionMusic=w.clock.atBar(ctx.projectTimeMusic);
        ctx.timeSigNumerator=m.numerator;ctx.timeSigDenominator=m.denominator;
        ctx.cycleStartMusic=w.clock.loopStart;ctx.cycleEndMusic=w.clock.loopEnd;
        ctx.state=ProcessContext::kPlaying|ProcessContext::kTempoValid|ProcessContext::kTimeSigValid
          |ProcessContext::kProjectTimeMusicValid|ProcessContext::kBarPositionValid|ProcessContext::kContTimeValid;
        if(w.clock.recording)ctx.state|=ProcessContext::kRecording;
        if(ctx.cycleEndMusic>ctx.cycleStartMusic)ctx.state|=ProcessContext::kCycleValid|ProcessContext::kCycleActive;
        ProcessData d;
        d.numSamples=n;d.symbolicSampleSize=kSample32;d.processMode=processMode;
        d.numInputs=int32(in.list.size());d.numOutputs=int32(out.list.size());
        d.inputs=in.list.data();d.outputs=out.list.data();d.processContext=&ctx;
        perNote.import(w,events);outEvents.count=0;d.inputEvents=&events;d.outputEvents=&outEvents;
        inputs.count=0;outputs.count=0;
        toProcessor.drain([&](auto id,auto value){inputs.add(id,value);});
        importControlChanges(n);
        for(int i=0;i<std::min(maxEvents,w.changeCount);++i){
            const auto& c=w.changes[i];
            inputs.add(c.id,clamp(c.begin,0.f,1.f));
            for(int j=0;j<std::min(14,c.count);++j){
                auto& k=c.knots[j];
                if(k.sample>0&&k.sample<n-1)inputs.add(c.id,clamp(k.value,0.f,1.f),k.sample);
            }
            if(n>1&&(c.count||c.begin!=c.end))inputs.add(c.id,clamp(c.end,0.f,1.f),n-1);
            if(!w.mode)toEditor.push(c.id,clamp(c.end,0.f,1.f));
        }
        d.inputParameterChanges=&inputs;d.outputParameterChanges=&outputs;
        if(processor->process(d)!=kResultOk)return false;
        for(int i=0;i<outputs.count;++i){
            const auto& q=outputs.list[i];
            if(q.count)toEditor.push(q.id,q.points[q.count-1].value);
        }
        for(int i=0;i<2;++i){
            auto ch=std::min(i,out.channels()-1);
            if(out.list[0].silenceFlags&(uint64(1)<<ch))std::fill_n(w.out[i],n,0.f);
            else std::copy_n(out.pointers[0][ch],n,w.out[i]);
        }
        return true;
    }
    void indexEditor(){
        editable.clear();
        if(!controller||!window)return;
        for(int i=0;i<clamp(w.numParameters,0,65536);++i){
            ParameterInfo info{};
            if(controller->getParameterInfo(i,info)!=kResultOk||
               (info.flags&ParameterInfo::kIsReadOnly)||!(info.flags&ParameterInfo::kCanAutomate))continue;
            auto& desc=editable[info.id];
            desc.index=i;desc.name=text(info.title);
            desc.previous=clamp(float(finite(controller->getParamNormalized(info.id))),0.f,1.f);
        }
    }
    void idle() override {
        if(controller)toEditor.drain([&](auto id,auto value){
            auto it=editable.find(id);
            if(it!=editable.end()&&it->second.held)return;
            quiet=true;
            controller->setParamNormalized(id,value);updateEditorValue(id,float(value));
            quiet=false;
        });
        auto flags=restart.exchange(0);
        if((flags&kLatencyChanged)||now()-lastDelayCheck>.1){refreshLatency();lastDelayCheck=now();}
        if(flags&(kMidiCCAssignmentChanged|kNoteExpressionChanged))refreshAssignments();
        if((flags&kParamTitlesChanged)&&controller){w.numParameters=clamp(controller->getParameterCount(),0,65536);indexEditor();}
#if defined(__linux__)
        for(size_t i=0;i<timers.size();++i) if(now()>=timers[i].next){
            timers[i].next=now()+timers[i].period;timers[i].handler->onTimer();
        }
        for(size_t i=0;i<watchers.size();++i){
            auto item=watchers[i];pollfd fd{item.fd,POLLIN,0};
            if(poll(&fd,1,0)>0&&(fd.revents&POLLIN))item.handler->onFDIsSet(item.fd);
        }
#endif
    }
    bool param(int i,Parameter& p) override{
        ParameterInfo info{};
        if(!controller||controller->getParameterInfo(i,info)!=kResultOk)return false;
        p.id=info.id;
        copy(p.name,text(info.title));
        auto v=controller->getParamNormalized(info.id);
        p.value=clamp(float(finite(v)),0.f,1.f);
        p.flags=(info.flags&ParameterInfo::kIsReadOnly)?1:0;
        String128 value{};
        auto repr=controller->getParamStringByValue(info.id,v,value)==kResultOk?text(value):fmt("%.3f",v);
        if(info.units[0])repr+=" "+text(info.units);
        copy(p.text,repr);
        return true;
    }
    bool set(int i,float v) override{
        ParameterInfo info{};
        if(!controller||controller->getParameterInfo(i,info)!=kResultOk||(info.flags&ParameterInfo::kIsReadOnly))return false;
        controller->setParamNormalized(info.id,v);updateEditorValue(info.id,v);toProcessor.push(info.id,v);return true;
    }
    bool editor(bool open) override{
        if(!open){
            if(view){
                if(attached)view->removed();
                attached=false;view->setFrame(nullptr);v3::release(view);
            }
            closeWindow();return true;
        }
        if(!controller)return false;
        view=controller->createView(ViewType::kEditor);
        if(!view){w.editor=0;return false;}
#ifdef _WIN32
        auto platform=kPlatformTypeHWND;
#elif __APPLE__
        auto platform=kPlatformTypeNSView;
#else
        auto platform=kPlatformTypeX11EmbedWindowID;
#endif
        ViewRect rect{0,0,760,500};
        view->getSize(&rect);view->setFrame(this);
        auto* parent=nativeWindow(rect.getWidth(),rect.getHeight());
        if(parent)indexEditor();
        if(!parent||view->attached(parent,platform)!=kResultOk){editor(false);w.editor=0;return false;}
        attached=true;
        if(view->getSize(&rect)==kResultOk)resizeView(view,&rect);
        show();return true;
    }
    bool save() override {
        flushParameterEdits();
        Stream s,c;
        auto ok=component->getState(&s)==kResultOk;
        if(controller)controller->getState(&c);
        if(!ok||s.bytes.empty()) {
            int n=w.numParameters;
            if(n<0||n>(maxState-8)/4)return false;
            uint32 marker=0xffffffff;
            std::memcpy(w.state,&marker,4);std::memcpy(w.state+4,&n,4);
            for(int i=0;i<n;++i){
                Parameter p{};param(i,p);std::memcpy(w.state+8+i*4,&p.value,4);
            }
            w.stateSize=8+n*4;return true;
        }
        if(s.bytes.size()+c.bytes.size()+4>maxState)return false;
        uint32 n=uint32(s.bytes.size());std::memcpy(w.state,&n,4);
        std::copy(s.bytes.begin(),s.bytes.end(),w.state+4);
        std::copy(c.bytes.begin(),c.bytes.end(),w.state+4+n);
        w.stateSize=int32(4+n+c.bytes.size());return true;
    }
    bool restore() override {
        if(w.stateSize<4)return false;
        toProcessor.drain([](auto,auto){});toEditor.drain([](auto,auto){});
        uint32 n{};std::memcpy(&n,w.state,4);
        if(n==0xffffffff){
            if(w.stateSize<8)return false;
            std::memcpy(&n,w.state+4,4);
            if(n!=unsigned(w.numParameters)||n>unsigned((w.stateSize-8)/4))return false;
            for(uint32 i=0;i<n;++i){
                float x{};std::memcpy(&x,w.state+8+i*4,4);
                set(int(i),clamp(finite(x),0.f,1.f));
            }
            return true;
        }
        if(n>unsigned(w.stateSize-4))return false;
        Stream s,c;
        s.bytes.assign(w.state+4,w.state+4+n);
        c.bytes.assign(w.state+4+n,w.state+w.stateSize);
        if(component->setState(&s)!=kResultOk)return false;
        if(controller) {
            s.cursor=0;controller->setComponentState(&s);
            if(!c.bytes.empty())controller->setState(&c);
        }
        refreshLatency();refreshAssignments();
        return true;
    }
    void shutdown() override {
        editor(false);deactivate();
        if(compPoint&&ctrlPoint){ctrlPoint->disconnect(compPoint);compPoint->disconnect(ctrlPoint);}
        v3::release(compPoint);v3::release(ctrlPoint);
        if(controller)controller->setComponentHandler(nullptr);
        if(controller&&separate)controller->terminate();
        v3::release(controller);v3::release(processor);
        if(component&&initialized)component->terminate();
        v3::release(component);v3::release(factory);
    }
};
}
namespace ml::plug {
std::unique_ptr<Effect> loadVst3(Module& m,Wire& wire){
    using GetFactory=Steinberg::IPluginFactory*(PLUGIN_API*)();
    auto entry=m.find<GetFactory>("GetPluginFactory");
    if(!entry)throw Error("VST3 entry point not found");
    auto fx=std::make_unique<v3::Modern>(wire);
    auto* f=entry();if(!f)throw Error("No VST3 factory");
    fx->init(f);return fx;
}
}
