#include "sampler.hpp"
#include "expression.hpp"
namespace ml {
void SampleZone::constrain(){
    start=clamp(start,0.,.999999999);end=clamp(end,start+1e-9,1.);
    loopStart=clamp(loopStart,start,std::max(start,end-1e-9));
    loopEnd=clamp(loopEnd,std::min(end,loopStart+1e-9),end);
    speed=clamp(speed,1./32.,32.);
    crossfade=clamp(crossfade,0.f,500.f);gain=clamp(gain,-72.f,24.f);pan=clamp(pan,-100.f,100.f);
    tune=clamp(tune,-48.f,48.f);root=clamp(std::round(root),0.f,127.f);
    attack=clamp(attack,0.f,4000.f);decay=clamp(decay,1.f,9000.f);
    sustain=clamp(sustain,0.f,100.f);release=clamp(release,1.f,9000.f);
    cutoff=clamp(cutoff,20.f,21000.f);resonance=clamp(resonance,.3f,12.f);velocity=clamp(velocity,0.f,100.f);
    fadeIn=clamp(fadeIn,0.f,2000.f);fadeOut=clamp(fadeOut,0.f,2000.f);
    choke=clamp(choke,0,16);stream=clamp(stream,0,255);
}
vector<double> slicePoints(const Clip& c,std::span<const double> hits,int count,double minGap){
    vector<double> points{0};
    if(count){
        count=clamp(count,1,maxSlices);
        for(int i=1;i<count;++i)points.push_back(c.duration*i/count);
    }else{
        minGap=std::max(.002,minGap);
        for(double hit:hits){
            if(hit-points.back()>=minGap&&hit<c.duration-.003)points.push_back(hit);
            if(int(points.size())>=maxSlices)break;
        }
    }
    return points;
}
Track sliceToPads(const Clip& c,const Timebase& timing,std::span<const double> points,int root){
    if(c.midi||!c.src||points.empty()||c.duration<=0||points.size()>maxSlices||
       root<0||root+int(points.size())>128||timing.bpm<=0)
        throw Error(tr("Некорректные границы срезов","Invalid slice boundaries"));
    Track track;track.name=c.name+tr(" · Пэды"," · Pads");track.instrument=Instrument::Pads;
    Clip clip=Clip::pattern(c.start,timing.spanBeats(c.start,c.duration),timing);clip.name=track.name;clip.scene=0;
    clip.sessionOnly=c.sessionOnly;clip.gain=0;
    double duration=c.src->duration();
    for(size_t i=0;i<points.size();++i){
        double a=points[i],b=i+1<points.size()?points[i+1]:c.duration;
        if(!std::isfinite(a)||b<=a||a<0||b>c.duration+1e-8)throw Error(tr("Перекрывающиеся срезы","Overlapping slices"));
        auto& pad=track.pads[root+int(i)];
        pad.file=c.file;pad.src=c.src;pad.name=fmt("%02d",int(i)+1)+"  "+timecode(a);
        auto& z=pad.zone;
        z.start=(c.offset+c.speed*(c.reverse?c.duration-b:a))/duration;
        z.end=(c.offset+c.speed*(c.reverse?c.duration-a:b))/duration;
        z.loopStart=z.start;z.loopEnd=z.end;
        z.stream=c.stream;z.speed=c.speed;z.reverse=c.reverse;z.gain=c.gain;
        z.attack=0;z.velocity=100;z.mode=SampleMode::OneShot;z.constrain();
        clip.notes.push_back({timing.spanBeats(c.start,a),timing.spanBeats(c.start+a,b-a),root+int(i),127});
    }
    track.clips.push_back(std::move(clip));
    return track;
}
namespace {
constexpr int phases=128,taps=24,bankSize=49;
using Weights=std::array<float,taps>;
struct Interpolator {
    // All voices share a table of band-limited fractional delays. Quantizing
    // the cutoff rather than pitch keeps pitch bends continuous.
    std::array<std::array<Weights,phases+1>,bankSize> bank;
    Interpolator(){
        for(int k=0;k<bankSize;++k){
            double cutoff=k?.963/std::exp2(k/6.):1.;
            for(int i=0;i<=phases;++i){
                auto& w=bank[k][i];double sum=0;
                for(int j=0;j<taps;++j){
                    double x=j-(taps/2-1)-double(i)/phases,y=x*pi*cutoff;
                    double a=x*2*pi/taps;
                    w[j]=float(cutoff*(.42+.5*std::cos(a)+.08*std::cos(2*a))*(std::abs(y)<1e-12?1:std::sin(y)/y));
                    sum+=w[j];
                }
                for(auto& f:w)f/=float(sum);
            }
        }
    }
};
const Interpolator& sharedInterpolator(){static const Interpolator it;return it;}
struct Voice {
    int note{-1},velocity{},group{},offBy{},row{-1};
    uint64_t age{},event{};
    Id token{};
    bool release{},cut{},held{},back{},pendingOff{};
    int member{};mpe::Touch touch;
    double position{};
    float env{};
    Frame s1{},s2{};
    struct Patch {
        const Source* source{};
        int64_t first{},stop{};
        double step{},length{},loopA{},loopB{},cross{},fadeIn{},fadeOut{};
        SampleMode mode{};
        SampleFilter filter{};
        Frame gain;
        float attack{},release{},decay{},sustain{},a1{},a2{},a3{},k{};
        bool reverse{},sustainOnly{};
        const Weights* table{};
    } plan;
    void configure(const Track& t,double bend,int rate,const Interpolator& interp){
        auto& p=plan;auto* zone=&t.sample;
        bool pad=t.instrument==Instrument::Pads;
        auto src=t.sampler.get();
        const SampleLayer* layer=nullptr;
        if(t.instrument==Instrument::Multi){
            if(row<0||row>=int(t.layers.size())){note=-1;return;}
            layer=&t.layers[row];
            if(layer->token!=token||!layer->accepts(note,velocity)){note=-1;return;}
            zone=&layer->zone;src=layer->src.get();
        }else if(row>=0){note=-1;return;}
        else if(pad){
            auto it=t.pads.find(note);
            if(it==t.pads.end()){note=-1;return;}
            zone=&it->second.zone;src=it->second.src.get();
        }
        if(!src||!src->count){note=-1;return;}
        auto& z=*zone;
        group=layer&&layer->group?layer->group:z.choke;
        offBy=layer&&layer->offBy?layer->offBy:z.choke;
        p.source=src;p.mode=layer&&layer->releaseKey?SampleMode::OneShot:z.mode;p.reverse=z.reverse;
        p.sustainOnly=layer&&layer->sustainLoop;
        p.first=clamp<int64_t>(std::llround(z.start*src->count),0,src->count-1);
        p.stop=clamp<int64_t>(std::llround(z.end*src->count),p.first+1,src->count);
        p.length=double(p.stop-p.first);
        float shift=pad?0:(note-z.root)*(layer?layer->tracking*.01f:1.f);
        p.step=z.speed*src->rate*std::exp2((shift+t.tune+z.tune)/12.)*bend*touch.ratio/rate;
        int idx=clamp(int(std::ceil(std::log2(std::max(1.,p.step))*6-1e-8)),0,bankSize-1);
        p.table=interp.bank[idx].data();
        double begin=std::round(z.loopStart*src->count)-p.first;
        double end=std::round(z.loopEnd*src->count)-p.first;
        p.loopA=clamp(z.reverse?p.length-end:begin,0.,p.length-1);
        p.loopB=clamp(z.reverse?p.length-begin:end,p.loopA+1.,p.length);
        p.cross=std::min(.5*(p.loopB-p.loopA),z.crossfade*.001*src->rate);
        p.fadeIn=z.fadeIn*.001*src->rate;p.fadeOut=z.fadeOut*.001*src->rate;
        p.attack=1.f/std::max(1.f,(pad||layer?z.attack:t.attack)*.001f*rate);
        p.release=std::exp(-6.f/std::max(1.f,(pad||layer?z.release:t.release)*.001f*rate));
        p.decay=std::exp(-5.f/std::max(1.f,z.decay*.001f*rate));p.sustain=z.sustain*.01f;
        float vel=std::lerp(1.f,velocity/127.f,z.velocity*.01f);
        if(layer){
            if(layer->quadratic)vel*=vel;
            vel*=layer->keys.weight(note)*layer->vel.weight(velocity);
        }
        p.gain=Frame{std::min(1.f,1-z.pan*.01f),std::min(1.f,1+z.pan*.01f)}*(vel*toGain(z.gain)*(1.f+.35f*touch.pressure));
        p.filter=z.filter;
        float cutoff=z.cutoff;
        if(member&&touch.slide!=0){
            if(p.filter==SampleFilter::Off){p.filter=SampleFilter::LowPass;cutoff=12000.f;}
            cutoff=clamp(cutoff*std::exp2(4*touch.slide),20.f,22000.f);
        }
        if(p.filter!=SampleFilter::Off){
            float g=std::tan(float(pi)*std::min(cutoff/rate,.47f));p.k=1/z.resonance;
            p.a1=1/(1+g*(g+p.k));p.a2=g*p.a1;p.a3=g*p.a2;
        }
    }
    Frame at(double offset)const{
        auto& p=plan;
        double x=p.reverse?p.stop-1-offset:p.first+offset;
        auto integral=int64_t(std::floor(x));
        const double frac=x-integral;
        if(std::abs(p.step-1)<1e-10&&frac<1e-8&&integral>=p.first&&integral<p.stop)return p.source->samples[integral];
        const auto& w=p.table[int(frac*phases+.5)];
        auto base=integral-(taps/2-1);
        Frame out{};
        int a=int(std::max<int64_t>(0,p.first-base)),b=int(std::min<int64_t>(taps,p.stop-base));
        for(int i=a;i<b;++i)out+=p.source->samples[base+i]*w[i];
        return out;
    }
    Frame next(float kill){
        auto& p=plan;
        bool loop=(p.mode==SampleMode::Loop||p.mode==SampleMode::PingPong)&&!(release&&p.sustainOnly);
        if(!loop)back=false;
        if(loop){
            if(position>=p.loopB||back){
                double length=p.loopB-p.loopA;
                if(p.mode==SampleMode::Loop){
                    position=p.loopA+p.cross+std::fmod(position-p.loopB,length-p.cross);
                }else if(length>1){
                    double period=2*(length-1);
                    double rel=back?period-(position-p.loopA):position-p.loopA;
                    rel=std::fmod(rel,period);
                    back=rel>=length-1;
                    position=p.loopA+(back?period-rel:rel);
                }else position=p.loopA;
            }
        }
        if(position<0||position>=p.length){note=-1;return {};}
        if(cut||release){
            env*=cut?kill:p.release;
            if(env<.00005f){note=-1;return {};}
        }else if(!held){
            env=std::min(1.f,env+p.attack);held=env>=1;
        }else if(p.sustain<1)env=p.sustain+(env-p.sustain)*p.decay;
        auto y=at(position);
        if(loop&&p.mode==SampleMode::Loop&&p.cross>0&&position>p.loopB-p.cross){
            double advance=position-(p.loopB-p.cross);
            y+=(at(p.loopA+advance)-y)*float(advance/p.cross);
        }
        if(p.filter!=SampleFilter::Off){
            Frame v=y-s2;
            auto band=s1*p.a1+v*p.a2,low=s2+s1*p.a2+v*p.a3;
            s1=band*2-s1;s2=low*2-s2;
            y=p.filter==SampleFilter::LowPass?low:p.filter==SampleFilter::BandPass?band:y-band*p.k-low;
        }
        float gain=env;
        if(position<p.fadeIn)gain*=float(position/p.fadeIn);
        if(position>p.length-p.fadeOut)gain*=float((p.length-position)/p.fadeOut);
        ++age;position+=back?-p.step:p.step;
        return y*p.gain*gain;
    }
};
}
struct Sampler::Data {
    int rate{},count{};
    float kill{};
    double bend{1};
    MidiExpression ctrl;
    std::array<mpe::Touch,16> gestures{};
    const Interpolator& interp;
    std::array<Voice,64> voices{};
    uint64_t event{};
    std::array<uint8_t,maxLayers> steps{};
    std::array<Id,maxLayers> tokens{};
    std::array<std::array<uint8_t,128>,16> attacks{},late{};
    bool hasLate{};
    void trigger(const Track& t,int note,int velocity,int member,bool released){
        ++event;
        auto play=[&](int index,Id token){
            Voice next;next.note=note;next.velocity=velocity;next.row=index;next.token=token;next.event=event;
            next.member=member;if(member)next.touch=gestures[member];
            next.configure(t,bend,rate,interp);
            if(next.note<0)return;
            int dest=0;
            for(int i=0;i<count;++i){
                auto& v=voices[i];
                if(v.event!=event&&next.group&&next.group==v.offBy)v.cut=true;
                if((v.cut&&!voices[dest].cut)||(v.cut==voices[dest].cut&&v.age>voices[dest].age))dest=i;
            }
            if(count<int(voices.size()))dest=count++;
            voices[dest]=next;
        };
        if(t.instrument!=Instrument::Multi){
            if(!released)play(-1,0);
            return;
        }
        int emitted=0;
        for(int i=0;i<std::min(maxLayers,int(t.layers.size()));++i){
            auto& row=t.layers[i];
            if(row.releaseKey!=released||!row.accepts(note,velocity))continue;
            if(row.sequence>1){
                if(tokens[i]!=row.token){tokens[i]=row.token;steps[i]=0;}
                int next=steps[i]%row.sequence+1;
                steps[i]=uint8_t(next%row.sequence);
                if(next!=row.step)continue;
            }
            if(!row.src||row.keys.weight(note)*row.vel.weight(velocity)<=0)continue;
            if(emitted++<int(voices.size()))play(i,row.token);
        }
    }
    void reset(){
        count=0;bend=1;ctrl={};gestures={};hasLate=false;event=0;
        attacks={};late={};steps={};tokens={};
    }
    explicit Data(int sr):rate(sr),kill(std::exp(-6.f/(.004f*sr))),interp(sharedInterpolator()){}
    void start(const Track& t,const MidiEvent& e){
        int kind=e.status&240;
        int member=e.member()?e.status&15:0;
        if(e.key>127||e.value>127)return;
        if(member&&gestures[member].set(e)){
            for(int i=0;i<count;++i){
                auto& v=voices[i];
                if(v.member==member&&v.note>=0&&!v.release&&!v.pendingOff&&!v.cut){
                    v.touch=gestures[member];v.configure(t,bend,rate,interp);
                }
            }
            return;
        }
        if(kind==224){
            bend=std::exp2(((int(e.value)<<7)+e.key-8192)/(8192.*6.));
            for(int i=0;i<count;++i)if(voices[i].note>=0)voices[i].configure(t,bend,rate,interp);
        }else if(kind==144&&e.value){
            if(t.instrument==Instrument::Multi){
                attacks[member][e.key]=e.value;late[member][e.key]=0;
            }
            trigger(t,e.key,e.value,member,false);
        }else if(kind==176){
            ctrl.set(e.key,e.value);
            if(e.key==121)bend=1;
            for(int i=0;i<count;++i){
                if(e.key==120||e.key==123)voices[i].cut=true;
                else if(!ctrl.sustain&&voices[i].pendingOff)voices[i].release=true;
                if(e.key==121)voices[i].configure(t,bend,rate,interp);
            }
            if(e.key==120||e.key==123){
                attacks={};late={};hasLate=false;
            }else if(hasLate&&!ctrl.sustain){
                for(int ch=0;ch<16;++ch)for(int note=0;note<128;++note)if(auto v=late[ch][note]){
                    trigger(t,note,v,ch,true);late[ch][note]=0;
                }
                hasLate=false;
            }
        }else if(kind==128||kind==144){
            for(int i=0;i<count;++i){
                auto& v=voices[i];
                if(v.note==e.key&&v.member==member&&v.plan.mode==SampleMode::OneShot)v.member=-1;
                if(v.note==e.key&&v.member==member&&v.plan.mode!=SampleMode::OneShot){
                    if(ctrl.sustain)v.pendingOff=true;else v.release=true;
                }
            }
            if(t.instrument==Instrument::Multi&&attacks[member][e.key]){
                uint8_t velocity=std::exchange(attacks[member][e.key],0);
                if(ctrl.sustain){late[member][e.key]=velocity;hasLate=true;}
                else trigger(t,e.key,velocity,member,true);
            }
        }
    }
    void render(const Track& t,Frame* dst,int n,const MidiBuffer& notes){
        if(!count&&!notes.count)return;
        for(int i=0;i<count;++i)voices[i].configure(t,bend,rate,interp);
        int idx=0;
        for(int i=0;i<n;++i){
            while(idx<notes.count&&notes.events[idx].sample<=i)start(t,notes.events[idx++]);
            for(int j=0;j<count;){
                if(voices[j].note<0){voices[j]=voices[--count];continue;}
                dst[i]+=voices[j++].next(kill)*ctrl.balance;
            }
            if(count==0&&idx==notes.count)break;
        }
    }
};
Sampler::Sampler(int sr):data(std::make_unique<Data>(sr)){}
Sampler::~Sampler()=default;
void Sampler::reset(){data->reset();}
void Sampler::render(const Track& t,Frame* destination,int count,const MidiBuffer& messages){data->render(t,destination,count,messages);}
}
