#include "limiting.hpp"
#include "quality.hpp"
#include "dsp.hpp"

namespace ml::limiting {
Device definition(){
    return {{"Лимитер","Limiter"},{"Двухступенчатое ограничение, True Peak и управление стереопарой","Two-stage limiting, true peak and stereo linking"},{
        {{"Вход","Input"},-24,36,0,.1f,Unit::dB},
        {{"Потолок","Ceiling"},-12,0,-1,.01f,Unit::dB},
        {{"Возврат","Release"},5,3000,90,.1f,Unit::Ms,true},
        {{"Упреждение","Lookahead"},1,15,4,.1f,Unit::Ms,true},
        {{"True Peak","True peak"},0,1,1,1},
        {{"Автовозврат","Auto release"},0,100,55,1,Unit::Percent},
        {{"Колено","Knee"},0,12,0,.1f,Unit::dB},
        {{"Удержание","Hold"},0,100,0,.1f,Unit::Ms},
        {{"Связь пиков","Peak link"},0,100,100,1,Unit::Percent},
        {{"Связь хвоста","Tail link"},0,100,100,1,Unit::Percent},
        {{"Каналы M/S","M/S mode"},0,1,0,1},
        {{"Мягкий срез","Soft clip"},0,100,0,1,Unit::Percent},
        {{"Тихие звуки","Lift"},0,12,0,.1f,Unit::dB},
        {{"Порог подъёма","Lift threshold"},-54,-6,-27,.1f,Unit::dB}
    }};
}
const char* name(int i){
    constexpr Text titles[]={{"Ровный мастер","Balanced master"},{"Плавный возврат","Gentle recovery"},
        {"Чёткие атаки","Quick transients"},{"Свободное стерео","Wide stereo"},{"Независимые L/R","Dual mono"},
        {"Центр и края","Mid and side"},{"Плотный голос","Voice density"},{"Ручной режим","Manual release"}};
    return titles[clamp(i,0,presets-1)].get();
}
void preset(Slot& m,int i){
    if(m.type!=Fx::Limiter)return;
    const auto& d=device(m.type);
    auto& p=m.p;
    // Drive and ceiling are the user's gain decision. Preserve them.
    for(size_t j=2;j<d.args.size();++j)p[j]=d.args[j].initial;
    m.oversampling=1;
    switch(i){
    case 0:p[Knee]=.5f;p[Hold]=2;p[Adaptive]=65;break;
    case 1:p[Release]=210;p[Ahead]=8;p[Knee]=2.5f;p[Hold]=5;p[Adaptive]=80;break;
    case 2:p[Release]=60;p[Ahead]=2.2f;p[PeakLink]=80;p[Adaptive]=85;p[Clip]=12;m.oversampling=4;break;
    case 3:p[PeakLink]=48;p[ReleaseLink]=90;p[Knee]=1.2f;p[Hold]=3;break;
    case 4:p[PeakLink]=p[ReleaseLink]=0;break;
    case 5:p[MidSide]=1;p[PeakLink]=30;p[ReleaseLink]=75;p[Knee]=1.4f;break;
    case 6:p[Release]=125;p[Hold]=12;p[Knee]=2.5f;p[Lift]=3;p[Threshold]=-30;p[Clip]=7;m.oversampling=2;break;
    case 7:p[Adaptive]=0;break;
    }
}
namespace {
int lookahead(const Slot& m,int rate){
    // At low rates a millisecond can be shorter than the interpolation
    // filter itself. Keep both stages alive even for an 8 kHz project.
    return std::max(48,int(std::lround(m.p[Ahead]*rate*.001)));
}
int safetyDelay(int n,int rate){
    // Share the requested lookahead, even if peak detection is automated.
    // The minimum leaves enough time to see the last interpolated phase.
    return clamp(n/3,InterSample::delay+4,std::max(InterSample::delay+4,rate/1100));
}
float pole(float ms,int rate){return 1.f-std::exp(-1000.f/(std::max(.01f,ms)*rate));}
float clean(float x){return std::isfinite(x)?clamp(x,-256.f,256.f):0.f;}
struct Gain {
    // Decreasing deque. The maximum over the entire lookahead window is
    // available with amortized constant work, regardless of the delay.
    struct Point {int64_t tick;float value;};
    vector<Point> peaks;
    vector<float> smooth;
    int delay{},head{},tail{},index{},hold{};
    int64_t tick{};
    float value{1};
    double sum{};
    explicit Gain(int n):peaks(n+3),smooth(std::max(1,n-InterSample::delay-2)),delay(n){reset();}
    void reset(){
        head=tail=index=hold=0;tick=0;value=1;sum=double(smooth.size());
        std::fill(smooth.begin(),smooth.end(),1.f);
    }
    float gain(float peak,float ceiling,float release,float knee,int sustain){
        const int cap=int(peaks.size());
        while(head!=tail&&peaks[head].tick<tick-delay)if(++head==cap)head=0;
        while(tail!=head){
            int prior=tail?tail-1:cap-1;
            if(peaks[prior].value>peak)break;
            tail=prior;
        }
        peaks[tail]={tick++,peak};if(++tail==cap)tail=0;
        float level=peaks[head].value;
        float wanted=std::min(1.f,ceiling/std::max(level,1.e-7f));
        if(knee>.01f&&level>ceiling*.24f){
            float d=toDb(level/ceiling);
            if(std::abs(d)<knee*.5f){
                auto u=d+knee*.5f;
                wanted=toGain(-u*u/(2*knee));
            }
        }
        if(wanted<=value){hold=sustain;value=wanted;}
        else if(hold>0)--hold;
        else value+=release*(wanted-value);
        sum+=double(value)-smooth[index];smooth[index]=value;
        if(++index==int(smooth.size()))index=0;
        return float(sum/smooth.size());
    }
};
Frame magnitude(Frame f){return {std::abs(f.l),std::abs(f.r)};}
Frame detect(InterSample& interp,Frame f,bool tp){
    auto v=magnitude(f);
    if(tp)for(auto sample:interp.phases(f)){
        v.l=std::max(v.l,std::abs(sample.l));v.r=std::max(v.r,std::abs(sample.r));
    }
    return v;
}
float limitShape(float x,float ceiling){
    // Linear to -2.5 dB below the ceiling, with a continuous first derivative.
    float a=std::abs(x)/ceiling;
    if(a<=.75f)return x;
    return std::copysign(ceiling*(.75f+.25f*std::tanh(4.f*(a-.75f))),x);
}
}
int latency(const Slot& m,int rate){
    return lookahead(m,rate)+RateMultiplier::latency(oversample(m));
}

struct Processor::State {
    int rate,os,lag,guard;
    Gain left,right,protection;
    DelayLine first,final,clipDry;
    InterSample interp,check,readout;
    std::unique_ptr<RateMultiplier> up;
    float density{},lift{1},drive{},current{},rms{},activityRise,activityFall,upRise,upFall,upTrack;
    int ramp{};
    bool cold{true},truePeak{},ms{},lastTrace{};
    State(const Slot& m,int sr):rate(sr),os(oversample(m)),lag(lookahead(m,sr)),guard(safetyDelay(lag,sr)),
        left(lag-guard),right(lag-guard),protection(guard),first(lag-guard),final(guard),clipDry(RateMultiplier::latency(os)),
        activityRise(pole(31,sr)),activityFall(pole(130,sr)),upRise(pole(95,sr)),upFall(pole(6,sr)),upTrack(pole(14,sr)){
        if(os!=1)up=std::make_unique<RateMultiplier>(os);
    }
    void reset(){
        left.reset();right.reset();protection.reset();
        first.clear();final.clear();clipDry.clear();
        interp.reset();check.reset();readout.reset();
        if(up)up->reset();
        cold=true;lastTrace=false;density=rms=0;lift=1;ramp=0;
    }
    void processInput(std::span<Frame> audio,const std::array<float,maxParams>& p,float ceiling,LimiterTrace& trace){
        float target=toGain(p[Input]);
        if(cold)current=drive=target;
        if(target!=drive){drive=target;ramp=std::max(1,rate/400);}
        for(auto& x:audio){
            if(ramp){current+=(drive-current)/ramp;if(!--ramp)current=drive;}
            x={clean(x.l),clean(x.r)};
            if(p[Lift]>.0001f||lift>1.00001f){
                float power=(x.l*x.l+x.r*x.r)*.5f;
                rms+=(power-rms)*upTrack;
                float level=3.01029996f*std::log2(std::max(1.e-16f,rms));
                // Leave the noise floor alone. Ease the gain back quickly
                // when a new transient arrives.
                float raised=p[Lift]*clamp((p[Threshold]-level)/21.f,0.f,1.f)*clamp((level+82.f)/19.f,0.f,1.f);
                auto desired=toGain(raised);
                lift+=(desired-lift)*(desired>lift?upRise:upFall);
                trace.lift=std::max(trace.lift,lift-1);
            }else {lift=1;rms=0;}
            x=x*(current*lift);
            trace.driven=std::max(trace.driven,x.peak());
        }
        float blend=p[Clip]*.01f;
        auto shape=[&](Frame x){
            if(!blend)return Frame{};
            Frame clipped{limitShape(x.l,ceiling),limitShape(x.r,ceiling)};
            auto diff=(clipped-x)*blend;
            if(x.peak()>.0001f)trace.clip=std::max(trace.clip,1-(x+diff).peak()/x.peak());
            return diff;
        };
        if(up){
            // Oversample the nonlinear residual only. With clipping off the
            // delayed signal is identical, including frequencies near Nyquist.
            std::array<Frame,blockMax> dry;
            for(size_t i=0;i<audio.size();++i)dry[i]=clipDry.tick(audio[i]);
            up->process(audio,shape);
            for(size_t i=0;i<audio.size();++i)audio[i]+=dry[i];
        }else if(blend)for(auto& x:audio)x+=shape(x);
    }
    float run(const Slot& m,std::span<Frame> data,ScopeBlock* scope){
        auto& p=m.p;
        bool report=scope&&scope->source==m.id;
        if(report&&!lastTrace)readout.reset();
        lastTrace=report;
        bool nextMs=p[MidSide]>.5f,tp=p[TruePeak]>.5f;
        if(ms!=nextMs||tp!=truePeak){
            interp.reset();check.reset();
            ms=nextMs;truePeak=tp;
        }
        float ceiling=toGain(p[Ceiling]),release=pole(p[Release],rate),adapt=p[Adaptive]*.01f;
        float fast=pole(std::max(5.f,p[Release]*.205f),rate),slow=pole(p[Release]*1.6f,rate);
        // A short recovery envelope can itself create new inter-sample
        // maxima. Leave a small envelope-dependent margin to account for it.
        float finalSpeed=pole(43,rate);
        float finalCeiling=tp?ceiling*toGain(-.004f-.044f*256.f/(guard*guard)):ceiling;
        int hold=int(std::lround(p[Hold]*.001f*rate));
        float attackLink=p[PeakLink]*.01f,tailLink=p[ReleaseLink]*.01f;
        LimiterTrace trace;
        processInput(data,p,ceiling,trace);
        cold=false;
        float minimum=1,minimumA=1,minimumB=1,safety=1;
        for(auto& x:data){
            auto v=ms?Frame{x.mid(),x.side()}:x;
            auto peaks=detect(interp,v,tp);
            // The release speeds up on isolated events and slows down during
            // repeated / sustained gain reduction. All coefficients are per
            // sample and stay independent of host block size.
            float speed=std::lerp(release,std::lerp(fast,slow,density),adapt);
            float a=left.gain(peaks.l,ceiling,speed,p[Knee],hold);
            float b=right.gain(peaks.r,ceiling,speed,p[Knee],hold);
            float atten=std::min(a,b);
            float busy=atten<.99999f?1.f:0.f;
            density+=(busy-density)*(busy?activityRise:activityFall);
            float weight=density*density*(3-2*density);
            auto link=std::lerp(attackLink,tailLink,weight);
            trace.link=link;
            a=std::lerp(a,atten,link);b=std::lerp(b,atten,link);
            auto delayed=first.tick(x);
            if(ms){
                float mid=delayed.mid()*a,side=delayed.side()*b;
                delayed={mid+side,mid-side};
            }else delayed=delayed*Frame{a,b};
            // Recheck L/R *after* gain movement and M/S decoding. Do not
            // change latency when true-peak detection is switched.
            float guardGain=1;
            if(guard){
                auto actual=detect(check,delayed,tp).peak();
                guardGain=protection.gain(actual,finalCeiling,finalSpeed,0,0);
                delayed=final.tick(delayed)*guardGain;
            }
            x={clamp(delayed.l,-ceiling,ceiling),clamp(delayed.r,-ceiling,ceiling)};
            minimum=std::min(minimum,atten*guardGain);
            minimumA=std::min(minimumA,a);minimumB=std::min(minimumB,b);
            safety=std::min(safety,guardGain);
            if(report)trace.output=std::max(trace.output,std::max(x.peak(),readout.peak(x)));
        }
        if(report){
            if(!scope->gotLimiter){scope->limiting={};scope->gotLimiter=true;}
            auto& out=scope->limiting;
            out.driven=std::max(out.driven,trace.driven);
            out.output=std::max(out.output,trace.output);
            out.guard=std::max(out.guard,-toDb(safety));
            out.changeL=std::max(out.changeL,-toDb(minimumA));
            out.changeR=std::max(out.changeR,-toDb(minimumB));
            out.clip=std::max(out.clip,-toDb(1-trace.clip));
            out.lift=std::max(out.lift,toDb(1+trace.lift));
            out.link=trace.link;
        }
        return -toDb(minimum);
    }
};
Processor::Processor(const Slot& m,int sr):state(std::make_unique<State>(m,sr)){}
Processor::~Processor()=default;
bool Processor::matches(const Slot& m)const{
    return state->os==oversample(m)&&state->lag==lookahead(m,state->rate);
}
void Processor::reset(){state->reset();}
float Processor::process(const Slot& m,std::span<Frame> data,ScopeBlock* scope){return state->run(m,data,scope);}
}
