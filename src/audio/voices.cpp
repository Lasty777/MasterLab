#include "instruments.hpp"
#include "expression.hpp"

namespace ml {
namespace {
constexpr int gridBits=11,period=1<<gridBits,octaves=10;
constexpr float cycle=4294967296.f;
struct Waves {
    using Row=std::array<float,period+1>;
    std::array<std::array<Row,octaves>,8> bank{};
    Waves(){
        Row sine{};
        for(int i=0;i<period;++i)sine[i]=float(std::sin(2*pi*i/period));
        // Add harmonics once, outside the audio thread. Adjacent octave
        // tables share phases so a pitch sweep does not restart the cycle.
        for(int level=0;level<octaves;++level){
            for(auto& row:bank)if(level)row[level]=row[level-1];
            for(int h=(level?1+(1<<(level-1)):1);h<=1<<level;++h){
                float scale=1.f/h;
                float harmonic[]={
                    h==1?1.f:0.f,
                    h%2?(h%4==1?1.f:-1.f)*scale*scale*.812f:0.f,
                    -.57f*scale,
                    h%2?1.06f*scale:0.f,
                    float(std::sin(.22*pi*h)*.72)*scale,
                    h==1?.66f:h==2?.31f:h==3?.17f:h==4?.21f:h==6?.12f:h==8?.05f:0.f,
                    h<=19?(h%2?.5f:-.15f)*std::min(1.f,4.f*scale)*std::pow(.88f,float(h-1)):0.f,
                    h==1?.52f:h==3?.21f:h==5?.16f:h==8?.19f:h==13?.08f:h==17?.045f:0.f};
                for(int w=0;w<8;++w)if(harmonic[w]){
                    auto& row=bank[w][level];
                    for(int i=0;i<period;++i)row[i]+=sine[(i*h)&(period-1)]*harmonic[w];
                }
            }
        }
        for(auto& rows:bank)for(auto& row:rows)row[period]=row[0];
    }
    static const Waves& get(){static const Waves w;return w;}
    static float read(const Row& r,uint32_t phase){
        constexpr int bits=32-gridBits;
        unsigned i=phase>>bits;
        float a=float(phase&((1u<<bits)-1))*(1.f/(1u<<bits));
        return r[i]+a*(r[i+1]-r[i]);
    }
    static int octave(float step){
        int harmonics=clamp(int(.476f/std::max(.000001f,step)),1,512);
        return int(std::bit_width(unsigned(harmonics)))-1;
    }
    float lookup(float shape,int band,uint32_t phase)const{
        int wave=int(shape);
        auto a=read(bank[wave][band],phase);
        float frac=shape-wave;
        if(!frac||wave==7)return a;
        return a+frac*(read(bank[wave+1][band],phase)-a);
    }
};
float randomSample(uint32_t& seed){
    seed=1664525u*seed+1013904223u;
    return (seed>>8)*(1.f/8388608.f)-1;
}
float softLimit(float x){
    x=clamp(x,-3.f,3.f);
    return x*(27+x*x)/(27+9*x*x);
}
struct Shape {
    float a,d,s,r;
    Shape(const float* p,int rate){
        a=1/std::max(1.f,p[0]*.001f*rate);s=p[2]*.01f;
        d=1-std::exp(-7.f/std::max(1.f,p[1]*.001f*rate));
        r=std::exp(-9.25f/std::max(1.f,p[3]*.001f*rate));
    }
};
struct Envelope {
    enum Phase {Attack,Decay,Release,Off} phase{Attack};
    float level{};
    void release(){if(phase!=Off)phase=Release;}
    float next(const Shape& x){
        if(phase==Attack){level+=x.a;if(level>=1){level=1;phase=Decay;}}
        else if(phase==Decay)level+=x.d*(x.s-level);
        else if(phase==Release){level*=x.r;if(level<.00008f){level=0;phase=Off;}}
        return level;
    }
};
struct Osc {
    uint32_t phaseA{},phaseB{},stepA{},stepB{};
    int tableA{},tableB{};
};
struct Voice {
    Osc oscillators[synth::maxUnison]{};
    uint32_t phaseSub{},stepSub{},noise{123};
    uint64_t serial{};
    int channel{},key{-1};
    bool down{},member{};
    mpe::Touch touch;
    float pitch{},velocity{},after{},shapeA{};
    float f1{},f2{},f3{},damp{};
    Frame c1{},c2{},out{};
    Envelope amp,env;
    void release(){amp.release();env.release();down=false;}
    bool playing()const{return key>=0;}
    void tune(float hz,float res,int sr) {
        float g=std::tan(float(pi)*clamp(hz/sr,.00001f,.448f));
        damp=1.f/res;
        f1=1.f/(1.f+g*(g+damp));f2=g*f1;f3=g*f2;
    }
    Frame filter(Frame x,int mode){
        if(mode==4)return x;
        Frame v3=x-c2;
        Frame v1=c1*f1+v3*f2;
        Frame v2=c2+c1*f2+v3*f3;
        c1=v1*2-c1;c2=v2*2-c2;
        if(mode==0)return v2;
        if(mode==1)return v1*damp;
        if(mode==2)return x-v2-v1*damp;
        return x-v1*damp;
    }
};
struct Expression:MidiExpression {
    float bend{};
};
}
float synth::wave(float shape,float phase,float hz,int sr){
    auto index=uint32_t(uint64_t((phase-std::floor(phase))*double(cycle)));
    return Waves::get().lookup(clamp(shape,0.f,7.f),Waves::octave(hz/sr),index);
}

struct Synth::State {
    int rate;
    const Waves& tables;
    Voice voice[synth::maxVoices];
    int active{};
    std::array<Expression,16> channels{};
    std::array<mpe::Touch,16> touches{};
    struct Key {uint64_t time;uint8_t velocity;int count;bool member;};
    std::array<std::array<Key,128>,16> held{};
    uint64_t order{};
    uint32_t lfoPhase{},lfoSeed{1903};
    float stepValue{},lastPitch{60};
    Frame fade{};
    int samplesToControl{};
    explicit State(int sr):rate(sr),tables(Waves::get()){}
    void reset(){
        for(auto& v:voice)v=Voice{};
        active=0;channels={};touches={};held={};order=0;lfoPhase=0;lfoSeed=1903;
        stepValue=0;lastPitch=60;fade={};samplesToControl=0;
    }
    void remove(int i){
        --active;voice[i]=voice[active];voice[active].key=-1;
    }
    void activate(int ch,int key,int vel,int mode,int max,bool legato=false){
        auto old=active&&mode?voice[0].pitch:lastPitch;
        int i=0;
        bool overlap=mode&&active&&voice[0].amp.phase!=Envelope::Release;
        if(active>=max){
            for(int k=1;k<active;++k){
                auto& a=voice[k];auto& b=voice[i];
                auto weight=[](const Voice& v){return v.amp.phase==Envelope::Release?0:v.down?2:1;};
                if(weight(a)<weight(b)||(weight(a)==weight(b)&&a.serial<b.serial))i=k;
            }
        }else i=active++;
        Voice& v=voice[i];
        if(!(overlap&&(mode==2||legato))){
            if(v.playing())fade+=v.out;
            v={};
            v.noise=uint32_t(0x9e3779b9u*(order+key*7u+ch+1u));
            for(int j=1;j<synth::maxUnison;++j){
                randomSample(v.noise);v.oscillators[j].phaseA=v.noise;
                randomSample(v.noise);v.oscillators[j].phaseB=v.noise;
            }
        }
        v.pitch=mode&&overlap?old:float(key);lastPitch=float(key);
        v.key=key;v.down=true;v.serial=order;v.channel=ch;v.after=0;v.velocity=vel/127.f;
        v.member=held[ch][key].member;
        v.touch=v.member?touches[ch]:mpe::Touch{};
    }
    void event(MidiEvent e,int mode,int maximum){
        int channel=e.status&15,status=e.status&240,key=e.key&127,value=e.value&127;
        auto& expr=channels[channel];
        auto& hold=held[channel];
        if(e.member()&&touches[channel].set(e)){
            for(int i=0;i<active;++i)if(voice[i].member&&voice[i].channel==channel&&voice[i].down)
                voice[i].touch=touches[channel];
            return;
        }
        if(status==144&&value){
            hold[key]={++order,uint8_t(value),hold[key].count+1,e.member()};
            activate(channel,key,value,mode,maximum);
        }else if(status==128||status==144){
            if(hold[key].count>1){
                --hold[key].count;
                if(mode)return;
            }else hold[key]={};
            int idx=-1;
            for(int j=0;j<active;++j){
                auto& v=voice[j];
                if(v.down&&v.key==key&&v.channel==channel&&(idx<0||v.serial<voice[idx].serial))idx=j;
            }
            if(idx>=0){
                if(mode){
                    uint64_t latest=0;int note=0,ch=0;
                    for(int k=0;k<16;++k)for(int p=0;p<128;++p)
                        if(held[k][p].time>latest){latest=held[k][p].time;note=p;ch=k;}
                    if(latest){activate(ch,note,held[ch][note].velocity,mode,maximum,true);return;}
                }
                voice[idx].down=false;
                if(!(voice[idx].member?channels[0].sustain:expr.sustain))voice[idx].release();
            }
        }else if(status==224)expr.bend=((value<<7)+key-8192)/8192.f;
        else if(status==208)expr.pressure=key/127.f;
        else if(status==160){
            for(int i=0;i<active;++i)if(voice[i].key==key&&voice[i].channel==channel)voice[i].after=value/127.f;
        }else if(status==176){
            if(key==121)expr={};
            else expr.set(key,value);
            if(key==120||key==123){
                hold={};
                if(!channel)for(auto& part:held)for(auto& h:part)if(h.member)h={};
            }
            for(int i=active-1;i>=0;--i)if(voice[i].channel==channel||(!channel&&voice[i].member)){
                if(key==120){remove(i);fade={};}
                else if(key==123||(!voice[i].down&&!expr.sustain))voice[i].release();
            }
        }
    }
};
Synth::Synth(int sr):state(std::make_unique<State>(sr)){}
Synth::~Synth()=default;
void Synth::reset(){state->reset();}
int Synth::voices()const{return state->active;}
}

namespace ml {
void Synth::play(const Slot& m,std::span<Frame> buffer,const MidiBuffer& notes,int offset,double tempo){
    using namespace synth;
    auto& s=*state;
    const auto& p=m.p;
    const int mode=clamp(int(p[Mode]),0,2);
    const int limit=mode?1:clamp(int(p[Voices]),1,maxVoices);
    const int voices=clamp(int(p[Unison]),1,maxUnison);
    while(s.active>limit){s.fade+=s.voice[s.active-1].out;s.remove(s.active-1);}
    const Shape amp(p.data()+Attack,s.rate),env(p.data()+EnvAttack,s.rate);
    constexpr int stride=16;
    float glide=1-std::exp(-float(stride)*5900/(s.rate*p[Glide]));
    int sync=clamp(int(p[Sync]),0,int(std::size(beats))-1);
    float hz=sync?float(tempo/60./beats[sync]):p[Rate];
    auto rate=uint32_t(clamp(hz/s.rate,0.f,.25f)*cycle);
    if(!s.active&&!notes.count&&s.fade.peak()==0){
        // Keep the modulation clock continuous even if an entire buffer is silent.
        uint64_t phase=s.lfoPhase+uint64_t(rate)*buffer.size();
        s.lfoPhase=uint32_t(phase);
        for(uint64_t j=phase>>32;j>0;--j)s.stepValue=randomSample(s.lfoSeed);
        return;
    }
    auto drift=std::exp(-4800.f/s.rate);
    float output=toGain(p[Level]);
    Frame pan{std::min(1.f,1-p[Pan]*.01f),std::min(1.f,1+p[Pan]*.01f)};
    const bool drive=p[Drive]>.01f;
    const float pre=toGain(p[Drive]);
    std::array<float,maxUnison> detune{};
    std::array<Frame,maxUnison> stereo{};
    const float a=std::exp2((p[PitchA]+p[FineA]*.01f)/12.f);
    const float b=std::exp2((p[PitchB]+p[FineB]*.01f)/12.f);
    float side=p[Spread]*.01f;
    float mixScale=1/std::sqrt(float(voices));
    for(int i=0;i<voices;++i){
        float x=voices==1?0.f:i*2.f/(voices-1)-1;
        stereo[i]={std::sqrt(1.f-x*side)*mixScale,std::sqrt(1.f+x*side)*mixScale};
        detune[i]=std::exp2(x*p[Detune]/1200.f);
    }
    const float gainA=p[LevelA]*.01f,gainB=p[LevelB]*.01f;
    const bool needB=gainB>0||p[PM]>0;
    int event=0;
    while(event<notes.count&&notes.events[event].sample<offset)++event;
    for(int sample=0;sample<int(buffer.size());++sample){
        while(event<notes.count&&notes.events[event].sample<=sample+offset){
            s.event(notes.events[event++],mode,limit);s.samplesToControl=0;
        }
        float phase=s.lfoPhase/cycle;
        float lfo=0;
        switch(int(p[Lfo])){
            case 1:lfo=1-4*std::abs(phase-.5f);break;
            case 2:lfo=phase*2-1;break;
            case 3:lfo=phase<.5f?1.f:-1.f;break;
            case 4:lfo=s.stepValue;break;
            default:lfo=Waves::read(s.tables.bank[0][0],s.lfoPhase);
        }
        s.lfoPhase+=rate;
        if(s.lfoPhase<rate)s.stepValue=randomSample(s.lfoSeed);
        Frame sum{};
        for(int i=s.active-1;i>=0;--i){
            auto& v=s.voice[i];
            auto& expr=s.channels[v.member?0:v.channel];
            float level=v.amp.next(amp);
            if(v.amp.phase==Envelope::Off){s.remove(i);continue;}
            float envelope=v.env.next(env);
            if(!s.samplesToControl){
                v.pitch+=glide*(v.key-v.pitch);
                auto pitch=v.pitch+v.touch.pitch+expr.bend*p[Bend]+lfo*(p[Vibrato]+expr.wheel*p[Wheel]);
                float step=(440.f/s.rate)*std::exp2((pitch-69)/12);
                v.stepSub=uint32_t(clamp(step*.5f,0.f,.47f)*cycle);
                for(int j=0;j<voices;++j){
                    auto& o=v.oscillators[j];
                    float base=step*detune[j];
                    float sa=clamp(base*a,0.f,.47f),sb=clamp(base*b,0.f,.47f);
                    o.stepA=uint32_t(sa*cycle);o.stepB=uint32_t(sb*cycle);
                    o.tableA=Waves::octave(sa+sb*(p[PM]*.009f));
                    o.tableB=Waves::octave(sb);
                }
                v.shapeA=clamp(p[ShapeA]+p[Motion]*.07f*lfo+v.touch.slide*2,0.f,7.f);
                if(int(p[synth::Filter])!=4){
                    auto mod=(pitch-60)*p[TrackAmount]*.01f+p[Sweep]*lfo+p[Depth]*envelope+
                        p[Pressure]*std::max({v.after,expr.pressure,v.touch.pressure})+v.touch.slide*24;
                    v.tune(p[Cutoff]*std::exp2(mod/12.f),p[Resonance],s.rate);
                }
            }
            Frame wavePair{};
            for(int j=0;j<voices;++j){
                auto& osc=v.oscillators[j];
                float mod=needB?s.tables.lookup(p[ShapeB],osc.tableB,osc.phaseB):0;
                uint32_t shift=uint32_t(int64_t(double(mod)*p[PM]*.008*cycle));
                float primary=s.tables.lookup(v.shapeA,osc.tableA,osc.phaseA+shift);
                wavePair+=stereo[j]*(primary*gainA+mod*gainB);
                osc.phaseA+=osc.stepA;osc.phaseB+=osc.stepB;
            }
            float sub=Waves::read(s.tables.bank[0][0],v.phaseSub)*p[Sub]*.01f;
            v.phaseSub+=v.stepSub;
            float noise=p[Noise]*.01f*randomSample(v.noise);
            wavePair+=Frame{sub+noise,sub+noise};
            if(drive)wavePair={softLimit(wavePair.l*pre),softLimit(wavePair.r*pre)};
            auto wet=v.filter(wavePair,int(p[synth::Filter]));
            v.out=wet*expr.balance*(level*(1-p[Velocity]*.01f*(1-v.velocity))*(1.f+.25f*v.touch.pressure));
            sum+=v.out;
        }
        sum+=s.fade;s.fade=s.fade*drift;
        if(s.fade.peak()<1e-8f)s.fade={};
        s.samplesToControl=(s.samplesToControl+1)%stride;
        sum=sum*pan*(output*(1-p[Tremolo]*.005f*(1-lfo)));
        buffer[sample]+=Frame{finite(sum.l),finite(sum.r)};
    }
}
}
