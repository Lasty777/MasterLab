#include "automix.hpp"

namespace ml {
DJDeck::Energy DJDeck::Map::read(double from,double to)const{
    Energy out;
    if(!(step>0&&to>from)||rows.empty())return out;
    double x=clamp(from/step,0.,double(rows.size())),end=clamp(to/step,x,double(rows.size()));
    const double scale=1./std::max(1e-12,end-x);
    for(size_t i=size_t(x);i<rows.size()&&double(i)<end;++i){
        auto w=float((std::min(end,double(i+1))-std::max(x,double(i)))*scale);
        out.full+=w*rows[i].full;out.low+=w*rows[i].low;out.high+=w*rows[i].high;
    }
    return out;
}
namespace {
using Cells=std::array<DJDeck::Energy,DJCue::bins>;
struct Side {
    double start{};
    float trim{},weight{},pulse{},edge{},phrase{};
    Cells cells;
    std::array<float,32> strikes{};
};
float powerDb(float x){return 10.f*std::log10(std::max(1e-7f,x));}
float amount(float x){return clamp(x,0.f,1.f);}
float onset(const DJDeck& d,double at,double window){
    auto p=std::lower_bound(d.hits.begin(),d.hits.end(),at-window,
        [](auto& hit,double time){return hit.t<time;});
    float result=0;
    for(;p!=d.hits.end()&&p->t<=at+window;++p)
        result=std::max(result,(p->weight+.7f*p->bass)*float(1-std::abs(p->t-at)/window));
    return amount(result*.68f);
}
Side describe(const DJDeck& d,const DJPlan& p,double at,bool incoming,float gain){
    Side s{};s.start=at;s.weight=gain*gain;
    const auto len=incoming?p.lenB:p.lenA;
    s.trim=float(std::max(0.,incoming?at-d.start:d.stop-at-len));
    const double radius=clamp(len*.065,.036,.45);
    for(int i=0;i<DJCue::bins;++i){
        double t=at+len*p.progressAt((i+.5)*p.duration/DJCue::bins);
        double h=std::min(len*.5,radius*.5);
        s.cells[i]=d.map->read(std::max(at,t-h),std::min(at+len,t+h));
    }
    double window=p.locked?std::min(.081,len/p.beats*.23):std::min(.085,len/12.);
    int n=p.locked?std::min(32,p.beats):16;
    float sum=0;
    for(int i=0;i<n;++i){
        double k=p.locked?std::floor(double(i)*p.beats/n)/p.beats:double(i)/n;
        s.strikes[i]=onset(d,at+k*len,window);
        sum+=s.strikes[i];
    }
    s.pulse=sum/n;
    double h=std::min(.95,len*.25);
    auto before=d.map->read(std::max(0.,at-h),at).full;
    auto after=d.map->read(at,at+h).full;
    auto end=d.map->read(at+len-h,at+len).full;
    auto next=d.map->read(at+len,std::min(d.clip.duration,at+len+h)).full;
    // A significant change at the entrance or exit hints at a new section.
    s.edge=amount(std::max(std::abs(powerDb(before)-powerDb(after)),
        std::abs(powerDb(next)-powerDb(end)))/12.f);
    if(p.locked){
        double bar=len/p.bars,k=(at-d.anchor)/bar;
        float onBar=amount(1.f-float(std::abs(std::remainder(k,1.)))*5);
        s.phrase=onBar*(std::llround(k)%4==0?1.f:.55f);
    }else s.phrase=.45f;
    return s;
}
vector<Side> windows(const DJSet& set,int index,const DJPlan& p,bool incoming){
    auto& d=set.decks[index];
    auto len=incoming?p.lenB:p.lenA;
    auto anchor=incoming?d.start:d.stop-len;
    double limit=set.decks.size()>2?.46f:.92f;
    auto extent=std::max(0.,std::min({d.length()*limit-len,32.,d.length()*.19}));
    float gain=toGain(djGain(set,d));
    vector<Side> sides;
    auto add=[&](double t){
        if(t<d.start-.000001||t+len>d.stop+.000001)return;
        for(auto& q:sides)if(std::abs(t-q.start)<.003)return;
        sides.push_back(describe(d,p,t,incoming,gain));
    };
    add(incoming?p.b:p.a);
    if(p.locked){
        auto bar=len/p.bars;
        int direction=incoming?1:-1;
        double k=(anchor-d.anchor)/bar;
        int first=int(incoming?std::ceil(k-1e-7):std::floor(k+1e-7));
        for(int i=0;i<16;++i){
            double t=d.anchor+(first+i*direction)*bar;
            if(std::abs(t-anchor)>extent+.0001)break;
            add(t);
        }
    }else{
        double step=std::max({.1,extent/12.,std::min(2.,len*.22)});
        for(int i=0;i<=12&&i*step<=extent+.0001;++i){
            double t=anchor+(incoming?1:-1)*i*step;
            // Blend near structural changes or attacks, keeping free time free of stretching.
            auto hit=std::lower_bound(d.hits.begin(),d.hits.end(),t-.15,[](auto& h,double t){return h.t<t;});
            float best=-1;double where=t;
            for(;hit!=d.hits.end()&&hit->t<t+.15;++hit){
                if(std::abs(hit->t-anchor)>extent||(incoming?hit->t<anchor:hit->t>anchor))continue;
                auto score=hit->weight-float(std::abs(hit->t-t))*4;
                if(score>best){best=score;where=hit->t;}
            }
            add(where);
        }
    }
    return sides;
}
DJCue evaluate(const Side& a,const Side& b,DJPlan p,float ref,float cross){
    DJCue q{};
    q.out=a.start;q.in=b.start;q.cross=cross;q.trim=a.trim+b.trim;
    p.swap=clamp(cross*.01f,.001f,.999f);
    float step=0,error=0,run=0,deficit=0,overlap=0,air=0,left=0,right=0,sum=0;
    for(int i=0;i<DJCue::bins;++i){
        float u=(i+.5f)/DJCue::bins,ga=djFader(p,false,u),gb=djFader(p,true,u);
        float wa=a.weight*ga*ga,wb=b.weight*gb*gb;
        float lowA=a.cells[i].low*wa,lowB=b.cells[i].low*wb;
        float ca=a.cells[i].full*wa,cb=b.cells[i].full*wb;
        if(p.style==DJStyle::Bass||p.style==DJStyle::Filter){
            // Approximate the low frequency attenuation, not the phase of a future EQ.
            float h=p.style==DJStyle::Bass?.08f:.46f;
            float x=amount(.5f+.5f*(u-p.swap)/h);
            auto loss=[](float x){return 1.f-std::exp(-4.14465f*x);};
            ca-=std::min(.94f*ca,lowA*loss(x));cb-=std::min(.94f*cb,lowB*loss(1-x));
            lowA*=1-loss(x);lowB*=1-loss(1-x);
        }
        float y=(ca+cb)/ref;
        q.a[i]=powerDb(ca/ref);q.b[i]=powerDb(cb/ref);q.mix[i]=powerDb(y);
        float weight=.5f+ga*gb;
        float t=clamp(q.mix[i],-24.f,18.f);
        if(i)step+=std::min(9.f,std::abs(t-clamp(q.mix[i-1],-24.f,18.f)));
        // A brief gap between hits should count much less than a full drop-out.
        run=t<-11.f?run+1:0;deficit=std::max(deficit,run);
        error+=std::abs(t)*weight;sum+=weight;
        overlap+=amount(4*std::min(lowA,lowB)/ref);
        air+=amount(16*std::min(a.cells[i].high*wa,b.cells[i].high*wb)/ref);
        if(i<10)left+=y;
        if(i>=DJCue::bins-10)right+=y;
    }
    q.delta=powerDb(right*.1f)-powerDb(left*.1f);
    float continuity=std::exp(-.094f*error/sum-.033f*step/DJCue::bins-.039f*std::min(18.f,std::abs(q.delta))-.06f*std::max(0.f,deficit-2));
    float low=amount(1.f-2.7f*overlap/DJCue::bins);
    float sharp=amount(1.f-1.6f*air/DJCue::bins);
    float agree=0,total=0;
    for(size_t i=0;i<a.strikes.size();++i){
        agree+=std::min(a.strikes[i],b.strikes[i]);total+=std::max(a.strikes[i],b.strikes[i]);
    }
    float rhythm=total>.2f?agree/total:.5f;
    if(p.locked)rhythm=.50f*rhythm+.35f*std::sqrt(a.pulse*b.pulse)+.15f*(a.strikes[0]+b.strikes[0])*.5f;
    else rhythm=.4f*rhythm+.3f;
    const float structure=(a.phrase+b.phrase)*.30f+(a.edge+b.edge)*.20f;
    auto keep=std::exp(-q.trim/19.f);
    q.continuity=100*continuity;q.rhythm=100*rhythm;q.bass=100*low;
    q.score=100*amount(.43f*continuity+.13f*low+.04f*sharp+.16f*rhythm+.09f*structure+.15f*keep-
        .045f*std::abs(p.swap-.5f));
    return q;
}
}
DJOptions suggestCues(const DJSet& set,int i){
    auto p=set.plan(i);
    auto& a=set.decks.at(i);auto& b=set.decks.at(i+1);
    if(!a.map||!b.map||p.duration<=0)throw Error(tr("Сначала проанализируйте оба трека","Analyse both tracks first"));
    auto sideA=windows(set,i,p,false),sideB=windows(set,i+1,p,true);
    if(sideA.empty()||sideB.empty())throw Error(tr("Нет доступного участка для перехода","There is no room for a transition"));
    DJOptions result;
    float ref=std::max(1e-12f,.5f*(sideA.front().weight*a.map->reference+sideB.front().weight*b.map->reference));
    float cross=set.links[i].cross;
    result.current=evaluate(sideA.front(),sideB.front(),p,ref,cross);
    vector<DJCue> rows;
    rows.reserve(sideA.size()*sideB.size());
    for(auto& x:sideA)for(auto& y:sideB){
        auto best=evaluate(x,y,p,ref,cross);
        ++result.scanned;
        for(float c:{25.f,37.5f,50.f,62.5f,75.f}){
            if(std::abs(c-cross)<.1f)continue;
            auto next=evaluate(x,y,p,ref,c);++result.scanned;
            if(next.score>best.score+.001f)best=next;
        }
        rows.push_back(best);
    }
    std::stable_sort(rows.begin(),rows.end(),[](auto& x,auto& y){return x.score>y.score;});
    for(auto& q:rows){
        if(result.best.size()==5)break;
        result.best.push_back(q);
    }
    // Even for two very short clips, offer an audible alternative using the same two source regions.
    if(result.best.size()<3)for(float c:{25.f,75.f,50.f}){
        if(std::none_of(result.best.begin(),result.best.end(),[&](auto& r){return std::abs(r.cross-c)<8;}))
            result.best.push_back(evaluate(sideA.front(),sideB.front(),p,ref,c));
        if(result.best.size()==3)break;
    }
    std::stable_sort(result.best.begin(),result.best.end(),[](auto& x,auto& y){return x.score>y.score;});
    return result;
}
int improveCues(DJSet& set,bool keepManual,const Progress& cb){
    int changed=0;
    for(int i=0;i<int(set.links.size());++i){
        auto& link=set.links[i];
        if(!keepManual||(link.out<0&&link.in<0)){
            auto options=suggestCues(set,i);
            if(!options.best.empty()&&options.best.front().score>options.current.score+.05f){
                options.best.front().assign(link);++changed;
            }
        }
        progress(cb,float(i+1)/set.links.size());
    }
    return changed;
}
}
