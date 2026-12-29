#include "parallel.hpp"
namespace ml {
namespace {
struct Faders {
    struct Lane {
        float l{},r{},width{};
        bool operator==(const Lane&)const=default;
    };
    float dry{};
    std::array<Lane,4> levels{};
    bool operator==(const Faders&)const=default;
    void approach(const Faders& goal,float k,int count){
        dry+=k*(goal.dry-dry);
        for(int i=0;i<count;++i){
            auto& current=levels[i];auto& to=goal.levels[i];
            current.l+=k*(to.l-current.l);current.r+=k*(to.r-current.r);current.width+=k*(to.width-current.width);
        }
    }
};
Faders gains(const Branches& layout,const float* p,float mix){
    int count=layout.size();
    Faders result;result.dry=1.f-mix;
    std::array<float,4> amount{};
    bool solo=false;
    for(int i=0;i<count;++i)solo|=p[split::part(i,split::Solo)]>=.5f;
    float sum=0;
    for(int i=0;i<count;++i){
        auto* v=p+split::part(i);
        if(v[solo?split::Solo:split::Active]<.5f)continue;
        float gain=layout.mode==SplitMode::Zones&&!solo?split::weight(v,p[split::selector]):1.f;
        amount[i]=gain;
        sum+=gain;
    }
    float norm=1;
    if(layout.mode==SplitMode::Blend||layout.mode==SplitMode::Zones)norm=1/std::max(1.f,sum);
    float makeup=toGain(p[split::output])*mix;
    for(int i=0;i<count;++i){
        auto* v=p+split::part(i);
        float weight=amount[i]*norm;
        if(layout.mode==SplitMode::Zones&&layout.power)weight=std::sqrt(weight);
        float gain=v[split::Level]<=-90?0.f:toGain(v[split::Level])*makeup*weight*(v[split::Flip]>=.5f?-1.f:1.f);
        float balance=v[split::Balance]*.01f;
        result.levels[i]={gain*std::min(1.f,1.f-balance),gain*std::min(1.f,1.f+balance),v[split::Width]*.01f};
    }
    return result;
}
}
struct ParallelUnit::State {
    std::array<std::unique_ptr<Fir>,3> low;
    std::array<DelayLine,4> align;
    DelayLine crossover,dry;
    Faders current,goal;
    int ramp{};
    bool initialized{};
};
ParallelUnit::ParallelUnit(const Bus& b,const Slot& m,int sr,const ParallelUnit* prev,int upstream):rate(sr){
    layout=m.split?*m.split:Branches{};
    layout.constrain(sr);
    meter.id=m.id;
    const int count=layout.size(),taps=crossoverSize(sr);
    pre=layout.bands()?partition+taps/2:0;
    if(prev&&prev->rate!=sr)prev=nullptr;
    int longest=0;
    bool same=prev&&prev->layout.size()==count&&prev->layout.mode==layout.mode;
    for(int i=0;i<count;++i){
        lanes[i].build(b,sr,prev?&prev->lanes[i]:nullptr,upstream+pre,false,m.id,i);
        longest=std::max(longest,lanes[i].latency);
        same=same&&lanes[i].latency==prev->lanes[i].latency;
    }
    latency=pre+longest;
    if(int64_t(latency)+upstream>int64_t(sr)*60)throw Error(tr("Слишком большая задержка цепи","Rack latency exceeds one minute"));
    for(int i=0;i<count-1&&layout.bands();++i){
        if(prev&&prev->filters[i]&&prev->layout.cuts[i]==layout.cuts[i])filters[i]=prev->filters[i];
        else filters[i]=make_shared<FirKernel>(sr,taps,layout.cuts[i]);
    }
    if(same)memory=prev->memory;
    else{
        memory=make_shared<State>();
        for(int i=0;i<count;++i){
            if(i<3&&filters[i])memory->low[i]=std::make_unique<Fir>(filters[i]);
            memory->align[i].resize(longest-lanes[i].latency);
        }
        memory->crossover.resize(pre);memory->dry.resize(longest);
    }
    for(auto& lane:b.lanes)if(lane.target==Target::Parameter&&lane.enabled&&!lane.points.empty()&&lane.slot==m.id&&
        lane.param>=0&&lane.param<int(device(Fx::Parallel).args.size()))bindings.push_back({{&lane},nullptr,lane.param});
    for(auto& map:b.macros.mappings){
        if(!map.on||map.slot!=m.id||!map.valid(m)||(map.arg>=0&&b.directLane(m.id,map.arg)))continue;
        LaneCursor source;source.bind(b.lane(Target::Macro,0,map.macro));
        if(source||b.macros.drives(firstMacroTarget+map.macro))bindings.push_back({source,&map,map.arg});
    }
}
void ParallelUnit::reset(){
    auto& state=*memory;
    for(auto& f:state.low)if(f)f->reset();
    for(auto& lag:state.align)lag.clear();
    state.crossover.clear();state.dry.clear();state.initialized=false;state.ramp=0;
    for(auto& lane:lanes)lane.reset();
    meter.levels={};
}
float ParallelUnit::reduction()const{
    float value=0;
    for(auto& lane:lanes)value=std::max(value,lane.reduction());
    return value;
}
bool ParallelUnit::process(const Bus& bus,const Slot& m,std::span<Frame> data,BlockContext ctx,
                           const vector<std::pair<Id,const Frame*>>* inputs){
    auto* profile=ctx.scope?ctx.scope->profile:nullptr;
    auto started=profile?now():0.;
    const int count=layout.size();
    const auto n=data.size();
    if(n>blockMax)return false;
    auto& state=*memory;
    if(layout.bands()){
        for(int i=0;i<count-1;++i){
            std::copy(data.begin(),data.end(),audio[i].begin());
            state.low[i]->process({audio[i].data(),n},&filters[i]);
        }
        for(size_t k=0;k<n;++k){
            data[k]=state.crossover.tick(data[k]);
            audio[count-1][k]=data[k]-audio[count-2][k];
            for(int i=count-2;i>0;--i)audio[i][k]=audio[i][k]-audio[i-1][k];
        }
    }else if(layout.mode==SplitMode::MidSide||layout.mode==SplitMode::LeftRight){
        bool mid=layout.mode==SplitMode::MidSide;
        for(size_t k=0;k<n;++k){
            auto f=data[k];
            float a=mid?f.mid():f.l,b=mid?f.side():f.r;
            audio[0][k]={a,a};audio[1][k]={b,b};
        }
    }else for(int i=0;i<count;++i)std::copy(data.begin(),data.end(),audio[i].begin());
    double overhead=profile?now()-started:0.;
    bool ok=true;
    auto branchContext=ctx;branchContext.frame-=pre;
    branchContext.side=nullptr;branchContext.changes={};branchContext.kernel=nullptr;
    for(int i=0;i<count;++i){
        // Muting a chain is a fader action. Continue processing delay tails
        // and plug-in note-offs until the whole parallel device is bypassed.
        if(!lanes[i].process(bus,{audio[i].data(),n},branchContext,inputs))ok=false;
    }
    if(profile)started=now();
    if(bindings.empty()){
        auto next=gains(layout,m.p.data(),m.mix);
        if(!state.initialized||ctx.offline){
            state.current=state.goal=next;state.ramp=0;state.initialized=true;
        }else if(next!=state.goal){
            state.goal=next;state.ramp=std::max(1,rate/200);
        }
    }
    auto values=m.p;
    const auto& args=device(Fx::Parallel).args;
    meter.levels={};
    for(size_t k=0;k<n;++k){
        if(!bindings.empty()){
            float mix=m.mix;
            for(auto& binding:bindings){
                float v=binding.read(m,bus,ctx.frame-latency+int(k),rate,ctx.motion);
                if(binding.arg<0)mix=v*.01f;
                else{
                    auto& def=args[binding.arg];
                    values[binding.arg]=def.safe(def.step>=1?std::round(v):v);
                }
            }
            state.current=state.goal=gains(layout,values.data(),mix);state.initialized=true;state.ramp=0;
        }else if(state.ramp){
            state.current.approach(state.goal,1.f/state.ramp,count);
            if(!--state.ramp)state.current=state.goal;
        }
        Frame result=state.dry.tick(data[k])*state.current.dry;
        for(int i=0;i<count;++i){
            auto f=state.align[i].tick(audio[i][k]);
            auto scale=state.current.levels[i];
            if(layout.mode==SplitMode::MidSide&&i==1)f.r=-f.r;
            if(layout.mode==SplitMode::LeftRight)f=i?Frame{0,f.mid()}:Frame{f.mid(),0};
            if(scale.width!=1.f){auto mid=f.mid(),side=f.side()*scale.width;f={mid+side,mid-side};}
            f={f.l*scale.l,f.r*scale.r};
            meter.levels[i]=std::max(meter.levels[i],f.peak());
            result+=f;
        }
        data[k]=result;
    }
    if(profile)profile->add(m.id,started,latency,overhead);
    return ok;
}
}
