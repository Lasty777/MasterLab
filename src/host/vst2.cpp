#include "effect.hpp"
#include "v2abi.hpp"

namespace ml::plug {
namespace {
using namespace v2;
class Legacy final : public Effect {
    static inline Legacy* current{};
    Unit* unit{};
    int32_t selected{};
    int rate{48000};
    bool active{},idleWanted{};
    Transport time{};
    vector<float> storage;
    std::array<float*,64> inputs{},outputs{};
    std::array<Note,maxEvents> messages{};
    Messages packet{};
    double lastIdle{};
    string directory;
    intptr dispatch(int op,int i=0,intptr v=0,void* ptr=nullptr,float f=0) {
        return unit->send(unit,op,i,v,ptr,f);
    }
    static intptr callback(Unit* fx,int32_t code,int32_t index,intptr value,void* ptr,float arg) {
        if(!current)return 0;
        auto& self=*current;
        auto& wire=self.w;
        switch(code) {
        case 0:self.nativeEdit(uint32_t(index),EditPhase::Value,arg);++wire.revision;return 1;
        case 1:return 2400;
        case 2:return self.selected;
        case 4:return index<2?0:1;
        case 6:return 1;
        case 7:return reinterpret_cast<intptr>(&self.time);
        case 8:return 1;
        case 13:if(fx)wire.latency=std::max(0,fx->latency);return 1;
        case 14:self.idleWanted=true;return 1;
        case 15:self.resize(index,int(value));return 1;
        case 16:return self.rate;
        case 17:return blockMax;
        case 23:return wire.mode?4:2;
        case 24:return 1;
        case 32:case 33:if(ptr)std::strcpy(static_cast<char*>(ptr),"MasterLab");return 1;
        case 34:return 20000;
        case 37:if(ptr) {
            string_view what=static_cast<char*>(ptr);
            for(auto s:{"sendVstEvents","sendVstMidiEvent","sendVstTimeInfo","sizeWindow","startStopProcess","shellCategory","supportShell","supplyIdle"})
                if(what==s)return 1;
        }return 0;
        case 38:return 1;
        case 41:return reinterpret_cast<intptr>(self.directory.data());
        case 42:++wire.revision;return 1;
        case 43:self.nativeEdit(uint32_t(index),EditPhase::Begin);return 1;
        case 44:self.nativeEdit(uint32_t(index),EditPhase::End);return 1;
        default:return 0;
        }
    }
    string text(int op,int i=0){
        char b[512]{};dispatch(op,i,0,b);b[511]=0;return b;
    }
    void deactivate() {
        if(active){dispatch(Stop);dispatch(Power,0,0);active=false;}
    }
public:
    explicit Legacy(Wire& w):Effect(w) {
        current=this;rate=w.rate;
        directory=utf8(path(str(w.location)).parent_path());
        if(w.uid[0]) selected=int32_t(std::strtoul(w.uid,nullptr,16));
        time.rate=rate;time.bpm=120;time.numerator=time.denominator=4;
    }
    void init(Entry entry){
        unit=entry(callback);
        if(!unit||unit->magic!=signature||!unit->send){unit=nullptr;throw Error("Invalid VST2 effect");}
        dispatch(Init);
        auto vendor=text(Vendor);
        if(w.probe && dispatch(Category)==10){
            while(w.classCount<maxClasses){
                char b[256]{};
                auto id=dispatch(NextShell,0,0,b);
                if(!id)break;
                auto& item=w.classes[w.classCount++];
                b[255]=0;copy(item.name,b);copy(item.vendor,vendor);copy(item.uid,fmt("%08x",unsigned(id)));
            }
            if(w.classCount)return;
        }
        auto& item=w.classes[0];
        auto name=text(Name);if(name.empty())name=text(Product);
        if(name.empty())name=utf8(path(str(w.location)).stem());
        copy(item.name,name);copy(item.vendor,vendor);
        copy(item.uid,fmt("%08x",unsigned(selected?selected:unit->id)));
        item.instrument=(unit->flags&256)||unit->inputs==0;
        w.classCount=1;
        w.editor=(unit->flags&1)!=0;w.numParameters=clamp(unit->parameters,0,65536);
        w.auxiliary=unit->inputs>=3;
        w.hasInput=unit->inputs>0;w.hasOutput=unit->outputs>0;
        if(!w.probe && (!unit->render&&!unit->legacy))throw Error("This VST2 has no 32-bit process callback");
    }
    bool prepare() override {
        deactivate();
        rate=w.rate;time.rate=rate;
        dispatch(Rate,0,0,nullptr,float(rate));dispatch(BlockSize,0,blockMax);
        if(unit->inputs>64||unit->outputs>64||unit->outputs<1||unit->inputs<0)return false;
        storage.assign(size_t((unit->inputs+unit->outputs+2)*blockMax),0);
        for(int i=0;i<unit->inputs;++i)inputs[i]=storage.data()+i*blockMax;
        for(int i=0;i<unit->outputs;++i)outputs[i]=storage.data()+(unit->inputs+i)*blockMax;
        dispatch(Power,0,1);dispatch(Start);active=true;
        w.latency=std::max(0,unit->latency);
        return true;
    }
    bool process() override {
        if(!active)return false;
        int n=w.samples;
        time.frame=double(w.frame);time.bpm=w.bpm;
        time.ppq=w.clock.position(w.frame,rate,w.bpm);
        auto& m=w.clock.meter;
        time.numerator=m.numerator;time.denominator=m.denominator;
        time.bar=w.clock.atBar(time.ppq);
        time.loopStart=w.clock.loopStart;time.loopEnd=w.clock.loopEnd;
        time.flags=2|512|1024|2048|8192;
        if(w.clock.recording)time.flags|=8;
        if(time.loopEnd>time.loopStart)time.flags|=4|4096;
        if(unit->inputs==1) {
            for(int i=0;i<n;++i) inputs[0][i]=.5f*(w.in[0][i]+w.in[1][i]);
        } else if(unit->inputs>1)for(int c=0;c<2;++c)std::copy_n(w.in[c],n,inputs[c]);
        if(unit->inputs>=3){
            for(int c=2;c<std::min(4,unit->inputs);++c){
                if(!w.hasSide)std::fill_n(inputs[c],n,0.f);
                else if(unit->inputs==3)for(int i=0;i<n;++i)inputs[c][i]=(w.side[0][i]+w.side[1][i])*.5f;
                else std::copy_n(w.side[c-2],n,inputs[c]);
            }
        }
        // VST2 has no sample-offset parameter queue. Split at actual control
        // changes inside this process, so one parent IPC call covers the block.
        int changes=unit->set?clamp(w.changeCount,0,maxEvents):0;
        int events=clamp(w.eventCount,0,maxEvents);
        for(int c=0;c<unit->outputs;++c)std::fill_n(outputs[c],n,0.f);
        auto render=unit->render?unit->render:unit->legacy;
        std::array<float*,64> in{},out{};
        for(int start=0;start<n;){
            int end=n;
            time.frame=double(w.frame+start);
            time.bpm=w.bpm+w.clock.slope*start/rate;
            time.ppq=w.clock.position(w.frame,rate,w.bpm,start);
            time.bar=w.clock.atBar(time.ppq);
            for(int j=0;j<changes;++j){
                const auto& change=w.changes[j];
                if(change.id>=unsigned(w.numParameters))continue;
                if(!start)unit->set(unit,int(change.id),clamp(change.begin,0.f,1.f));
                for(int k=0;k<std::min(change.count,14);++k){
                    auto& q=change.knots[k];
                    if(q.sample==start)unit->set(unit,int(change.id),clamp(q.value,0.f,1.f));
                    if(q.sample>start){end=std::min(end,q.sample);break;}
                }
            }
            packet.count=0;
            for(int i=0;i<events;++i){
                auto& src=w.events[i];
                if(src.sample<start||src.sample>=end)continue;
                auto& dst=messages[packet.count];dst={};
                dst.type=1;dst.size=sizeof(Note);dst.offset=src.sample-start;
                dst.bytes[0]=src.status;dst.bytes[1]=src.key;dst.bytes[2]=src.value;
                packet.entries[packet.count++]=&dst;
            }
            if(packet.count)dispatch(Midi,0,0,&packet);
            for(int c=0;c<unit->inputs;++c)in[c]=inputs[c]+start;
            for(int c=0;c<unit->outputs;++c)out[c]=outputs[c]+start;
            render(unit,in.data(),out.data(),end-start);
            start=end;
        }
        for(int c=0;c<2;++c)std::copy_n(outputs[std::min(c,unit->outputs-1)],n,w.out[c]);
        return true;
    }
    bool param(int i,Parameter& p) override {
        if(!unit->get)return false;
        p.id=unsigned(i);if(!unit->set)p.flags=1;
        auto name=text(ParamName,i);if(name.empty())name="Parameter "+std::to_string(i+1);
        copy(p.name,name);
        p.value=clamp(finite(unit->get(unit,i)),0.f,1.f);
        auto repr=text(ParamDisplay,i),label=text(ParamLabel,i);
        if(repr.empty())repr=fmt("%.3f",p.value);
        if(!label.empty())repr+=" "+label;
        copy(p.text,repr);
        return true;
    }
    bool set(int i,float v) override {if(!unit->set)return false;unit->set(unit,i,v);updateEditorValue(uint32_t(i),v);return true;}
    bool editor(bool open) override {
        if(!open){
            if(w.editorOpen)dispatch(CloseEditor);
            closeWindow();return true;
        }
        if(!w.editor)return false;
        Area* bounds=nullptr;
        dispatch(Rect,0,0,&bounds);
        auto native=nativeWindow(bounds?bounds->right-bounds->left:700,bounds?bounds->bottom-bounds->top:500);
        if(!native){closeWindow();return false;}
        editable.clear();
        if(unit->set&&unit->get)for(int i=0;i<clamp(w.numParameters,0,65536);++i){
            auto& desc=editable[uint32_t(i)];desc.index=i;
            desc.name=text(ParamName,i);
            desc.previous=clamp(finite(unit->get(unit,i)),0.f,1.f);
        }
        auto result=dispatch(OpenEditor,0,0,native);
        dispatch(Rect,0,0,&bounds);
        if(!bounds&&!result){dispatch(CloseEditor);closeWindow();return false;}
        if(bounds)resize(bounds->right-bounds->left,bounds->bottom-bounds->top);
        show();return true;
    }
    void idle() override {
        if(unit&&unit->latency!=w.latency){w.latency=std::max(0,unit->latency);++w.revision;}
        if((idleWanted||w.editorOpen)&&now()-lastIdle>=.016){
            lastIdle=now();
            if(w.editorOpen)dispatch(Idle);
            if(idleWanted)idleWanted=dispatch(53)!=0;
        }
    }
    bool save() override {
        bool single=w.command==Command::SaveProgram;
        w.index=unit->version;
        if(unit->flags&32){
            void* p=nullptr;auto n=dispatch(GetChunk,single?1:0,0,&p);
            if(n>=maxState)return false;
            if(n>0&&p) {
                w.state[0]=single?2:1;std::memcpy(w.state+1,p,size_t(n));w.stateSize=int(n+1);return true;
            }
        }
        if(!unit->get&&w.numParameters>0)return false;
        w.state[0]=0;
        auto program=int32_t(dispatch(CurrentProgram));
        std::memcpy(w.state+1,&program,4);
        for(int i=0;i<w.numParameters;++i) {
            float x=unit->get(unit,i);std::memcpy(w.state+5+i*4,&x,4);
        }
        w.stateSize=5+4*w.numParameters;return true;
    }
    bool restore() override {
        if((w.state[0]==1||w.state[0]==2)&&w.stateSize>1){
            if(!(unit->flags&32))return false;
            return dispatch(SetChunk,w.state[0]==2?1:0,w.stateSize-1,w.state+1)>=0;
        }
        if(w.state[0]||w.stateSize!=5+4*w.numParameters)return false;
        int32_t program=0;std::memcpy(&program,w.state+1,4);
        if(program>=0&&program<unit->programs)dispatch(Program,0,program);
        for(int i=0;i<w.numParameters;++i){
            float v=0;std::memcpy(&v,w.state+5+i*4,4);
            set(i,clamp(finite(v),0.f,1.f));
        }
        return true;
    }
    void shutdown() override {
        if(!unit)return;
        deactivate();dispatch(Close);unit=nullptr;current=nullptr;
    }
    ~Legacy() override {shutdown();}
};
}
std::unique_ptr<Effect> loadVst2(Module& m,Wire& w){
    auto entry=m.find<Entry>("VSTPluginMain");
    if(!entry)entry=m.find<Entry>("main");
    if(!entry)entry=m.find<Entry>("main_macho");
    if(!entry)throw Error("VST2 entry point not found");
    auto fx=std::make_unique<Legacy>(w);
    fx->init(entry);
    return fx;
}
}
