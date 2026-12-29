#include "motion.hpp"

namespace ml {
const char* modName(ModWave mode){
    static constexpr Text names[]={
        {"Синус","Sine"},{"Треугольник","Triangle"},{"Импульс","Pulse"},
        {"Подъём","Rise"},{"Спад","Fall"},{"Случайные шаги","Sample & hold"},
        {"Дрейф","Drift"},{"Своя кривая","Shaper"},{"По огибающей","Envelope follower"}
    };
    return names[clamp(int(mode),0,int(ModWave::Count)-1)].get();
}
Param modRange(int target,bool relative){
    static constexpr Param params[]={
        {{"Уровень","Volume"},-72,12,0,.1f,Unit::dB},
        {{"Панорама","Pan"},-1,1,0,.01f},
        {{"Ширина","Width"},0,2,1,.01f},
        {{"Посыл A","Send A"},0,1,0,.01f},
        {{"Посыл B","Send B"},0,1,0,.01f},
        {{"Посыл C","Send C"},0,1,0,.01f},
        {{"Посыл D","Send D"},0,1,0,.01f},
        {{"Посыл E","Send E"},0,1,0,.01f},
        {{"Посыл F","Send F"},0,1,0,.01f},
        {{"Посыл G","Send G"},0,1,0,.01f},
        {{"Посыл H","Send H"},0,1,0,.01f},
        {{"Посыл I","Send I"},0,1,0,.01f},
        {{"Посыл J","Send J"},0,1,0,.01f},
        {{"Посыл K","Send K"},0,1,0,.01f},
        {{"Посыл L","Send L"},0,1,0,.01f},
        {{"Макро","Macro"},0,100,50,.1f,Unit::Percent}
    };
    Param p=params[clamp(target,0,firstMacroTarget)];
    if(relative){p.max-=p.min;p.min=-p.max;p.initial=0;}
    return p;
}
void MotionLink::constrain(){
    target=clamp(target,0,motionTargets-1);
    auto p=modRange(target,relative);
    low=p.safe(low);high=p.safe(high);
}
void Modulator::constrain(){
    wave=ModWave(clamp(int(wave),0,int(ModWave::Count)-1));
    frequency=clamp(frequency,.01f,40.f);beats=clamp(beats,1.f/64,128.f);
    phase=clamp(phase,0.f,360.f);skew=clamp(skew,-98.f,98.f);
    smooth=clamp(smooth,0.f,2000.f);restart=clamp(restart,0.f,256.f);
    steps=std::round(clamp(steps,0.f,64.f));gain=clamp(gain,-36.f,48.f);
    attack=clamp(attack,0.f,2000.f);release=clamp(release,0.f,5000.f);
    highpass=clamp(highpass,0.f,18000.f);lowpass=clamp(lowpass,20.f,20000.f);
    floor=clamp(floor,-96.f,6.f);ceiling=clamp(ceiling,floor+1,12.f);
    detector=clamp(detector,0,5);
    if(wave==ModWave::Shape&&curve.points.empty())
        curve.points={{0,1},{.12,0,0.3f},{.48,.65f,-.5f},{.72,.38f},{1,1}};
    for(auto& l:links)l.constrain();
}
double Modulator::clock(double seconds,const Timebase& map)const{
    auto q=map.quarter(seconds);
    if(restart>0){
        double from=std::floor(q/restart)*restart;
        seconds-=map.seconds(from);q-=from;
    }
    return (sync?q/beats:seconds*frequency)+phase/360.;
}
static float randomStep(int64_t cycle,uint32_t seed){
    uint32_t x=uint32_t(cycle)*0x9e3779b9u+seed;
    x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;x^=x>>16;
    return float(x>>8)*(1.f/16777215);
}
float Modulator::sample(double cycles,LaneCursor* shape)const{
    double turn=std::floor(cycles);
    float t=float(cycles-turn);
    if(skew!=0){
        float pivot=.5f+.005f*skew;
        t=t<pivot?.5f*t/pivot:1.f-.5f*(1.f-t)/(1.f-pivot);
    }
    float y=0;
    switch(wave){
        case ModWave::Sine:y=.5f-.5f*std::cos(float(2*pi)*t);break;
        case ModWave::Triangle:y=1.f-std::abs(2.f*t-1.f);break;
        case ModWave::Pulse:y=t<.5f?1.f:0.f;break;
        case ModWave::Rise:y=t;break;
        case ModWave::Fall:y=1.f-t;break;
        case ModWave::Hold:y=randomStep(int64_t(turn),seed);break;
        case ModWave::Drift:y=std::lerp(randomStep(int64_t(turn),seed),randomStep(int64_t(turn)+1,seed),t*t*(3-2*t));break;
        case ModWave::Shape:y=shape&&*shape?shape->read(t):curve.rawAt(t);break;
        default:break;
    }
    return steps>=2?std::round(y*(steps-1))/(steps-1):y;
}
MotionLink* Modulator::link(int t){
    for(auto& l:links)if(l.target==t)return &l;
    return nullptr;
}
MotionLink& Modulator::connect(int t){
    if(t<0||t>=motionTargets)throw Error(tr("Неизвестная цель","Invalid destination"));
    if(auto* l=link(t))return *l;
    MotionLink dest{t};
    if(t==0){if(wave==ModWave::Follower){dest.low=0;dest.high=-9;}}
    else if(t==1){dest.low=-.65f;dest.high=.65f;}
    else if(t==2){dest.low=-.4f;dest.high=.4f;}
    else if(t<=4){dest.low=0;dest.high=.5f;}
    else{dest.low=0;dest.high=100;dest.relative=false;}
    return links.emplace_back(dest);
}
bool Macros::drives(int target)const{
    for(auto& mod:modulators)if(mod.enabled)
        for(auto& l:mod.links)if(l.enabled&&l.target==target)return true;
    return false;
}
void Macros::isolateMotion(bool rack,bool mixer,bool sends){
    for(auto& d:modulators)std::erase_if(d.links,[&](auto& l){
        return !(l.target>=firstMacroTarget?rack:l.target>=3?sends:mixer);
    });
    std::erase_if(modulators,[](auto& d){return d.links.empty();});
}
struct MotionEngine::Memory{
    vector<float> delay;
    int pos{},filled{};
    Frame low{},high{};
    float value{},detected{};
    explicit Memory(int count):delay(count){}
};
MotionEngine::MotionEngine(const Macros& data,int sr,int latency,const MotionEngine* old)
    :rate(sr),capacity(std::max(latency,0)+blockMax*2+1){
    if(old&&(old->capacity!=capacity||old->rate!=sr))old=nullptr;
    auto coeff=[sr](float ms){return ms<=0?1.f:-std::expm1(-1000.f/(ms*sr));};
    units.reserve(data.modulators.size());
    for(auto& d:data.modulators)if(d.enabled){
        auto& u=units.emplace_back();
        u.def=&d;
        if(old)for(auto& o:old->units)if(o.def->id==d.id&&o.def->wave==d.wave&&o.def->source==d.source){
            u.memory=o.memory;break;
        }
        if(!u.memory)u.memory=make_shared<Memory>(capacity);
        u.attack=coeff(d.attack);u.release=coeff(d.release);u.slew=coeff(d.smooth);
        u.hp=d.highpass>0?-std::expm1(-float(2*pi)*std::min(d.highpass/sr,.48f)):0;
        u.lp=d.lowpass<20000&&d.lowpass<sr*.49f?-std::expm1(-float(2*pi)*d.lowpass/sr):0;
        u.cursor.bind(&d.curve);
        following|=d.wave==ModWave::Follower;
        for(auto& l:d.links)if(l.enabled&&l.target>=0&&l.target<motionTargets){
            auto& target=targets[l.target];auto p=modRange(l.target);
            target.low=p.min;target.high=p.max;target.links.push_back({&u,&l});
        }
    }
}
void MotionEngine::reset(){
    for(auto& unit:units){
        auto& m=*unit.memory;
        m.value=m.detected=0;m.pos=m.filled=0;m.low=m.high={};
        unit.peak=0;unit.pending=false;
    }
}
void MotionEngine::Unit::emit(float v){
    auto& m=*memory;
    m.value=m.filled?m.value+(v-m.value)*slew:v;
    m.delay[m.pos]=m.value;
    peak=std::max(peak,m.value);
    int size=int(m.delay.size());
    if(++m.pos==size)m.pos=0;
    if(m.filled<size)++m.filled;
}
float MotionEngine::Unit::at(int64_t time)const{
    const auto& m=*memory;
    // Poly and pre-instrument MIDI are evaluated before audio exists.
    // In this case only, feedback uses a fixed 1024-sample delay, independent
    // of the driver's current callback length. A fresh seek clears the ring.
    auto age=next-1-time+(pending?blockMax:0);
    if(age<0||age>=m.filled)return 0;
    int i=m.pos-1-int(age);
    return m.delay[size_t(i<0?i+int(m.delay.size()):i)];
}
void MotionEngine::begin(int64_t at,int n,const Timebase& clock){
    frame=at;length=n;
    for(auto& unit:units){
        const auto& d=*unit.def;
        unit.peak=0;unit.next=at;unit.pending=d.wave==ModWave::Follower;
        if(unit.pending)continue;
        // Derive phase from the timeline instead of accumulating an oscillator
        // error. The same seek and random seed yield the same steps on export.
        double stride=d.speed(clock.bpm)/rate;
        for(int i=0;i<n;++i){
            auto phase=d.restart>0||(clock.tempoMap&&d.sync)?d.clock(double(at+i)/rate,clock):double(at+i)*stride+d.phase/360.;
            unit.emit(d.sample(phase,&unit.cursor));
        }
        unit.next+=n;
    }
}
void MotionEngine::listen(const Frame* self,int inputDelay,const Sources& sources){
    if(!following)return;
    for(auto& u:units)if(u.pending){
        auto& d=*u.def;
        auto& m=*u.memory;
        const Frame* input=self;
        if(d.source){
            input=nullptr;
            for(auto& [id,data]:sources)if(id==d.source){input=data;break;}
        }
        const float span=1.f/std::max(1.f,d.ceiling-d.floor);
        const float threshold=d.floor-d.gain;
        for(int i=0;i<length;++i){
            Frame x=input?input[i]:Frame{};
            if(!std::isfinite(x.l)||!std::isfinite(x.r))x={};
            if(u.hp){m.high+=(x-m.high)*u.hp;x=x-m.high;}
            if(u.lp){m.low+=(x-m.low)*u.lp;x=m.low;}
            float v=0;
            switch(d.detector){
                case 1:v=.5f*(x.l*x.l+x.r*x.r);break;
                case 2:v=std::abs(x.mid());break;
                case 3:v=std::abs(x.side());break;
                case 4:v=std::abs(x.l);break;
                case 5:v=std::abs(x.r);break;
                default:v=x.peak();break;
            }
            m.detected+=(v-m.detected)*(v>m.detected?u.attack:u.release);
            float db=toDb(d.detector==1?std::sqrt(std::max(0.f,m.detected)):m.detected);
            float y=clamp((db-threshold)*span,0.f,1.f);
            if(d.steps>=2)y=std::round(y*(d.steps-1))/(d.steps-1);
            u.emit(y);
        }
        u.next=frame+length-(d.source?0:inputDelay);
        u.pending=false;
    }
}
void MotionEngine::meters(MotionMeters& dest,int delay)const{
    for(auto& unit:units){
        if(dest.count>=int(dest.values.size()))break;
        dest.values[dest.count++]={unit.def->id,unit.at(frame+length-1-delay),unit.peak,0};
    }
}
}
