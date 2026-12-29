#include "rider.hpp"
#include "graph.hpp"
#include "meter.hpp"

namespace ml::ride {
void Options::constrain(){
    target=clamp(target,-48.f,-6.f);floor=clamp(floor,-84.f,-18.f);
    up=clamp(up,0.f,24.f);down=clamp(down,0.f,24.f);
    amount=clamp(amount,0.f,100.f);speed=clamp(speed,40.f,4000.f);
    hold=clamp(hold,0.f,2000.f);guide=clamp(guide,0.f,100.f);protect=clamp(protect,0.f,100.f);
    headroom=clamp(headroom,-12.f,0.f);precision=clamp(precision,.02f,1.f);
}
void Options::preset(int index){
    *this={};
    switch(index){
        case 1:up=11;down=13;speed=260;hold=240;amount=92;protect=85;break;
        case 2:up=4;down=6;speed=570;hold=150;amount=62;protect=20;break;
        case 3:up=3;down=4;speed=1950;hold=470;amount=50;protect=0;break;
        case 4:mode=Mode::Follow;guide=62;speed=420;amount=85;break;
        case 5:mode=Mode::Duck;speed=190;hold=310;down=9;floor=-43;amount=100;break;
    }
}
namespace {
struct Detector {
    KWeighting filter;
    int64_t first,last;
    int step{};
    bool side{};
    vector<Bin>& bins;
    float low{},high{};
    Frame memory{};
    double power{},air{},raw{};
    float peak{};
    Detector(Analysis& s,bool guide)
        :filter(s.rate),first(std::llround(s.start*s.rate)),last(std::llround(s.end*s.rate)),step(s.step),
         side(guide),bins(s.bins){
        low=float(std::exp(-2*pi*std::min(5000.,s.rate*.34)/s.rate));
        high=1-low;
    }
    void read(int64_t at,int n,const Frame* samples){
        auto begin=std::max<int64_t>(0,first-at);
        auto end=std::min<int64_t>(n,last-at);
        for(int i=int(begin);i<end;++i){
            auto x=samples[i];
            power+=filter.energy(x);
            if(!side){
                memory=memory*low+x*high;
                auto top=x-memory;
                air+=top.l*top.l+top.r*top.r;
                raw+=x.l*x.l+x.r*x.r;
                peak=std::max(peak,x.peak());
            }
            int64_t f=at+i-first;
            if((f+1)%step&&at+i+1<last)continue;
            auto& bin=bins[size_t(f/step)];
            float mean=float(power/double(f%step+1));
            if(side)bin.guide=mean;
            else{
                bin.power=mean;bin.peak=peak;
                bin.air=float(clamp(air/std::max(raw,1.e-20),0.,1.));
            }
            power=raw=air=peak=0;
        }
    }
};
}
Analysis analyze(Project p,Id id,Id guide,double start,double end,const Paths& paths,const Progress& cb){
    progress(cb,0);enableFloatMode();
    p.validateRouting();
    auto channel=[&](Id key){return p.track(key)||p.group(key);};
    if(!channel(id))throw Error(tr("Выберите дорожку или группу","Choose a track or group"));
    if(guide&&(!channel(guide)||guide==id||p.memberOf(id,guide)||p.memberOf(guide,id)))
        throw Error(tr("Для сравнения нужна независимая дорожка или группа","Select an independent track or group as the guide"));
    double length=p.duration();
    int sr=p.rate;
    if(sr<8000||sr>384000)throw Error(tr("Неверная частота проекта","Invalid project sample rate"));
    auto first=std::llround(clamp(start,0.,length)*sr);
    auto last=std::llround((end>0?clamp(end,0.,length):length)*sr);
    if(last-first<sr/10)throw Error(tr("Для выравнивания нужно хотя бы 100 мс аудио","Select at least 100 ms of audio"));
    // Store statistics, never stereo PCM. A day-long session needs fewer
    // than half a million intervals independent of the audio sample rate.
    int step=int(std::max<int64_t>(std::lround(sr*.02),(last-first+399999)/400000));
    Analysis result{id,guide,sr,step,double(first)/sr,double(last)/sr,length};
    result.bins.resize(size_t((last-first+step-1)/step));
    Detector main(result,false),reference(result,true);
    // Keep sidechain input paths and the crossfader. The master chain and
    // auxiliary returns are downstream from both measured channel outputs.
    p.returns.clear();
    auto& m=p.master;
    m.fx.clear();m.macros={};m.mute=false;
    std::erase_if(m.lanes,[](const Lane& l){return l.target!=Target::Crossfade;});
    p.loop=false;
    for(auto& t:p.tracks)t.solo=false;
    for(auto& g:p.groups)g.solo=false;
    for(Id key:{id,guide})if(key){
        auto* b=p.bus(key);
        if(b->mute)throw Error(tr("Снимите заглушение выбранных каналов","Unmute the selected channels"));
        b->solo=true;
        while(b->output){
            b=p.group(b->output);
            if(!b||b->mute)throw Error(tr("Проверьте группы и снимите заглушение","Check the parent groups and unmute them"));
        }
    }
    // A previous pass on the same region must not feed its own detector.
    if(auto* lane=p.bus(id)->lane(Target::Trim))lane->enabled=false;
    p.capturePlugins(true);
    preparePlugins(p,paths,true,true);
    MixGraph graph(p,{},true);
    ScopeBlock scope{};scope.source=id;scope.other=guide;scope.postFader=true;
    AudioBlock block;
    int64_t begin=std::max<int64_t>(0,first-int64_t(sr)*2-graph.latency());
    int64_t stop=last+graph.latency();
    for(int64_t at=begin;at<stop;at+=blockMax){
        int n=int(std::min<int64_t>(blockMax,stop-at));
        graph.render(at,n,block,nullptr,&scope);
        if(!block.ok)throw Error(tr("Не удалось измерить канал с плагином","A plug-in failed during analysis"));
        if(scope.gotOut)main.read(at-scope.lagOut,n,scope.after.data());
        if(guide&&scope.gotOther)reference.read(at-scope.lagOther,n,scope.overlay.data());
        progress(cb,float(at+n-begin)/float(stop-begin));
    }
    return result;
}
namespace {
float percentile(vector<float>& a,float fraction){
    if(a.empty())return -160;
    auto it=a.begin()+std::lround((a.size()-1)*fraction);
    std::nth_element(a.begin(),it,a.end());
    return *it;
}
float spread(vector<float>& a){
    auto lo=percentile(a,.10f);
    return percentile(a,.90f)-lo;
}
float fade(float x){
    x=clamp(x,0.f,1.f);
    return x*x*(3-2*x);
}
// Mean energy within a centred active window. Ignore room tone and pauses
// instead of asking the following syllable to make up the energy of a gap.
struct Window {
    double sum{},count{};
    float threshold{};
    explicit Window(float gate):threshold(gate){}
    void feed(float e,float sign){
        if(e>=threshold){sum+=sign*double(e);count+=sign;}
    }
    float read()const{return count>0?float(toLU(sum/count)):-160.f;}
};
}
Result design(const Analysis& s,const Options& settings,const Progress& cb){
    Options o=settings;o.constrain();
    Result out;
    out.correction.target=Target::Trim;
    auto& view=out.points;
    const int n=int(s.bins.size());
    const bool duck=o.mode==Mode::Duck,follow=o.mode==Mode::Follow;
    if(n==0||s.step<1||s.rate<=0){out.silent=true;return out;}
    const float dt=float(s.step)/s.rate;
    auto width=std::max(0,int(std::round(o.speed*.00037f/dt)));
    auto guideWidth=duck?std::max(1,width/3):std::max(width,int(std::round(.26f/dt)));
    auto threshold=float(std::pow(10.,(o.floor+.691)/10.));
    Window a(duck?1.e-10f:threshold),b(follow?1.e-8f:threshold);
    vector<float> active,reference;
    view.resize(n);
    auto add=[&](int i,float sign){if(i>=0&&i<n)a.feed(s.bins[i].power,sign);};
    auto update=[&](int i,float sign){if(i>=0&&i<n)b.feed(s.bins[i].guide,sign);};
    for(int j=0;j<width;++j)add(j,1);
    for(int j=0;j<guideWidth;++j)update(j,1);
    progress(cb,0);
    for(int i=0;i<n;++i){
        add(i+width,1);add(i-width-1,-1);
        update(i+guideWidth,1);update(i-guideWidth-1,-1);
        auto& q=view[i];
        q.before=a.read();q.reference=b.read();
        auto& data=s.bins[i];
        float db=float(toLU(duck?data.guide:data.power));
        q.activity=fade((db-o.floor+2.f)/6.f);
        if(data.power>=(duck?1.e-9f:threshold)&&q.before>-100)active.push_back(q.before);
        if((follow||duck)&&data.guide>=b.threshold&&q.reference>-100)reference.push_back(q.reference);
        if(q.activity>.5f)out.activeSeconds+=std::min(double(dt),s.end-s.start-double(i)*s.step/s.rate);
    }
    out.silent=active.empty();
    out.noGuide=(duck||follow)&&(!s.guide||reference.empty());
    out.baseline=percentile(active,.5f);
    out.target=o.automatic?out.baseline:o.target;
    out.reference=percentile(reference,.5f);
    if(out.silent||out.noGuide){progress(cb,1);return out;}
    progress(cb,.25f);
    const int keep=std::max(0,int(std::round(o.hold*.001/dt)));
    float previous=0;
    int last=-keep-2;
    vector<float> requested(n);
    for(int i=0;i<n;++i){
        auto& q=view[i];
        auto& bin=s.bins[i];
        float desired=0;
        if(duck){
            desired=-o.down*q.activity;
            if(q.activity>=.6f){last=i;previous=desired;}
            else if(i-last<=keep)desired=std::min(desired,previous);
        }else if(q.before>-100&&q.activity>.01f){
            float aim=out.target;
            if(follow&&q.reference>-90){
                // Center relative movement on median backing level. A quiet
                // guide cannot remove a vocal when the arrangement drops out.
                float delta=clamp(q.reference-out.reference,-9.f,9.f);
                aim+=delta*o.guide*.01f;
            }
            desired=clamp(aim-q.before,-o.down,o.up);
            if(desired>0){
                float air=fade((bin.air-.06f)/.22f);
                float soft=fade((out.baseline-float(toLU(bin.power))-9.f)/14.f);
                desired*=1.f-o.protect*.01f*std::max(air,soft*.8f);
            }
            desired*=q.activity;
            // Do not carry upward boosts across long silences or into breaths.
            if(q.activity>=.65f){last=i;previous=desired;}
        }else if(i-last<=keep)desired=previous;
        requested[i]=desired*o.amount*.01f;
    }
    // Zero-phase filtering keeps the curve centred on phrases. Look ahead
    // slightly for fast cuts, while boosts move more slowly.
    auto smooth=[&](bool reverse){
        float state=requested[reverse?n-1:0];
        float fast=std::exp(-dt/(o.speed*.00019f)),slow=std::exp(-dt/(o.speed*.00039f));
        for(int j=0;j<n;++j){
            int i=reverse?n-1-j:j;
            auto& target=requested[i];
            float k=target<state?fast:slow;
            if(duck)k=reverse?fast:slow;
            state=std::lerp(target,state,k);target=state;
        }
    };
    smooth(false);smooth(true);
    progress(cb,.55f);
    // Keep boosts below the requested sample-peak margin even at interval
    // boundaries. Attenuation is unaffected. This is not a true-peak limiter.
    if(!duck){
        float slew=dt*std::max(14.f,6.f/(o.speed*.001f));
        auto bound=[&](int i){return std::max(0.f,o.headroom-toDb(s.bins[i].peak)-o.precision);};
        float ceiling=o.up;
        for(int i=n-1;i>=0;--i){
            ceiling=std::min(ceiling+slew,bound(i));
            if(i+1<n)ceiling=std::min(ceiling,bound(i+1));
            requested[i]=std::min(requested[i],ceiling);
        }
        ceiling=o.up;
        for(int i=0;i<n;++i){
            ceiling=std::min(ceiling+slew,bound(i));
            if(i)ceiling=std::min(ceiling,bound(i-1));
            requested[i]=std::min(requested[i],ceiling);
        }
    }
    auto& pts=out.correction.points.edit();
    vector<float> after;
    bool left=s.start>.5/s.rate,right=s.end<s.length-.5/s.rate;
    double edge=std::min(.09,(s.end-s.start)*.18);
    pts.reserve(n+2);
    pts.push_back({s.start,left?0.f:requested.front()});
    for(int i=0;i<n;++i){
        auto& q=view[i];
        double t=s.seconds(i);
        float change=requested[i];
        if(left)change*=fade(float((t-s.start)/edge));
        if(right)change*=fade(float((s.end-t)/edge));
        q.change=change;
        if(t>s.start&&t<s.end)pts.push_back({t,change});
        out.boost=std::max(out.boost,change);out.cut=std::min(out.cut,change);
        if(s.bins[i].power>=(duck?1.e-9f:threshold)&&q.before>-100)after.push_back(q.before+change);
    }
    pts.push_back({s.end,right?0.f:requested.back()});
    out.spreadIn=spread(active);out.spreadOut=spread(after);
    progress(cb,.88f);
    out.correction.simplify(o.precision);
    progress(cb,1);
    return out;
}
void apply(Bus& b,const Analysis& s,const Result& result){
    if(!result.ready()||b.id!=s.bus)throw Error(tr("Сначала измерьте выбранный канал","Analyze this channel first"));
    if(!b.lane(Target::Trim)&&b.lanes.size()>=512)throw Error(tr("Достигнут лимит линий автоматизации","Automation lane limit reached"));
    auto* dest=b.lane(Target::Trim,0,0,true);
    auto& curve=result.correction.points;
    auto duration=s.end-s.start;
    Lane next=*dest;
    if(!next.enabled)next.points.clear();
    next.enabled=true;
    if(next.points.empty()){
        next.set(0,b.trim);
        next.set(s.length,b.trim);
    }
    bool left=s.start>.5/s.rate,right=s.end<s.length-.5/s.rate;
    double edge=std::min(.09,duration*.18);
    size_t start=left?next.split(s.start):0;
    size_t stop=right?next.split(s.end):next.points.size();
    float from=left?next.points[start].value:b.trim,to=right?next.points[stop].value:b.trim;
    auto& points=next.points.edit();
    vector<Point> merged;
    merged.reserve(start+curve.size()+points.size()-stop+2);
    merged.insert(merged.end(),points.begin(),points.begin()+start);
    for(auto pt:curve){
        if(right&&pt.t>=s.end)continue;
        float offset=b.trim;
        if(left&&pt.t-s.start<edge)offset=std::lerp(from,b.trim,fade(float((pt.t-s.start)/edge)));
        if(right&&s.end-pt.t<edge)offset=std::lerp(to,b.trim,fade(float((s.end-pt.t)/edge)));
        pt.value=clamp(pt.value+offset,-24.f,24.f);
        merged.push_back(pt);
    }
    merged.insert(merged.end(),points.begin()+stop,points.end());
    if(merged.size()>900000)throw Error(tr("Увеличьте сглаживание или сократите диапазон","Increase smoothing or select a shorter range"));
    points=std::move(merged);
    *dest=std::move(next);
}
}
