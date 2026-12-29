#include "host/v3notes.hpp"
using namespace ml::plug::v3;
static const TUID cid=INLINE_UID(0x54fba200,0x542a02fe,0x4608c717,0x32046460);
class View final:public IPlugView {
public:
    ML_LOCAL(IPlugView)
    tresult PLUGIN_API isPlatformTypeSupported(FIDString) override{return kResultTrue;}
    IComponentHandler* handler{};
    tresult PLUGIN_API attached(void* p,FIDString) override{
        if(!p)return kResultFalse;
        if(handler){
            handler->beginEdit(33);
            handler->performEdit(33,.625);
            handler->performEdit(33,.75);
            handler->endEdit(33);
        }
        return kResultTrue;
    }
    tresult PLUGIN_API removed() override{return kResultTrue;}
    tresult PLUGIN_API onWheel(float) override{return kNotImplemented;}
    tresult PLUGIN_API onKeyDown(char16,int16,int16) override{return kNotImplemented;}
    tresult PLUGIN_API onKeyUp(char16,int16,int16) override{return kNotImplemented;}
    tresult PLUGIN_API getSize(ViewRect* r) override{*r={0,0,360,180};return kResultTrue;}
    tresult PLUGIN_API onSize(ViewRect*) override{return kResultTrue;}
    tresult PLUGIN_API onFocus(TBool) override{return kResultTrue;}
    tresult PLUGIN_API setFrame(IPlugFrame*) override{return kResultTrue;}
    tresult PLUGIN_API canResize() override{return kResultFalse;}
    tresult PLUGIN_API checkSizeConstraint(ViewRect*) override{return kNotImplemented;}
};
class Gain final:public IComponent, public IAudioProcessor, public IEditController, public IMidiMapping,
        public INoteExpressionController,public INoteExpressionPhysicalUIMapping {
    View view;
    bool running{},held{};
    double gain{.5},display{.5};
public:
    tresult PLUGIN_API queryInterface(const TUID id,void** ret) override{
        if(same(id,IComponent_iid)||same(id,FUnknown_iid))*ret=static_cast<IComponent*>(this);
        else if(same(id,IAudioProcessor_iid))*ret=static_cast<IAudioProcessor*>(this);
        else if(same(id,IMidiMapping_iid))*ret=static_cast<IMidiMapping*>(this);
        else if(same(id,INoteExpressionController_iid))*ret=static_cast<INoteExpressionController*>(this);
        else if(same(id,INoteExpressionPhysicalUIMapping_iid))*ret=static_cast<INoteExpressionPhysicalUIMapping*>(this);
        else if(same(id,IEditController_iid))*ret=static_cast<IEditController*>(this);
        else{*ret=nullptr;return kNoInterface;}return kResultOk;
    }
    uint32 PLUGIN_API addRef() override{return 1;}
    uint32 PLUGIN_API release() override{return 1;}
    tresult PLUGIN_API initialize(FUnknown* c) override{
        auto host=query<IHostApplication>(c,IHostApplication_iid);
        if(!host)return kResultFalse;
        String128 name{};host->getName(name);host->release();return name[0]?kResultOk:kResultFalse;
    }
    tresult PLUGIN_API terminate() override{return kResultOk;}
    tresult PLUGIN_API getMidiControllerAssignment(int32 bus,int16 channel,CtrlNumber number,ParamID& id) override{
        if(bus||channel||!(number==7||number==kAfterTouch||number==kPitchBend))return kResultFalse;
        id=33;return kResultOk;
    }
    int32 PLUGIN_API getNoteExpressionCount(int32 bus,int16 channel) override{return !bus&&!channel?3:0;}
    tresult PLUGIN_API getNoteExpressionInfo(int32 bus,int16 channel,int32 index,NoteExpressionTypeInfo& info) override{
        if(bus||channel||index<0||index>=3)return kInvalidArgument;
        info.typeId=index==0?kTuningTypeID:index==1?kBrightnessTypeID:kCustomStart;
        return kResultOk;
    }
    tresult PLUGIN_API getPhysicalUIMapping(int32 bus,int16 channel,PhysicalUIMapList& list) override{
        if(bus||channel)return kResultFalse;
        for(uint32 i=0;i<list.count;++i)if(list.map[i].physicalUITypeID==kPUIPressure)list.map[i].noteExpressionTypeID=kCustomStart;
        return kResultOk;
    }
    tresult PLUGIN_API getNoteExpressionStringByValue(int32,int16,NoteExpressionTypeID,NoteExpressionValue,String128)override{return kNotImplemented;}
    tresult PLUGIN_API getNoteExpressionValueByString(int32,int16,NoteExpressionTypeID,const TChar*,NoteExpressionValue&)override{return kNotImplemented;}
    tresult PLUGIN_API getControllerClassId(TUID) override{return kResultFalse;}
    tresult PLUGIN_API setIoMode(IoMode) override{return kResultOk;}
    int32 PLUGIN_API getBusCount(MediaType t,BusDirection d) override{return t==kAudio?(d==kInput?2:1):(d==kInput?1:0);}
    tresult PLUGIN_API getBusInfo(MediaType t,BusDirection d,int32 bus,BusInfo& b) override{
        b.mediaType=t;b.direction=d;b.channelCount=2;b.busType=bus?kAux:kMain;b.flags=BusInfo::kDefaultActive;return kResultOk;
    }
    tresult PLUGIN_API getRoutingInfo(RoutingInfo&,RoutingInfo&) override{return kNotImplemented;}
    tresult PLUGIN_API activateBus(MediaType,BusDirection,int32,TBool) override{return kResultOk;}
    tresult PLUGIN_API setActive(TBool) override{return kResultOk;}
    tresult PLUGIN_API setState(IBStream* s) override{
        int32 n{};s->read(&gain,sizeof(gain),&n);display=gain;return n==8?kResultOk:kResultFalse;
    }
    tresult PLUGIN_API getState(IBStream* s) override{return s->write(&gain,8);}
    tresult PLUGIN_API setBusArrangements(SpeakerArrangement*,int32 ni,SpeakerArrangement*,int32 no) override{
        return ni==2&&no==1?kResultOk:kResultFalse;
    }
    tresult PLUGIN_API getBusArrangement(BusDirection,int32,SpeakerArrangement& a) override{a=SpeakerArr::kStereo;return kResultOk;}
    tresult PLUGIN_API canProcessSampleSize(int32 s) override{return s==kSample32?kResultOk:kResultFalse;}
    uint32 PLUGIN_API getLatencySamples() override{return 0;}
    tresult PLUGIN_API setupProcessing(ProcessSetup& s) override{return s.sampleRate>8000?kResultOk:kResultFalse;}
    tresult PLUGIN_API setProcessing(TBool b) override{running=b;return kResultOk;}
    tresult PLUGIN_API process(ProcessData& d) override{
        if(!running||!d.processContext||d.processContext->tempo<10)return kResultFalse;
        if(d.numSamples&&d.processContext->tempo==120.375){
            int32 a=-1,b=-1;
            int bits=0;bool valid=true;
            for(int j=0;j<d.inputEvents->getEventCount();++j){
                Event e{};valid&=d.inputEvents->getEvent(j,e)==kResultOk;
                if(e.type==Event::kNoteOnEvent){
                    valid&=e.noteOn.channel==0&&e.noteOn.pitch==69&&e.noteOn.noteId>=0;
                    if(e.sampleOffset==5)a=e.noteOn.noteId;
                    else if(e.sampleOffset==12)b=e.noteOn.noteId;
                    else valid=false;
                }else if(e.type==Event::kNoteExpressionValueEvent){
                    auto& v=e.noteExpressionValue;
                    valid&=v.noteId>=0&&(v.noteId==a||v.noteId==b);
                    if(e.sampleOffset==5&&v.noteId==a){
                        if(v.typeId==kTuningTypeID&&std::abs(v.value-.55)<.00001)bits|=1;
                        if(v.typeId==kBrightnessTypeID&&std::abs(v.value-.5)<.00001)bits|=2;
                        if(v.typeId==kCustomStart&&std::abs(v.value-96/127.)<.00001)bits|=4;
                    }
                    if(e.sampleOffset==55&&v.noteId==a&&v.typeId==kCustomStart&&v.value==1.)bits|=8;
                    if(e.sampleOffset==71&&v.noteId==b&&v.typeId==kTuningTypeID&&std::abs(v.value-.475)<.00001)bits|=16;
                }else if(e.type==Event::kNoteOffEvent){
                    if(e.noteOff.noteId==a&&e.sampleOffset==99&&std::abs(e.noteOff.velocity-72/127.)<.00001)bits|=32;
                    if(e.noteOff.noteId==b&&e.sampleOffset==111)bits|=64;
                }
            }
            d.outputs[0].channelBuffers32[0][0]=valid&&a!=b&&bits==127?.8125f:-bits;
            return kResultOk;
        }
        if(d.numSamples&&d.processContext->tempo==120.125){
            int next=0;Event event{};
            for(int i=0;i<d.numSamples;++i){
                while(next<d.inputEvents->getEventCount()&&d.inputEvents->getEvent(next,event)==kResultOk&&event.sampleOffset==i){
                    if(event.type==Event::kNoteOnEvent)held=true;
                    if(event.type==Event::kNoteOffEvent)held=false;
                    ++next;
                }
                for(int c=0;c<2;++c)d.outputs[0].channelBuffers32[c][i]=held?.125f:0;
            }
            return kResultOk;
        }
        if(d.numSamples&&d.processContext->tempo==180&&d.processContext->projectTimeSamples==44100*4){
            auto& ctx=*d.processContext;
            bool ok=ctx.timeSigNumerator==7&&ctx.timeSigDenominator==8&&ctx.barPositionMusic==6.&&ctx.projectTimeMusic==8.625;
            d.outputs[0].channelBuffers32[0][0]=ok?.9375f:0.f;return kResultOk;
        }
        if(d.numSamples&&d.processContext->tempo==119.875){
            auto& ctx=*d.processContext;
            bool ok=ctx.timeSigNumerator==7&&ctx.timeSigDenominator==8&&ctx.barPositionMusic==7.&&ctx.cycleStartMusic==3.5&&ctx.cycleEndMusic==14.;
            ok=ok&&(ctx.state&ProcessContext::kRecording)&&(ctx.state&ProcessContext::kCycleActive);
            d.outputs[0].channelBuffers32[0][0]=ok?.875f:0.f;return kResultOk;
        }
        if(d.inputParameterChanges->getParameterCount()){
            auto* p=d.inputParameterChanges->getParameterData(0);int32 offset=0;
            if(p->getParameterId()==33)p->getPoint(0,offset,gain);
        }
        if(gain==0)std::_Exit(37);
        bool hasNote=d.inputEvents->getEventCount()>0;
        auto* q=d.inputParameterChanges->getParameterCount()?d.inputParameterChanges->getParameterData(0):nullptr;
        int next=0;
        for(int i=0;i<d.numSamples;++i){
            if(q&&q->getParameterId()==33)while(next<q->getPointCount()){
                int32 offset{};ParamValue value{};q->getPoint(next,offset,value);
                if(offset>i)break;
                gain=value;++next;
            }
            for(int c=0;c<2;++c)d.outputs[0].channelBuffers32[c][i]=d.inputs[0].channelBuffers32[c][i]*float(gain)+d.inputs[1].channelBuffers32[c][i]+(hasNote?.125f:0.f);
        }
        return kResultOk;
    }
    uint32 PLUGIN_API getTailSamples() override{return 0;}
    tresult PLUGIN_API setComponentState(IBStream* s) override{return setState(s);}
    int32 PLUGIN_API getParameterCount() override{return 1;}
    tresult PLUGIN_API getParameterInfo(int32 i,ParameterInfo& p) override{
        p.id=33;p.flags=ParameterInfo::kCanAutomate;std::copy_n(u"Gain",5,p.title);return kResultOk;
    }
    tresult PLUGIN_API getParamStringByValue(ParamID,ParamValue,String128) override{return kNotImplemented;}
    tresult PLUGIN_API getParamValueByString(ParamID,TChar*,ParamValue&) override{return kNotImplemented;}
    ParamValue PLUGIN_API normalizedParamToPlain(ParamID,ParamValue v) override{return v;}
    ParamValue PLUGIN_API plainParamToNormalized(ParamID,ParamValue v) override{return v;}
    ParamValue PLUGIN_API getParamNormalized(ParamID) override{return display;}
    tresult PLUGIN_API setParamNormalized(ParamID id,ParamValue v) override{
        display=v;
        if(view.handler&&v==.375)view.handler->performEdit(id,v);
        return kResultOk;
    }
    tresult PLUGIN_API setComponentHandler(IComponentHandler* handler) override{view.handler=handler;return kResultOk;}
    IPlugView* PLUGIN_API createView(FIDString) override{return &view;}
};
struct Factory final:IPluginFactory {
    ML_LOCAL(IPluginFactory)
    tresult PLUGIN_API getFactoryInfo(PFactoryInfo* i) override{std::strcpy(i->vendor,"Lab");return kResultOk;}
    int32 PLUGIN_API countClasses() override{return 1;}
    tresult PLUGIN_API getClassInfo(int32 i,PClassInfo* c) override{
        *c=PClassInfo(cid,PClassInfo::kManyInstances,kVstAudioEffectClass,"Lab gain 3");return kResultOk;
    }
    tresult PLUGIN_API createInstance(FIDString id,FIDString what,void** obj) override{
        static Gain gain;
        if(!same(id,cid))return kResultFalse;
        return gain.queryInterface(what,obj);
    }
};
#ifdef _WIN32
#define EXPORT __declspec(dllexport)
#else
#define EXPORT __attribute__((visibility("default")))
#endif
extern "C" EXPORT IPluginFactory* PLUGIN_API GetPluginFactory(){static Factory f;return &f;}
