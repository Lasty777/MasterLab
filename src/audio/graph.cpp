#include "graph.hpp"
#include "workers.hpp"
#include "expression.hpp"
#include "clip_envelopes.hpp"
#include "midi_sender.hpp"
#include "time_shift.hpp"
#include "../note_index.hpp"
#include "instruments.hpp"
#include "sampler.hpp"
#include <map>
#if defined(__SSE2__) || defined(_M_X64)
#include <xmmintrin.h>
#endif

namespace ml {
void enableFloatMode(){
#if defined(__SSE2__) || defined(_M_X64)
    _mm_setcsr(_mm_getcsr() | (1u<<15) | (1u<<6));
#endif
}
void preparePlugins(Project& p,const Paths& paths,bool clone,bool offline) {
    p.eachBus([&](Bus& bus){
        if(bus.bypass)return;
        if(auto* t=p.track(bus.id);t&&t->frozen)return;
        if(offline)for(auto& m:bus.fx)if(m.enabled&&m.impulse&&m.impulse->missing())
            throw Error(utf8(m.impulse->file.filename())+tr(" — укажите файл импульса IR или выключите свёртку"," — relink the impulse file or bypass convolution"));
        for(auto& m:bus.fx)if(m.enabled&&m.type==Fx::Plugin){
            if(clone){
                if(!(m.detachedForRender&&m.state)&&(!m.plugin||!m.plugin->healthy()))throw Error(m.name()+tr(" — плагин недоступен. Отключите его перед экспортом."," is offline. Bypass it before export."));
                auto state=m.state?*m.state:m.plugin->save();
                m.plugin=plug::Bridge::create(paths.binary,m.info,p.rate,state);
                m.detachedForRender=false;
            }
            if(m.plugin&&!m.plugin->prepare(p.rate,offline))throw Error(m.name()+tr(" — не удалось запустить плагин"," could not start processing"));
        }
    });
}
namespace {
using Block=std::array<Frame,blockMax>;
struct SampleReader {
    shared_ptr<SincTable> sinc;
    double step{1};
    void configure(const shared_ptr<Source>& src,double speed,int rate) {
        if(!src)return;
        step=src->rate*speed/rate;
        if(std::abs(step-1)<1.e-10)return;
        static std::mutex guard;
        static std::map<double,std::weak_ptr<SincTable>> tables;
        std::lock_guard lock(guard);
        auto& table=tables[step];
        sinc=table.lock();
        if(!sinc){sinc=make_shared<SincTable>(step);table=sinc;}
        if(tables.size()>200)std::erase_if(tables,[](const auto& pair){return pair.second.expired();});
    }
    Frame at(const Source& src,double frame)const {
        return sinc?sinc->read(src,frame):src[int64_t(std::llround(frame))];
    }
};
struct Voice {
    int note{-1};
    double phase{};
    float amplitude{},envelope{};
    int age{};
    bool release{},pendingOff{};
    int member{};
    mpe::Touch touch;
    uint32_t seed{31};
};
class InstrumentPlayer {
    std::array<Voice,64> voices{};
    int used{};
    std::array<double,128> pitch{};
    MidiExpression ctrl;
    std::array<mpe::Touch,16> gestures{};
    double vibrato{};
    double bend{1};
    int rate{};
public:
    explicit InstrumentPlayer(int sr):rate(sr) {
        for(int i=0;i<128;++i)pitch[i]=440.*std::exp2((i-69)/12.);
    }
    void reset(){voices.fill({});used=0;bend=1;ctrl={};gestures={};vibrato=0;}
    void play(const MidiEvent& e) {
        int type=e.status&240;
        const int member=e.member()?e.status&15:0;
        if(member&&gestures[member].set(e)){
            for(int i=0;i<used;++i)if(voices[i].member==member&&!voices[i].release&&!voices[i].pendingOff)
                voices[i].touch=gestures[member];
            return;
        }
        if(type==144&&e.value>0){
            Voice* slot;
            if(used<int(voices.size()))slot=&voices[used++];
            else{
                slot=&voices.front();
                for(auto& v:voices)if(v.age>slot->age)slot=&v;
            }
            *slot={};slot->note=std::min<int>(127,e.key);slot->amplitude=.19f*float(e.value)/127;
            slot->member=member;
            if(member)slot->touch=gestures[member];
            slot->seed=uint32_t(239+e.key*2731);
        }else if(type==224){
            bend=std::exp2(((int(e.value)<<7)+e.key-8192)/(8192.*6.));
        }else if(type==176){
            ctrl.set(e.key,e.value);
            if(e.key==120)used=0;
            if(e.key==121)bend=1;
            for(int i=0;i<used;++i)if(e.key==123||(!ctrl.sustain&&voices[i].pendingOff))voices[i].release=true;
        }else if(type==208)ctrl.pressure=e.key/127.f;
        else if(type==128||type==144){
            for(int i=0;i<used;++i)if(voices[i].note==e.key&&voices[i].member==member){
                if(ctrl.sustain)voices[i].pendingOff=true;else voices[i].release=true;
            }
        }
    }
    void synth(const Track& tr,Frame* dst,int n,const MidiBuffer& notes) {
        const auto kind=tr.instrument;
        if(kind==Instrument::External)return;
        float attack=1.f/std::max(1.f,tr.attack*.001f*rate);
        float release=std::exp(-6.f/std::max(1.f,tr.release*.001f*rate));
        auto transpose=std::exp2(tr.tune/12.);
        if(!used&&!notes.count)return;
        int idx=0;
        for(int i=0;i<n;++i){
            while(idx<notes.count&&notes.events[idx].sample<=i)play(notes.events[idx++]);
            Frame out{};
            double pitchBend=transpose*bend;
            if(ctrl.wheel||ctrl.pressure){
                pitchBend*=1.+.024*std::max(ctrl.wheel,ctrl.pressure)*std::sin(vibrato);
                vibrato+=2*pi*5.2/rate;
                if(vibrato>2*pi)vibrato-=2*pi;
            }
            for(int vi=0;vi<used;++vi){
                auto& v=voices[vi];
                double hz=pitch[v.note]*pitchBend*v.touch.ratio;
                auto ph=v.phase;
                double time=double(v.age)/rate;
                if(v.release)v.envelope*=release;
                else v.envelope=std::min(1.f,v.envelope+attack);
                if(v.release&&v.envelope<.0001f){v=voices[--used];--vi;continue;}
                float a=0;
                switch(kind){
                case Instrument::Sine:a=float(std::sin(2*pi*ph));break;
                case Instrument::Triangle:a=float(1-4*std::abs(ph-.5));break;
                case Instrument::Saw:case Instrument::Square:{
                    double dt=std::min(.49,hz/rate);
                    auto blep=[&](double t){
                        if(t<dt){t/=dt;return 2*t-t*t-1;}
                        if(t>1-dt){t=(t-1)/dt;return t*t+2*t+1;}
                        return 0.;
                    };
                    a=kind==Instrument::Saw?float(2*ph-1-blep(ph)):float((ph<.5?1.:-1.)+blep(ph)-blep(ph<.5?ph+.5:ph-.5))*.65f;
                }break;
                case Instrument::Keys:
                    a=float((.83*std::sin(2*pi*ph)+.23*std::sin(4*pi*ph)*std::exp(-4*time)+
                             .09*std::sin(6*pi*ph)*std::exp(-9*time))*std::exp(-1.3*time));
                    break;
                case Instrument::Drums:{
                    v.seed^=v.seed<<13;v.seed^=v.seed>>17;v.seed^=v.seed<<5;
                    float noise=float(v.seed>>8)/8388608-1;
                    if(v.note==36||v.note==35){
                        hz=(50+115*std::exp(-time*38))*transpose;
                        a=float(std::sin(2*pi*ph)*std::exp(-10*time)*1.5);
                    }else if(v.note==38||v.note==40){
                        hz=185*transpose;
                        a=float((noise*.85+std::sin(2*pi*ph)*.45)*std::exp(-18*time));
                    }else if(v.note==39){
                        double hits=time<.048?std::fmod(time,.016):time-.048;
                        a=float(noise*(time<.048?.8:.59)*std::exp(-hits*(time<.048?140:24)));
                    }else if(v.note==45||v.note==47){
                        hz=(v.note==45?103:143)*transpose*(1+.44*std::exp(-time*38));
                        a=float((std::sin(2*pi*ph)+.23*noise*std::exp(-80*time))*std::exp(-12*time));
                    }else if(v.note==51){
                        hz=3780*transpose;
                        double tone=.35*std::sin(2*pi*ph)+.17*std::sin(2*pi*time*5874*transpose);
                        a=float((tone+noise*.32)*std::exp(-time*7.2));
                    }else a=float(noise*.75*std::exp(-(v.note==46?10:48)*time));
                    if(time>1)v.note=-1;
                }break;
                default:break;
                }
                if(v.member){
                    if(kind==Instrument::Drums)hz*=v.touch.ratio;
                    if(v.touch.slide!=0){
                        auto harmonic=float(std::sin(4*pi*ph));
                        a=std::lerp(a,harmonic,v.touch.slide*.35f);
                    }
                    a*=1.f+.35f*v.touch.pressure;
                    hz=std::min(hz,rate*.48);
                }
                v.phase+=hz/rate;v.phase-=std::floor(v.phase);++v.age;
                float y=a*v.amplitude*v.envelope;out+={y,y};
                if(v.note<0){v=voices[--used];--vi;}
            }
            dst[i]+=out*ctrl.balance;
        }
    }
};
shared_ptr<DelayLine> alignLine(int count,const shared_ptr<DelayLine>& old) {
    return old&&old->size()==count?old:make_shared<DelayLine>(count);
}
// Static fader edits are smoothed in the audio thread. Automation always
// wins on its own lane, including intentional hard cuts at a breakpoint.
struct FaderValues {
    float gain{},balance{},width{},cross{1},trim{1};
    bool operator==(const FaderValues&)const=default;
    FaderValues approach(const FaderValues& t,float k)const{
        return {std::lerp(gain,t.gain,k),std::lerp(balance,t.balance,k),std::lerp(width,t.width,k),std::lerp(cross,t.cross,k),std::lerp(trim,t.trim,k)};
    }
};
struct AuxValues {
    float amount{},balance{},pre{},open{1};
    bool operator==(const AuxValues&)const=default;
    AuxValues approach(const AuxValues& t,float k)const{
        return {std::lerp(amount,t.amount,k),std::lerp(balance,t.balance,k),std::lerp(pre,t.pre,k),std::lerp(open,t.open,k)};
    }
};
template<class T> struct Ramp {
    T value,target;
    int left{};
    void set(const T& v,int rate){
        if(target!=v){target=v;left=std::max(1,rate/200);}
    }
    void advance(){
        if(left){value=left==1?target:value.approach(target,1.f/left);--left;}
    }
};
using FaderState=Ramp<FaderValues>;
using AuxState=Ramp<AuxValues>;
struct AuxTap {
    Id bus{};
    int index{};
    bool assigned{},driven{};
    AuxValues levels;
    shared_ptr<AuxState> state;
    LaneCursor curve;
};
struct Strip {
    struct CueTap {
        DelayLine lag;
        float gain{};
        explicit CueTap(int n):lag(n){}
    };
    shared_ptr<CueTap> pfl;
    shared_ptr<TimeShift> offset;
    int stripLag()const{return fx.latency+(offset?offset->latency():0);}
    bool listen{};
    void preview(bool on,const Strip* prior,int total){
        listen=on;
        if(!on&&!(prior&&prior->listen))return;
        int n=std::max(0,total-inputLag-stripLag());
        pfl=prior&&prior->pfl&&prior->pfl->lag.size()==n?prior->pfl:make_shared<CueTap>(n);
        if(!prior)pfl->gain=on?1.f:0.f;
    }
    void audition(Frame* to,int n,int rate){
        if(!pfl)return;
        float step=(listen?1.f:-1.f)*200.f/rate;
        for(int i=0;i<n;++i){
            pfl->gain=clamp(pfl->gain+step,0.f,1.f);
            to[i]+=pfl->lag.tick(signal[i])*pfl->gain;
        }
    }
    std::unique_ptr<MotionEngine> motion;
    void prepareMotion(const Bus& b,int rate,int delay,const Strip* prev){
        if(!b.macros.modulators.empty())
            motion=std::make_unique<MotionEngine>(b.macros,rate,delay,prev?prev->motion.get():nullptr);
    }
    shared_ptr<FaderState> fader;
    FaderValues levels;
    std::array<LaneCursor,3> curves{};
    vector<AuxTap> taps;
    bool dynamic{};
    LaneCursor cross,trim;
    CrossLaw law{};
    void initLevels(const Bus& b,const Strip* prev,const Bus* ctl){
        levels={toGain(b.volume)*(b.invert?-1.f:1.f),b.pan,b.width,1,toGain(b.trim)};
        trim.bind(b.lane(Target::Trim));
        dynamic|=bool(trim);
        if(ctl&&b.crossGroup){
            law=ctl->crossLaw;
            levels.cross=crossGain(b.crossGroup,ctl->crossfade,law);
            cross.bind(ctl->lane(Target::Crossfade));
            dynamic|=bool(cross);
        }
        fader=prev&&prev->id==b.id?prev->fader:make_shared<FaderState>(FaderState{levels,levels});
        for(int i=0;i<3;++i){
            curves[i].bind(b.lane(Target(i)));
            dynamic|=bool(curves[i]);
        }
    }
    Id id{};
    Rack fx;
    shared_ptr<DelayLine> align,sendAlign,preAlign;
    int inputLag{},outputLag{},destination{-1};
    bool audible{},sends{},rackOK{true},routed{};
    float localPeak{};
    double rackTime{};
    double sourceTime{}; // audio thread only
    Block signal{};
    MidiBuffer notes;
    void init(const Bus& b,int rate,const Strip* prev,const Bus* ctl=nullptr) {
        id=b.id;initLevels(b,prev,ctl);fx.build(b,rate,prev?&prev->fx:nullptr,inputLag);
    }
    void compensate(int target,const Strip* prev,int finalLag=0){
        outputLag=target;
        if(prev&&(audible!=prev->audible||destination!=prev->destination))prev=nullptr;
        align=alignLine(target-inputLag-stripLag(),prev?prev->align:nullptr);
        if(sends&&target<finalLag){
            sendAlign=alignLine(finalLag-target,prev?prev->sendAlign:nullptr);
            preAlign=alignLine(finalLag-target,prev?prev->preAlign:nullptr);
        }
    }
    void clear(){
        fx.reset();
        if(motion)motion->reset();
        if(align)align->clear();
        if(sendAlign)sendAlign->clear();
        if(preAlign)preAlign->clear();
        if(offset)offset->clear();
        if(pfl){pfl->lag.clear();pfl->gain=listen?1.f:0.f;}
    }
};

struct TrackRuntime:Strip {
    struct Pattern {
        Slot slot;
        shared_ptr<Arpeggiator> process;
    };
    vector<Pattern> patterns;
    // The UI can publish several graph updates between two audio callbacks. The
    // audio worker alone writes heardRevision. An intermediate graph may be skipped.
    shared_ptr<uint64_t> heardRevision;
    uint64_t revision{};
    const Track* sourceTrack{};
    const Timebase* sequenceTempo{};
    bool armed{};
    Rack synth;
    shared_ptr<InstrumentPlayer> player;
    shared_ptr<Sampler> sampler;
    vector<SampleReader> clips;
    vector<shared_ptr<const NoteIndex>> indexed;
    shared_ptr<const mpe::Plan> expression;
    SampleReader frozen;
    vector<const Launch*> launches;
    bool audition{},sideSource{},maySkip{};
    RecordFeed* liveFeed{};
    int64_t iteration{};
    Block raw{};
    bool sameSequence(const TrackRuntime& prev)const{
        auto& a=*sourceTrack;auto& b=*prev.sourceTrack;
        if(a.instrument!=b.instrument||a.midiOut!=b.midiOut||a.midiChannel!=b.midiChannel||a.mpeMode!=b.mpeMode||armed!=prev.armed||
           audition!=prev.audition||bool(a.frozen)!=bool(b.frozen)||sequenceTempo->bpm!=prev.sequenceTempo->bpm||sequenceTempo->tempoMap!=prev.sequenceTempo->tempoMap)return false;
        if(patterns.size()!=prev.patterns.size())return false;
        for(size_t i=0;i<patterns.size();++i)if(patterns[i].slot.id!=prev.patterns[i].slot.id)return false;
        auto generator=[](const Track& t)->Id{
            for(auto& m:t.fx)if(m.enabled&&m.generator())return m.id;
            return 0;
        };
        if(generator(a)!=generator(b))return false;
        size_t j=0;
        for(auto& c:a.clips)if(c.midi){
            while(j<b.clips.size()&&!b.clips[j].midi)++j;
            if(j==b.clips.size())return false;
            auto& d=b.clips[j++];
            if(c.id!=d.id||c.muted!=d.muted||c.start!=d.start||c.duration!=d.duration||
               c.sessionOnly!=d.sessionOnly||c.envelopes!=d.envelopes||c.notes!=d.notes||c.controllers!=d.controllers)return false;
        }
        while(j<b.clips.size())if(b.clips[j++].midi)return false;
        return true;
    }
    void initTrack(Track& t,int sr,const TrackRuntime* prev,const Monitor& monitor,const Timebase& tempo,const Bus* ctl){
        if(t.frozen){id=t.id;initLevels(t,prev,ctl);frozen.configure(t.frozen,1,sr);}
        else init(t,sr,prev,ctl);
        if(t.trackDelay!=0){
            double samples=clamp(t.trackDelay,-250.,250.)*sr*.001;
            offset=prev&&prev->offset&&prev->offset->samples==samples?prev->offset:make_shared<TimeShift>(samples);
        }
        bool playNotes=!t.frozen&&(monitor.armed==t.id||std::any_of(t.clips.begin(),t.clips.end(),[](auto& c){return c.midi;}));
        clips.resize(t.clips.size());
        indexed.resize(t.clips.size());
        for(size_t i=0;i<t.clips.size();++i){
            if(t.clips[i].midi){
                const auto& notes=t.clips[i].notes;
                if(prev&&i<prev->indexed.size()&&prev->indexed[i]&&prev->indexed[i]->source.shares(notes))
                    indexed[i]=prev->indexed[i];
                else indexed[i]=make_shared<const NoteIndex>(notes);
            }
            else clips[i].configure(t.clips[i].src,t.clips[i].speed,sr);
        }
        audition=monitor.audition;
        sourceTrack=&t;sequenceTempo=&tempo;armed=monitor.armed==t.id;
        if(playNotes&&!t.bypass)for(auto& m:t.fx)if(m.enabled&&m.type==Fx::Arp)patterns.push_back({m,{}});
        heardRevision=prev?prev->heardRevision:make_shared<uint64_t>(0);
        if(prev){
            revision=prev->revision;
            if(!sameSequence(*prev)){++revision;prev=nullptr;}
        }
        if(playNotes){
            if(prev)expression=prev->expression;
            else if(t.mpeMode||t.midiOut.mpe||std::any_of(indexed.begin(),indexed.end(),[](auto& index){return index&&index->expressive;})){
                auto plan=make_shared<mpe::Plan>();plan->build(t,tempo,true);expression=std::move(plan);
            }
            for(size_t i=0;i<patterns.size();++i)patterns[i].process=prev?prev->patterns[i].process:make_shared<Arpeggiator>(sr);
            if(t.midiOut.enabled()&&t.midiOut.hardwareOnly){
                // Only the external device plays these notes. Audio clips,
                // track effects and monitored input remain on the local strip.
            }else if(std::any_of(t.fx.begin(),t.fx.end(),[](auto& m){return m.type==Fx::Poly&&m.enabled;}))
                synth.build(t,sr,prev?&prev->synth:nullptr,0,true);
            else if(t.instrument==Instrument::Sample||t.instrument==Instrument::Pads||t.instrument==Instrument::Multi)
                sampler=prev&&prev->sampler?prev->sampler:make_shared<Sampler>(sr);
            else if(t.instrument!=Instrument::External&&t.instrument!=Instrument::Poly)
                player=prev&&prev->player?prev->player:make_shared<InstrumentPlayer>(sr);
        }
        for(auto& l:monitor.session)if(l.track==id)launches.push_back(&l);
    }
    void source(const Track& t,int rate,int64_t at,int n,const Timebase& timing,const MidiBuffer* keyboard,bool seek,ScopeBlock* scope);
};
void TrackRuntime::source(const Track& t,int rate,int64_t at,int n,const Timebase& timing,const MidiBuffer* kb,bool seek,ScopeBlock* scope) {
    std::fill_n(signal.data(),n,Frame{});notes.count=0;
    if(t.frozen){
        auto& media=*t.frozen;
        for(int i=0;i<n;++i)signal[i]=frozen.at(media,(at+i)*frozen.step);
        return;
    }
    if(*heardRevision!=revision){
        *heardRevision=revision;
        seek=true;
        if(t.instrument==Instrument::External)for(int ch=0;ch<16;++ch){
            notes.add(0,uint8_t(176|ch),64,0);
            notes.add(0,uint8_t(176|ch),120,0);
        }
    }
    const auto contact=launches.empty()?std::numeric_limits<int64_t>::max():frames(launches.front()->start,rate);
    auto contribute=[&](const Clip& c,size_t idx,int64_t start,int64_t stop,int64_t cycle) {
        auto first=std::max(at,start),last=std::min(stop,at+n);
        if(first>=last||c.muted)return;
        if(c.midi){
            int channel=expression?0:std::max(0,t.midiChannel);
            appendControls(notes,c.controllers,start,stop,at,n,rate,timing,seek,channel);
            const double q0=timing.quarter(double(start)/rate);
            auto firstBeat=timing.quarter(double(first-1)/rate)-q0;
            auto lastBeat=timing.quarter(double(last+1)/rate)-q0;
            auto atBeat=[&](double beat){
                return timing.tempoMap?frames(timing.seconds(q0+beat),rate):start+frames(beat*60./timing.bpm,rate);
            };
            const auto length=c.envelopes?timing.spanBeats(c.start,c.duration):0.;
            indexed[idx]->visit(firstBeat,lastBeat,[&](const Note& raw){
                auto note=(c.envelopes||raw.deviation)?clipNote(c,raw,length,cycle+iteration,cycle*length):raw;
                if(!noteTriggered(note,cycle+iteration))return;
                auto on=atBeat(note.beat);
                auto off=std::min(stop-1,atBeat(note.beat+note.length));
                if(off<first||on>=last||off<=on)return;
                const auto velocity=uint8_t(clamp(int(std::round(note.velocity*toGain(c.gain))),1,127));
                if(expression&&patterns.empty()){
                    mpe::emit(notes,note,expression->channel(raw.id),velocity,on,off,at,n,rate,timing,seek);
                    return;
                }
                if(on>=first||(seek&&on<at&&off>at))
                    notes.add(int(std::max(on,first)-at),uint8_t(144|channel),uint8_t(note.key),velocity);
                if(off>=first&&off<last)notes.add(int(off-at),uint8_t(128|channel),uint8_t(note.key),note.release);
            });
        }else if(c.src) {
            auto& src=*c.src;
            const auto& reader=clips[idx];
            double base=c.sourceAt(0)*src.rate;
            double step=c.reverse?-reader.step:reader.step;
            float gain=toGain(c.gain);
            auto firstPos=base+step*(first-start);
            int64_t a=int64_t(std::llround(firstPos));
            if(c.envelopes&&c.envelopes->count(true)){
                ClipReader envelope(c,timing,cycle*timing.spanBeats(c.start,c.duration));
                auto read=[&](double t){return reader.at(src,base+t*rate*step);};
                for(auto i=first;i<last;++i){
                    double local=double(i-start)/rate;
                    signal[i-at]+=envelope.at(local,read)*(gain*c.envelope(local));
                }
            }else if(!reader.sinc && !c.reverse && !c.fadeIn && !c.fadeOut && a>=0 && a+(last-first)<=src.count) {
                auto* dst=signal.data()+(first-at);auto* p=src.samples+a;
                for(int64_t j=0;j<last-first;++j)dst[j]+=p[j]*gain;
            }else{
                for(auto i=first;i<last;++i){
                    double local=double(i-start)/rate;
                    signal[i-at]+=reader.at(src,base+(i-start)*step)*(gain*c.envelope(local));
                }
            }
        }
    };
    for(size_t i=0;i<t.clips.size();++i) {
        const auto& c=t.clips[i];
        if(audition)break;
        if(!c.sessionOnly && contact>at && c.start<double(at+n)/rate && c.end()>double(at)/rate)
            contribute(c,i,frames(c.start,rate),std::min(contact,frames(c.end(),rate)),0);
        for(auto* launch:launches)if(!launch->stop&&launch->clip==c.id) {
            auto from=frames(launch->start,rate);
            auto until=std::isfinite(launch->until)?frames(launch->until,rate):std::numeric_limits<int64_t>::max();
            if(from>=at+n||until<=at)continue;
            if(c.midi&&timing.tempoMap&&c.duration>0){
                const auto q0=timing.quarter(launch->start);
                auto step=std::max(timing.spanBeats(c.start,c.duration),6./rate);
                auto loop=std::max<int64_t>(0,int64_t(std::floor((timing.quarter(double(at)/rate)-q0)/step)));
                auto pos=[&](int64_t k){return frames(timing.seconds(q0+k*step),rate);};
                if(loop>0&&pos(loop)>at)--loop;
                for(auto start=pos(loop);start<at+n&&start<until;++loop){
                    auto next=std::max(start+1,pos(loop+1));
                    contribute(c,i,start,std::min(next,until),loop);
                    start=next;
                }
                continue;
            }
            auto length=std::max<int64_t>(1,frames(c.duration,rate));
            auto loop=std::max<int64_t>(0,(at-from)/length);
            for(auto start=from+loop*length;start<at+n&&start<until;start+=length,++loop)
                contribute(c,i,start,std::min(start+length,until),loop);
        }
    }
    notes.sort();
    if(kb&&kb->count){
        for(int i=0;i<kb->count;++i) {
            auto e=kb->events[i];
            if(e.member()&&!patterns.empty()){
                if((e.status&240)!=144&&(e.status&240)!=128)continue;
                e.flags=0;e.status&=240;
            }
            if(!e.member()&&t.midiChannel>=0)e.status=uint8_t((e.status&240)|clamp(t.midiChannel,0,15));
            notes.add(clamp(e.sample,0,n-1),e.status,e.key,e.value,e.flags);
        }
        // A quick tap can arrive entirely within one worker period. Live
        // messages at a common timestamp must preserve keyboard order.
        notes.sort(false);
    }
    for(auto& pattern:patterns){
        auto* profile=scope?scope->profile:nullptr;
        auto started=profile?now():0.;
        auto& m=pattern.slot;
        for(auto& map:t.macros.mappings)if(map.on&&map.slot==m.id&&map.arg>=0&&map.valid(m)){
            float base=t.macroAt(map.macro,double(at)/rate);
            m.p[map.arg]=map.at(m,motion?motion->value(firstMacroTarget+map.macro,base,at):base);
        }
        for(auto& l:t.lanes)if(l.slot==m.id&&l.target==Target::Parameter&&l.enabled&&!l.points.empty()&&l.param>=0&&l.param<arp::Count){
            auto& d=device(Fx::Arp).args[l.param];
            float value=l.rawAt(double(at)/rate);
            m.p[l.param]=d.safe(d.step>=1?std::round(value):value);
        }
        pattern.process->play(m,notes,at,n,timing);
        if(profile)profile->add(m.id,started,0);
    }
    if(!synth.nodes.empty()){
        BlockContext ctx{rate,at,timing.bpm,notes};ctx.scope=scope;ctx.motion=motion.get();ctx.timing=&timing;
        synth.process(t,{signal.data(),size_t(n)},ctx);
    }
    else if(sampler)sampler->render(t,signal.data(),n,notes);
    else if(player)player->synth(t,signal.data(),n,notes);
}
inline Frame pan(Frame s,float gain,float balance,float width) {
    if(width!=1){float mid=s.mid(),side=s.side()*width;s={mid+side,mid-side};}
    return {gain*s.l*std::min(1.f,1.f-balance),gain*s.r*std::min(1.f,1.f+balance)};
}
static float route(Strip& s,const Bus& b,int n,int64_t frame,int rate,Frame* direct=nullptr,Strip* returns=nullptr,bool dry=true) {
    float peak=0;
    auto& [volume,balance,width]=s.curves;
    for(auto& tap:s.taps)tap.state->set(tap.levels,rate);
    int extra=s.sendAlign?s.sendAlign->size():0;
    auto& state=*s.fader;
    state.set(s.levels,rate);
    for(int i=0;i<n;++i) {
        state.advance();
        auto [gain,panPos,wide,xf,trim]=state.value;
        if(s.dynamic){
            double t=double(frame+i)/rate;
            if(volume)gain=toGain(volume.read(t))*(b.invert?-1:1);
            if(balance)panPos=balance.read(t);
            if(width)wide=width.read(t);
            if(s.trim)trim=toGain(s.trim.read(t));
            if(s.cross)xf=crossGain(b.crossGroup,s.cross.read(t),s.law);
        }
        if(s.motion){
            auto& movement=*s.motion;
            int64_t at=frame+i;
            if(movement.drives(0)){
                float db=toDb(std::abs(gain));
                gain=toGain(movement.value(0,db,at))*(b.invert?-1.f:1.f);
            }
            panPos=movement.value(1,panPos,at);
            wide=movement.value(2,wide,at);
        }
        auto x=s.signal[i];
        if(s.align)x=s.align->tick(x);
        auto out=pan(x,gain*xf*trim,panPos,b.mono?0.f:wide);
        peak=std::max(peak,out.peak());
        s.signal[i]=out;
        if(direct&&dry)direct[i]+=out;
        // Pre-fader taps follow the insert chain. Both taps skip the rest
        // of a nested group path and arrive at each return on the same frame.
        if(s.sendAlign){out=s.sendAlign->tick(out);x=s.preAlign->tick(x);}
        for(auto& tap:s.taps){
            tap.state->advance();
            auto [amount,position,pre,open]=tap.state->value;
            if(open<=0)continue;
            if(tap.curve)amount=tap.curve.read(double(frame+i-extra)/rate);
            if(tap.driven&&s.motion)amount=s.motion->value(int(sendTarget(tap.index)),amount,frame+i-extra);
            if(amount<=0)continue;
            Frame source=pre==0?out:pre==1?x:out*(1-pre)+x*pre;
            returns[tap.index].signal[i]+=pan(source,amount*open,position,1);
        }
    }
    return peak;
}
}
struct MonitorMix {
    float master{},dry{},ref{},gain{},ll{1},lr{},rl{},rr{1};
    static MonitorMix target(const Monitor& monitor,const Project& p){
        MonitorMix mix;
        mix.gain=monitor.mute?0.f:toGain(monitor.gainDb-(monitor.dim?18:0));
        float match=monitor.match?toGain(monitor.matchDb):1;
        switch(monitor.mode){
        case Monitor::Mode::Master:mix.master=1;break;
        case Monitor::Mode::Bypass:mix.dry=match;break;
        case Monitor::Mode::Diff:mix.master=1;mix.dry=-match;break;
        case Monitor::Mode::Reference:if(p.ref().src)mix.ref=toGain(p.ref().gain);else mix.master=1;break;
        case Monitor::Mode::CodecDiff:mix.master=1;mix.ref=-toGain(p.ref().gain);break;
        }
        switch(monitor.channel){
        case Monitor::Channel::Mono:mix.ll=mix.lr=mix.rl=mix.rr=.5f;break;
        case Monitor::Channel::Side:mix.ll=mix.rl=.5f;mix.lr=mix.rr=-.5f;break;
        case Monitor::Channel::L:mix.rl=1;mix.rr=0;break;
        case Monitor::Channel::R:mix.ll=0;mix.lr=1;break;
        case Monitor::Channel::Swap:mix.ll=mix.rr=0;mix.rl=mix.lr=1;break;
        default:break;
        }
        return mix;
    }
    bool operator==(const MonitorMix&)const=default;
    void approach(const MonitorMix& to,float x){
        master+=(to.master-master)*x;dry+=(to.dry-dry)*x;ref+=(to.ref-ref)*x;gain+=(to.gain-gain)*x;
        ll+=(to.ll-ll)*x;lr+=(to.lr-lr)*x;rl+=(to.rl-rl)*x;rr+=(to.rr-rr)*x;
    }
};
struct ListenState {
    MonitorMix current,target;
    int left{};
    void advance(){
        if(left==1)current=target;
        else current.approach(target,1.f/left);
        --left;
    }
};
namespace {
struct DeviceAudition {
    struct Pair {Frame in,out;};
    vector<Pair> buffer;
    int position{},valid{},inputLag{},outputLag{},remaining{};
    float in{},out{},base{1},nextIn{},nextOut{},nextBase{1};
    Id source{};
    AuditionMode mode{};
    explicit DeviceAudition(int lag):buffer(lag+1){}
    void reset(){source=0;valid=remaining=position=0;mode={};in=out=nextIn=nextOut=0;base=nextBase=1;}
    bool begin(const ScopeBlock* scope,int rate,bool muted){
        if(!scope||!scope->source||!scope->gotIn||!scope->gotOut){
            if(source)reset();
            return false;
        }
        int pre=int(buffer.size())-1-scope->lagIn,post=int(buffer.size())-1-scope->lagOut;
        if(pre<0||post<0||pre>=int(buffer.size())||post>=int(buffer.size())){reset();return false;}
        if(scope->source!=source||inputLag!=pre||outputLag!=post){
            reset();source=scope->source;inputLag=pre;outputLag=post;
        }
        auto goal=muted?AuditionMode::Mix:scope->audition;
        if(goal!=mode){
            mode=goal;remaining=std::max(1,rate/200);
            nextIn=mode==AuditionMode::Input?1:mode==AuditionMode::Difference?-1:0;
            nextOut=mode==AuditionMode::Output||mode==AuditionMode::Difference?1:0;
            nextBase=mode==AuditionMode::Mix?1:0;
        }
        return true;
    }
    Frame tick(const ScopeBlock& s,int i,Frame mix){
        buffer[position]={s.before[i],s.after[i]};
        auto cursor=position;
        if(++position==int(buffer.size()))position=0;
        if(valid<std::max(inputLag,outputLag)){++valid;return mix;}
        if(remaining){
            in+=(nextIn-in)/remaining;out+=(nextOut-out)/remaining;base+=(nextBase-base)/remaining;
            if(!--remaining){in=nextIn;out=nextOut;base=nextBase;}
        }
        if(base==1&&in==0&&out==0)return mix;
        auto at=[&](int lag){int i=cursor-lag;return i<0?i+int(buffer.size()):i;};
        auto y=mix*base+buffer[at(inputLag)].in*in+buffer[at(outputLag)].out*out;
        return std::isfinite(y.l)&&std::isfinite(y.r)?y:Frame{};
    }
};
}
struct MixGraph::Impl {
    Project p;
    Monitor monitor;
    bool offline{},seek{true};
    int tracksLag{},returnsLag{},totalLag{};
    vector<TrackRuntime> tracks;
    struct alignas(64) Capture {
        WorkProfile timing;
        ScopeBlock trace;
        void begin(const ScopeBlock& scope,int64_t at,int lag){
            trace.source=scope.source;trace.other=scope.other;trace.postFader=scope.postFader;
            trace.audition=scope.audition;
            trace.profile=scope.profile?&timing:nullptr;
            if(trace.profile)timing.start(lag,scope.profile->budget);
            trace.begin(at,lag);
        }
    };
    vector<Capture> channels;
    vector<int> priority;
    shared_ptr<AudioWorkers> pool;
    bool automatic{};
    void schedule(const Impl*);
    vector<Strip> groups;
    vector<int> groupOrder;
    vector<std::pair<Id,const Frame*>> sources;
    vector<Strip> returns;
    Strip master;
    shared_ptr<DelayLine> dryBus,compare;
    SampleReader ref,previousReader;
    Reference previousRef;
    int swapLeft{},swapLength{};
    shared_ptr<ListenState> listen;
    shared_ptr<DeviceAudition> check;
    MonitorMix output;
    bool anySolo{},returnSolo{};
    std::array<bool,maxReturns> useReturn{};
    double end{};
    Impl(const Project&,const Monitor&,bool,const Impl*);
    void render(int64_t,int,AudioBlock&,const MidiBuffer*,ScopeBlock*);
};
MixGraph::Impl::Impl(const Project& project,const Monitor& m,bool b,const Impl* prev):p(project),monitor(m),offline(b){
    if(prev&&prev->p.rate!=p.rate)prev=nullptr;
    seek=prev==nullptr;
    end=p.duration();
    if(!offline&&end>0&&!p.loop)end+=clamp(m.tail,0.,30.);
    if(!offline&&end<=0&&monitor.mode==Monitor::Mode::Reference&&p.ref().src)
        end=std::max(.01,p.ref().length()-(p.ref().region()?0.:p.ref().offset));
    if(!offline&&m.recording.replaceTrack){
        const auto& r=m.recording;
        for(auto& t:p.tracks)if(t.id==r.replaceTrack||r.index(t.id)>=0)
            t.remove(r.start,r.end>r.start?r.end:86400.,p,false,false);
    }
    p.validateRouting();
    std::set<Id> sideSources;
    p.eachBus([&](Bus& bus){
        if(!bus.macros.mappings.empty())bus.applyMacros(0);
        for(auto& mod:bus.macros.modulators)if(mod.enabled&&mod.source&&mod.wave==ModWave::Follower)sideSources.insert(mod.source);
        for(auto& m:bus.fx)if(m.enabled&&m.sidechain)sideSources.insert(m.sidechain);
    });
    tracks.resize(p.tracks.size());
    groups.resize(p.groups.size());
    auto previous=[&](Id id)->const TrackRuntime*{
        if(prev)for(auto& t:prev->tracks)if(t.id==id)return &t;
        return nullptr;
    };
    auto oldGroup=[&](Id id)->const Strip*{
        if(prev)for(auto& g:prev->groups)if(g.id==id)return &g;
        return nullptr;
    };
    auto assign=[&](Strip& run,const Bus& b){
        anySolo|=b.solo;
        if(auto* g=p.group(b.output))run.destination=int(g-p.groups.data());
        const Strip* prior=p.track(b.id)?static_cast<const Strip*>(previous(b.id)):oldGroup(b.id);
        for(int k=0;k<int(p.returns.size());++k){
            const auto& send=b.sends[k];
            Id dest=p.returns[k].id;
            const AuxTap* old=nullptr;
            if(prior)for(auto& t:prior->taps)if(t.bus==dest){old=&t;break;}
            bool assigned=b.sendsTo(k);
            // Retain a retiring tap for its final fade, without ever inspecting
            // the audio thread's mutable ramp state on the publishing thread.
            if(!assigned&&(!old||!old->assigned))continue;
            auto& tap=run.taps.emplace_back();
            tap.index=k;tap.bus=dest;tap.assigned=assigned;
            tap.levels={send.amount,send.pan,send.pre?1.f:0.f,send.mute?0.f:1.f};
            tap.curve.bind(b.lane(sendTarget(k)));
            tap.driven=b.macros.drives(int(sendTarget(k)));
            auto initial=tap.levels;
            if(prior&&!old)initial.open=0;
            tap.state=old?old->state:make_shared<AuxState>(AuxState{initial,initial});
            useReturn[k]=true;
        }
        run.sends=!run.taps.empty();
    };
    auto arrival=[&](const Strip& run)->int&{
        return run.destination<0?tracksLag:groups[run.destination].inputLag;
    };
    for(int i=0;i<int(groups.size());++i){
        assign(groups[i],p.groups[i]);
        groupOrder.push_back(i);
    }
    // Process a child before its parent. All branches meeting at a bus must
    // have the same age, but a parallel send skips the downstream group racks.
    std::stable_sort(groupOrder.begin(),groupOrder.end(),[&](int a,int b){
        return p.groupDepth(p.groups[a].id)>p.groupDepth(p.groups[b].id);
    });
    for(size_t i=0;i<tracks.size();++i) {
        auto& t=p.tracks[i];auto& r=tracks[i];
        if(t.midiOut.enabled()&&t.midiOut.hardwareOnly)
            for(auto& slot:t.fx)if(slot.generator())slot.enabled=false;
        r.initTrack(t,p.rate,previous(t.id),monitor,p,&p.master);
        assign(r,t);
        arrival(r)=std::max(arrival(r),r.stripLag());
        r.sideSource=sideSources.contains(t.id);
        if(r.sideSource)sources.emplace_back(t.id,r.raw.data());
        // Keep muted instrument timelines ticking so pending note-offs, arp
        // and chases survive solo changes. Unused PCM can sleep entirely.
        r.liveFeed=offline?nullptr:monitor.recording.listen(t.id);
        r.maySkip=!r.sideSource&&!r.liveFeed&&t.id!=monitor.armed&&
            !std::any_of(t.clips.begin(),t.clips.end(),[](auto& c){return c.midi;});
    }
    for(int i:groupOrder){
        auto& b=p.groups[i];auto& g=groups[i];
        g.init(b,p.rate,oldGroup(b.id),&p.master);
        arrival(g)=std::max(arrival(g),g.inputLag+g.fx.latency);
    }
    for(size_t i=0;i<tracks.size();++i){
        auto& t=p.tracks[i];auto& run=tracks[i];
        bool muted=t.mute,solo=t.solo;
        for(int j=run.destination;j>=0;j=groups[j].destination){
            muted|=p.groups[j].mute;solo|=p.groups[j].solo;
        }
        run.audible=!muted&&(monitor.audition?t.id==monitor.armed:!anySolo||solo);
        if(t.midiOut.enabled())if(auto* old=previous(t.id);old&&old->audible!=run.audible)++run.revision;
        if(run.audible)for(int j=run.destination;j>=0;j=groups[j].destination)groups[j].audible=true;
        run.compensate(arrival(run),previous(t.id),tracksLag);
    }
    for(auto& g:groups)g.compensate(arrival(g),oldGroup(g.id),tracksLag);
    auto oldReturn=[&](size_t k)->const Strip*{
        if(prev)for(auto& s:prev->returns)if(s.id==p.returns[k].id)return &s;
        return nullptr;
    };
    returns.resize(p.returns.size());
    for(size_t i=0;i<returns.size();++i){
        returnSolo|=p.returns[i].solo;
        returns[i].inputLag=tracksLag;
        returns[i].init(p.returns[i],p.rate,oldReturn(i),&p.master);
        if(useReturn[i]&&!p.returns[i].mute)returnsLag=std::max(returnsLag,returns[i].fx.latency);
    }
    for(size_t i=0;i<returns.size();++i)if(useReturn[i]&&!p.returns[i].mute)
        returns[i].compensate(tracksLag+returnsLag,oldReturn(i));
    master.inputLag=tracksLag+returnsLag;
    master.init(p.master,p.rate,prev?&prev->master:nullptr);
    dryBus=alignLine(returnsLag,prev?prev->dryBus:nullptr);
    compare=alignLine(master.fx.latency,prev?prev->compare:nullptr);
    totalLag=tracksLag+returnsLag+master.fx.latency;
    if(!offline&&totalLag<=maxCompareLag){
        if(prev&&prev->totalLag==totalLag&&prev->check)check=prev->check;
        else check=make_shared<DeviceAudition>(totalLag);
    }
    // Do not allocate a modulator ring on an ordinary channel. A send
    // may travel further than the main branch (nested group latency).
    for(size_t i=0;i<tracks.size();++i)
        tracks[i].prepareMotion(p.tracks[i],p.rate,tracks[i].sends?tracksLag:tracks[i].outputLag,previous(tracks[i].id));
    for(size_t i=0;i<groups.size();++i)
        groups[i].prepareMotion(p.groups[i],p.rate,groups[i].sends?tracksLag:groups[i].outputLag,oldGroup(groups[i].id));
    for(size_t j=0;j<returns.size();++j)returns[j].prepareMotion(p.returns[j],p.rate,tracksLag+returnsLag,oldReturn(j));
    master.prepareMotion(p.master,p.rate,totalLag,prev?&prev->master:nullptr);
    if(!offline)for(auto& channel:tracks){
        bool on=std::find(m.pfl.begin(),m.pfl.end(),channel.id)!=m.pfl.end();
        channel.preview(on,previous(channel.id),totalLag);
    }
    ref.configure(p.ref().src,1.,p.rate);
    if(prev&&!offline&&prev->output.ref!=0){
        auto& old=prev->p.ref();auto& next=p.ref();
        if(old.src!=next.src||old.offset!=next.offset||old.start!=next.start||old.end!=next.end){
            previousRef=old;previousReader=prev->ref;
            swapLength=swapLeft=std::max(1,p.rate/200);
        }
    }
    schedule(prev);
    output=MonitorMix::target(monitor,p);
    listen=prev?prev->listen:make_shared<ListenState>(ListenState{output,output,0});
}
void MixGraph::Impl::schedule(const Impl* prior){
    int requested=monitor.threads<0?AudioWorkers::preference():monitor.threads;
    automatic=requested==0;
    if(tracks.size()<2||requested==1||(automatic&&monitor.audition))return;
    if(offline&&AudioWorkers::background())return; // the queue already schedules parallel jobs
    int limit=automatic?std::min(6,AudioWorkers::available()):std::min(requested,AudioWorkers::limit);
    if(limit<2)return;
    std::set<const plug::Bridge*> plugins;
    std::set<Id> ids;
    vector<int> weight(tracks.size());
    int total=0,heavy=0,active=0,largest=0;
    for(int i=0;i<int(tracks.size());++i){
        auto& run=tracks[i];auto& t=p.tracks[i];
        if(!ids.insert(t.id).second)return;
        // An imported or hand-built project may reference one instance in
        // multiple slots. Treat such a graph as serial, including MIDI sends.
        if(!t.frozen)for(auto& f:t.fx)if(f.plugin&&!plugins.insert(f.plugin.get()).second)return;
        int cost=0;
        if(run.audible||run.pfl){
            ++active;cost=1;
            if(!t.frozen){
                if(run.player||run.sampler)cost+=3;
                for(auto& c:run.clips)if(c.sinc){cost+=4;break;}
                if(!t.bypass)for(auto& m:t.fx)if(m.enabled){
                    switch(m.type){
                    case Fx::Spectral:case Fx::FourBand:case Fx::Poly:case Fx::Convolution:case Fx::Plugin:cost+=16;break;
                    case Fx::Eq:case Fx::Comp:case Fx::Dynamic:case Fx::Limiter:case Fx::Room:case Fx::Multiband:cost+=6;break;
                    default:cost+=2;break;
                    }
                    if(m.oversampling>1)cost+=4;
                }
            }
            if(run.motion)cost+=2;
            if(cost>3)++heavy;
            largest=std::max(largest,cost);
        }
        total+=cost;weight[i]=cost;
    }
    limit=std::min(limit,active);
    if(automatic){
        // Waking other cores costs more than summing a few dry tracks.
        // Count independent work *outside* the most expensive channel.
        if(total-largest<9||(heavy<2&&active<24))return;
        limit=std::min(limit,2+(total-largest)/24);
    }
    if(limit<2)return;
    priority.reserve(tracks.size());
    for(int i=0;i<int(tracks.size());++i)priority.push_back(i);
    std::stable_sort(priority.begin(),priority.end(),[&](int i,int j){return weight[i]>weight[j];});
    if(prior&&prior->pool&&prior->pool->size()==limit&&prior->offline==offline)pool=prior->pool;
    else pool=make_shared<AudioWorkers>(limit,offline);
    if(pool->size()>1)channels.resize(pool->size());
    else pool.reset();
}
void MixGraph::Impl::render(int64_t at,int n,AudioBlock& out,const MidiBuffer* keyboard,ScopeBlock* scope){
    auto* profile=scope?scope->profile:nullptr;
    const auto blockStart=profile?now():0.;
    if(scope)scope->begin(at,totalLag);
    if(profile)profile->start(totalLag,n*1000.f/p.rate);
    out.levels={};out.ok=true;
    const int sr=p.rate;
    double time=double(at)/sr;
    auto& recording=monitor.recording;
    BeatClock clock{p.signature};
    if(!offline&&!monitor.audition){
        clock.recording=recording.active&&time>=recording.start;
        if(recording.loop){
            clock.loopStart=p.quarter(recording.start);clock.loopEnd=p.quarter(recording.end);
        }else if(!recording.active&&monitor.session.empty()&&p.loop&&p.loopEnd>p.loopStart){
            clock.loopStart=p.quarter(p.loopStart);clock.loopEnd=p.quarter(p.loopEnd);
        }
    }
    auto context=[&](const Strip& run){
        return BlockContext{sr,at-run.inputLag,p.bpm,run.notes,offline,nullptr,{},nullptr,clock,0,scope,run.motion.get(),&p};
    };
    auto& levels=out.levels;
    if(!offline){
        std::fill_n(out.cue.data(),n,Frame{});
        std::fill_n(out.cueClick.data(),n,Frame{});
    }
    std::fill_n(master.signal.data(),n,Frame{});
    for(auto& r:returns)std::fill_n(r.signal.data(),n,Frame{});
    const bool multiple=pool&&(!automatic||n>=96);
    if(profile&&multiple)profile->workers=pool->size();
    auto active=[](const Strip& run){return run.audible||(run.pfl&&(run.listen||run.pfl->gain>0));};
    auto prepare=[&](size_t i,ScopeBlock* capture){
        auto& t=p.tracks[i];auto& run=tracks[i];
        auto started=profile?now():0.;
        if(run.maySkip&&!active(run)){
            run.sourceTime=0;
            return;
        }
        if(run.motion)run.motion->begin(at,n,p);
        run.source(t,sr,at,n,p,t.id==monitor.armed?keyboard:nullptr,seek,capture);
        if(run.liveFeed)run.liveFeed->pop({run.signal.data(),size_t(n)},true);
        if(run.sideSource)std::copy_n(run.signal.data(),n,run.raw.data());
        if(profile)run.sourceTime=now()-started;
    };
    // Read each recording feed on the owner thread. Freeze raw side inputs
    // before running any downstream effects, including self-sidechains.
    for(size_t i=0;i<tracks.size();++i)
        if(tracks[i].sideSource||tracks[i].liveFeed)prepare(i,scope);
    for(auto& g:groups)std::fill_n(g.signal.data(),n,Frame{});
    auto modulate=[&](Strip& run,bool timer,int delay){
        if(!run.motion)return;
        if(timer)run.motion->begin(at,n,p);
        run.motion->listen(run.signal.data(),run.inputLag,sources);
        if(!offline&&monitor.motionBus==run.id)run.motion->meters(levels.motion,delay);
    };
    auto processRack=[&](Strip& run,Bus& bus,bool frozen,bool group,ScopeBlock* capture){
        run.rackTime=0;run.rackOK=true;run.routed=false;
        if(!active(run))return;
        auto started=profile?now():0.;
        if(capture)capture->input(bus.id,{run.signal.data(),size_t(n)},at-run.inputLag);
        modulate(run,group,run.outputLag);
        if(!frozen){
            auto ctx=context(run);
            ctx.scope=capture;
            run.rackOK=run.fx.process(bus,{run.signal.data(),size_t(n)},ctx,&sources);
        }
        if(run.offset)for(int i=0;i<n;++i)run.signal[i]=run.offset->tick(run.signal[i]);
        if(capture&&!capture->postFader)capture->output(bus.id,{run.signal.data(),size_t(n)},at-run.inputLag-run.stripLag());
        // The channel's own buffer doubles as an accumulation source. Cue
        // and auxiliary paths need the original pre-fader samples.
        if(multiple&&!group&&!run.sends&&!run.pfl&&run.audible){
            run.localPeak=route(run,bus,n,at-run.outputLag,sr);
            run.routed=true;
        }
        if(profile)run.rackTime=now()-started;
    };
    auto accumulate=[&](Strip& run,const Bus& bus,bool frozen){
        auto started=profile?now():0.;
        const int index=levels.count++;
        levels.id[index]=bus.id;
        if(!run.rackOK)out.ok=false;
        if(active(run)){
            if(!frozen&&!offline)levels.add(run.fx);
            if(run.pfl)run.audition(out.cue.data(),n,sr);
            if(run.audible){
                auto* dest=run.destination<0?master.signal.data():groups[run.destination].signal.data();
                bool dry=!returnSolo||run.destination>=0;
                if(run.routed){
                    if(dry)for(int i=0;i<n;++i)dest[i]+=run.signal[i];
                    levels.gain[index]=run.localPeak;
                }else levels.gain[index]=route(run,bus,n,at-run.outputLag,sr,dest,returns.data(),dry);
                if(scope&&scope->postFader)scope->output(bus.id,{run.signal.data(),size_t(n)},at-run.outputLag);
            }
        }
        if(profile)profile->add(bus.id,started,run.stripLag(),run.sourceTime+run.rackTime);
    };
    auto processTrack=[&](size_t i,ScopeBlock* capture){
        auto& run=tracks[i];auto& t=p.tracks[i];
        if(!run.sideSource&&!run.liveFeed)prepare(i,capture);
        processRack(run,t,bool(t.frozen),false,capture);
    };
    if(multiple){
        if(scope)for(auto& part:channels)part.begin(*scope,at,totalLag);
        pool->run(int(priority.size()),[&](int job,int worker){
            processTrack(priority[job],scope?&channels[worker].trace:nullptr);
        });
        if(scope)for(auto& part:channels)scope->merge(part.trace,n);
    }else{
        for(size_t i=0;i<tracks.size();++i)processTrack(i,scope);
    }
    seek=false;
    // Keep every floating-point sum in arrangement order, regardless of
    // CPU topology, completion order, device latency or offline block size.
    for(size_t i=0;i<tracks.size();++i)accumulate(tracks[i],p.tracks[i],bool(p.tracks[i].frozen));
    for(int i:groupOrder){
        processRack(groups[i],p.groups[i],false,true,scope);
        accumulate(groups[i],p.groups[i],false);
    }
    if(returnsLag)for(int i=0;i<n;++i)master.signal[i]=dryBus->tick(master.signal[i]);
    for(size_t j=0;j<returns.size();++j) {
        auto& b=p.returns[j];auto& r=returns[j];
        levels.id[levels.count++]=b.id;
        if(!useReturn[j]||b.mute||(returnSolo&&!b.solo))continue;
        auto started=profile?now():0.;
        if(scope)scope->input(b.id,{r.signal.data(),size_t(n)},at-tracksLag);
        modulate(r,true,tracksLag+returnsLag);
        if(!r.fx.process(b,{r.signal.data(),size_t(n)},context(r),&sources))out.ok=false;
        if(scope)scope->output(b.id,{r.signal.data(),size_t(n)},at-tracksLag-r.fx.latency);
        if(!offline)levels.add(r.fx);
        levels.gain[levels.count-1]=route(r,b,n,at-tracksLag-returnsLag,sr,master.signal.data());
        if(profile)profile->add(b.id,started,r.fx.latency);
    }
    auto masterStart=profile?now():0.;
    for(int i=0;i<n;++i){
        out.before[i]=compare->tick(master.signal[i]);
        levels.input=std::max(levels.input,out.before[i].peak());
    }
    auto& b=p.master;
    if(scope)scope->input(b.id,{out.before.data(),size_t(n)},at-totalLag);
    modulate(master,true,totalLag);
    if(!master.fx.process(b,{master.signal.data(),size_t(n)},context(master),&sources))out.ok=false;
    route(master,b,n,at-totalLag,sr);
    if(!offline)levels.add(master.fx);
    if(profile)profile->add(b.id,masterStart,master.fx.latency);
    levels.reduction=master.fx.reduction();
    // Only the audio thread touches the ramp. New graphs carry the same
    // state, so changes to A/B, polarity and level don't cut mid-waveform.
    if(!offline&&listen->target!=output){
        listen->target=output;listen->left=std::max(sr/200,1);
    }
    auto beat=60.*sr/p.bpm*p.signature.unit();
    const auto& rec=monitor.recording;
    bool audition=check&&check->begin(scope,sr,b.mute||rec.active||monitor.mute);
    int64_t countEnd=frames(rec.start,sr),countStart=frames(rec.start-rec.lead,sr);
    for(int i=0;i<n;++i){
        Frame y=b.mute?Frame{}:master.signal[i];
        if(!std::isfinite(y.l)||!std::isfinite(y.r)){y={};out.ok=false;}
        y.l=clamp(y.l,-64.f,64.f);y.r=clamp(y.r,-64.f,64.f);
        out.master[i]=y;levels.left=std::max(levels.left,std::abs(y.l));levels.right=std::max(levels.right,std::abs(y.r));
        if(offline)continue;
        auto frame=at+i-totalLag;
        if(listen->left)listen->advance();
        const auto& mix=listen->current;
        const float volume=mix.gain;
        y=y*mix.master+out.before[i]*mix.dry;
        if(mix.ref!=0){
            auto referenceFrame=[&](const Reference& item,const SampleReader& reader)->Frame{
                if(!item.src||frame<0)return {};
                double pos=frame+item.offset*sr;
                float gain=1;
                if(item.region()){
                    auto period=(item.end-item.start)*sr;
                    pos-=std::floor(pos/period)*period;
                    gain=float(std::min(1.,std::min(pos,period-pos)/(sr*.002)));
                    pos+=item.start*sr;
                }
                return reader.at(*item.src,pos*reader.step)*gain;
            };
            auto sample=referenceFrame(p.ref(),ref);
            if(swapLeft>0){
                float oldMix=float(swapLeft--)/swapLength;
                sample=sample*(1-oldMix)+referenceFrame(previousRef,previousReader)*oldMix;
            }
            y+=sample*mix.ref;
        }
        if(audition)y=check->tick(*scope,i,y);
        y={y.l*mix.ll+y.r*mix.lr,y.l*mix.rl+y.r*mix.rr};
        bool counting=frame<countEnd&&frame>=countStart;
        if(counting||(monitor.metronome&&frame>=0)){
            int64_t relative=counting?frame-countStart:frame;
            auto k=int64_t(std::floor(relative/beat));
            double t=(relative-k*beat)/sr;
            bool strong=k%p.signature.numerator==0;
            if(p.tempoMap){
                if(counting){
                    auto sig=p.meterAt(rec.start);
                    double countBeat=60.*sr/p.tempoAt(rec.start)*sig.unit();
                    k=int64_t(std::floor(relative/countBeat));
                    t=(relative-k*countBeat)/sr;strong=k%sig.numerator==0;
                }else{
                    // Half a sample rounds the click to the nearest frame.
                    double q=p.quarter((frame+.5)/sr);
                    auto bar=p.barAt(q);auto pulse=bar.pulse(q);
                    t=(frame-frames(p.seconds(bar.start+pulse*bar.meter.unit()),sr))/double(sr);
                    strong=pulse==0;
                }
            }
            if(t>=0&&t<.035) {
                float click=float(.16*std::sin(2*pi*(strong?1420:960)*t)*std::exp(-145*t));
                if(monitor.privateClick)out.cueClick[i]={click,click};
                else y+={click,click};
            }
        }
        out.listen[i]={clamp(y.l*volume,-1.f,1.f),clamp(y.r*volume,-1.f,1.f)};
    }
    if(profile)profile->elapsed=float((now()-blockStart)*1000);
}
MixGraph::MixGraph(const Project& doc,const Monitor& m,bool b,const MixGraph* prev):
    p(std::make_unique<Impl>(doc,m,b,prev?prev->p.get():nullptr)){}
MixGraph::~MixGraph()=default;
int MixGraph::rate()const{return p->p.rate;}
int MixGraph::concurrency()const{return p->pool?p->pool->size():1;}
int MixGraph::latency()const{return p->totalLag;}
vector<MixGraph::ChannelOutput> MixGraph::outputs()const{
    if(!p->offline)throw Error(tr("Анализ каналов доступен при отдельном просчёте","Channel analysis requires an offline graph"));
    vector<ChannelOutput> ports;
    auto add=[&](const Strip& run,bool active){
        ports.push_back({run.id,run.outputLag,active?run.signal.data():nullptr});
    };
    for(auto& run:p->tracks)add(run,run.audible);
    for(auto& run:p->groups)add(run,run.audible);
    for(size_t i=0;i<p->returns.size();++i){
        auto& b=p->p.returns[i];
        add(p->returns[i],p->useReturn[i]&&!b.mute&&(!p->returnSolo||b.solo));
    }
    return ports;
}
double MixGraph::duration()const{return p->end;}
double MixGraph::beat()const{return p->p.beat();}
const Monitor& MixGraph::monitor()const{return p->monitor;}
void MixGraph::routeMidi(MidiWires& wires,int64_t at,int n)const{
    wires={};wires.at=at;wires.size=n;wires.rate=rate();wires.beat=beat();
    if(p->p.tempoMap)wires.timing=&p->p;
    if(p->offline||!p->monitor.hardware)return;
    wires.sync=!p->monitor.audition;
    for(size_t i=0;i<p->tracks.size();++i){
        auto& run=p->tracks[i];
        auto& t=p->p.tracks[i];auto& dest=t.midiOut;
        if(!dest.enabled()||!run.audible||t.frozen)continue;
        auto& channel=wires.outputs[dest.port][dest.channel];
        if(!channel.track)channel={t.id,run.revision,&run.notes,dest.transpose,dest.mpe};
    }
}
const MotionEngine& MixGraph::motionAt(Id channel,int& inputDelay)const{
    const Strip* strip=nullptr;
    auto find=[&](auto& group){for(auto& t:group)if(t.id==channel&&t.audible)strip=&t;};
    find(p->tracks);find(p->groups);
    if(p->master.id==channel&&!p->p.master.mute)strip=&p->master;
    for(size_t i=0;i<p->returns.size();++i)if(p->returns[i].id==channel&&p->useReturn[i]&&!p->p.returns[i].mute)strip=&p->returns[i];
    if(!p->offline||!strip||!strip->motion)throw Error(tr("Сначала включите канал в миксе","Enable this channel in the mix first"));
    inputDelay=strip->inputLag;
    return *strip->motion;
}
void MixGraph::reset(){
    *p->listen={p->output,p->output,0};p->swapLeft=0;
    if(p->check)p->check->reset();
    for(auto& t:p->tracks){t.iteration=0;t.clear();if(t.player)t.player->reset();if(t.sampler)t.sampler->reset();t.synth.reset();for(auto& stage:t.patterns)stage.process->reset();}
    for(auto& g:p->groups)g.clear();
    for(auto& b:p->returns)b.clear();
    p->master.clear();p->compare->clear();p->dryBus->clear();p->seek=true;
}
void MixGraph::wrap(){
    // Re-trigger notes crossing a loop point. Preserve delay and limiter history:
    // the preceding audio is still travelling through the compensated signal path.
    for(auto& t:p->tracks){++t.iteration;if(t.player)t.player->reset();if(t.sampler)t.sampler->reset();t.synth.reset();for(auto& stage:t.patterns)stage.process->reset();}
    p->seek=true;
}
void MixGraph::render(int64_t at,int count,AudioBlock& out,const MidiBuffer* keyboard,ScopeBlock* scope) {
    if(count<=0||count>blockMax)throw Error(tr("Некорректный блок аудио","Invalid audio block"));
    p->render(at,count,out,keyboard,scope);
    if(scope){
        scope->output(p->p.master.id,{out.master.data(),size_t(count)},at-p->totalLag);
        scope->finish(count);
    }
}
}
