#include "graph.hpp"

namespace ml {
namespace {
// A streaming error envelope. Starting at the last retained point, keep the
// interval of slopes crossing every sample's tolerance band. If the next
// actual sample would leave it, the previous sample is a valid new anchor.
// This preserves steps without allocating a lane point per audio frame.
struct Trace {
    double lower{},upper{},tolerance{};
    int64_t anchor{};
    float start{},previous{};
    int rate{};
    vector<Point> points;
    Trace(int rate,int destination):rate(rate){
        tolerance=destination==0?.006:destination>=firstMacroTarget?.025:.00025;
    }
    void push(int64_t at,float value){
        if(!at){
            points.push_back({0,value});
            start=previous=value;
            return;
        }
        double slope=(double(value)-start)/double(at-anchor);
        if(at-anchor>1&&(slope<lower||slope>upper)){
            if(points.size()>=900000)throw Error(tr("Более 900 тысяч точек. Увеличьте сглаживание модуляции.",
                "More than 900,000 points. Increase modulation smoothing."));
            anchor=at-1;
            points.push_back({double(anchor)/rate,previous});
            start=previous;
            slope=double(value)-start;
        }
        double error=tolerance/double(at-anchor);
        if(at-anchor==1){
            lower=slope-error;upper=slope+error;
        }else{
            lower=std::max(lower,slope-error);upper=std::min(upper,slope+error);
        }
        previous=value;
    }
};
}
Lane printModulation(Project copy,Id channel,int target,const Paths& paths,const Progress& cb){
    progress(cb,0);
    auto* b=copy.bus(channel);
    if(!b||target<0||target>=motionTargets||!b->macros.drives(target))
        throw Error(tr("Включите модуляцию для этого параметра","Enable modulation for this destination"));
    int sr=copy.rate;
    int64_t total=frames(copy.duration(),sr);
    if(total<2)throw Error(tr("Пустая аранжировка","Empty arrangement"));
    bool macro=target>=firstMacroTarget;
    int k=macro?target-firstMacroTarget:0;
    if(!macro&&target>=3&&!copy.track(channel)&&!copy.group(channel))
        throw Error(tr("На канале нет посылов","Channel has no sends"));
    bool follower=false;
    for(auto& d:b->macros.modulators)if(d.enabled&&d.wave==ModWave::Follower){
        auto* link=d.link(target);
        if(!link||!link->enabled)continue;
        if(d.source&&!copy.track(d.source))throw Error(tr("Выберите дорожку для детектора","Choose a valid side input"));
        follower=true;
    }
    if(follower&&macro)for(auto& map:b->macros.mappings)if(map.on&&map.macro==k){
        auto* slot=findSlot(b->fx,map.slot);
        if(slot&&(slot->type==Fx::Arp||slot->type==Fx::Poly))
            throw Error(tr("Управление инструментом от детектора требует живой связи",
                           "Keep the live follower link for pre-instrument feedback"));
    }
    std::unique_ptr<MixGraph> graph;
    std::unique_ptr<MotionEngine> clocks;
    const MotionEngine* engine{};
    int lag=0;
    if(follower){
        // Only a detected signal needs an actual render. A muted MIDI source
        // or a pre-fader side input must use the same graph as playback.
        enableFloatMode();
        copy.capturePlugins(true);
        preparePlugins(copy,paths,true,true);
        graph=std::make_unique<MixGraph>(copy,Monitor{},true);
        engine=&graph->motionAt(channel,lag);
    }else{
        clocks=std::make_unique<MotionEngine>(b->macros,sr,0);
        engine=clocks.get();
    }
    std::array<float,firstMacroTarget> defaults={b->volume,b->pan,b->width};
    for(int i=0;i<maxReturns;++i)defaults[int(sendTarget(i))]=b->sends[i].amount;
    float fallback=macro?b->macros.dials[k].value:defaults[target];
    Lane lane;
    lane.target=macro?Target::Macro:Target(target);lane.param=k;
    LaneCursor old;
    if(auto* l=b->lane(lane.target,0,k)){
        lane.midiCC=l->midiCC;lane.midiChannel=l->midiChannel;old.bind(l);
    }else if(b->lanes.size()>=512)throw Error(tr("Достигнут лимит линий автоматизации","Automation lane limit reached"));
    AudioBlock block;
    Trace trace(sr,target);
    for(int64_t i=0;i<total+lag;i+=blockMax){
        int n=int(std::min<int64_t>(blockMax,total+lag-i));
        if(graph){
            graph->render(i,n,block);
            if(!block.ok)throw Error(tr("Обработка прервана из-за ошибки эффекта","A device failed during the pass"));
        }else clocks->begin(i,n,copy);
        for(int j=0;j<n;++j){
            auto at=i+j-lag;
            if(at<0)continue;
            float base=old?old.read(double(at)/sr):fallback;
            trace.push(at,engine->value(target,base,at));
        }
        if(!(i&65535))progress(cb,float(double(i)/(total+lag)));
    }
    trace.points.push_back({double(total-1)/sr,trace.previous});
    lane.points=std::move(trace.points);
    progress(cb,1);
    return lane;
}
void applyModulation(Bus& b,Lane result){
    bool macro=result.target==Target::Macro;
    int target=macro?firstMacroTarget+result.param:int(result.target);
    if(target<0||target>=motionTargets||result.points.empty()||!b.macros.drives(target))
        throw Error(tr("Назначения изменились","Modulation destinations changed"));
    auto* dest=b.lane(result.target,0,result.param,true);
    *dest=std::move(result);
    for(auto& d:b.macros.modulators)if(d.enabled)if(auto* link=d.link(target))link->enabled=false;
}
}
