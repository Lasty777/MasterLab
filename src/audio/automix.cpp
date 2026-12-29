#include "automix.hpp"
#include "render.hpp"

namespace ml {
namespace {
double adjustedTempo(double bpm,double reference){
    if(bpm<=0||reference<=0)return bpm;
    if(bpm*1.6<reference&&bpm*2<=320)bpm*=2;
    else if(bpm>reference*1.6&&bpm/2>=30)bpm*=.5;
    return bpm;
}
int harmonicDistance(const DJDeck& a,const DJDeck& b){
    int d=std::abs(a.wheel()-b.wheel());return std::min(d,12-d);
}
// Search bar-aligned points near the edge. Prefer a phrase boundary, a
// pronounced downbeat and a short trim over an arbitrary late percussion hit.
double cue(const DJDeck& d,double first,double last,double bar,bool intro){
    double center=intro?first:last;
    double raw=(center-d.anchor)/bar;
    int start=int(intro?std::ceil(raw-.012):std::floor(raw+.012));
    double best=1e9,t=center;
    for(int i=0;i<8;++i){
        int index=start+(intro?i:-i);
        double at=d.anchor+index*bar;
        if(at<first-.025||at>last+.025)continue;
        float attack=0;
        auto hit=std::lower_bound(d.hits.begin(),d.hits.end(),at-.04,[](const DJDeck::Hit& hit,double time){return hit.t<time;});
        if(hit!=d.hits.end()&&hit->t<=at+.07)attack=std::min(5.f,hit->weight+hit->bass);
        double cost=i*.45+(index%8==0?0:index%4==0?.45:1.)-attack*.22;
        if(cost<best){best=cost;t=at;}
    }
    return clamp(t,first,last);
}
}
float deckAffinity(const DJDeck& a,const DJDeck& b){
    double delta=(!a.bpm||!b.bpm)?.12:std::abs(std::log2(adjustedTempo(b.bpm,a.bpm)/a.bpm));
    double fifths=(a.key<0||b.key<0)?2:harmonicDistance(a,b);
    double key=(fifths==0?1.:fifths==1?.86:fifths==2?.54:.17);
    return float(100*(.52*std::exp(-delta*5.7)+.33*key+.15*std::exp(-std::abs(a.lufs-b.lufs)/7)));
}
double DJPlan::clock(double k)const{
    if(!locked||!beats)return duration*clamp(k,0.,1.);
    k=clamp(k,0.,double(beats));
    // Integral of a linear tempo ramp, inverted without cancellation when
    // both decks are at the same BPM. Both warp maps share this exact clock.
    return 120*k/(bpmA+std::sqrt(std::max(0.,bpmA*bpmA+120*(bpmB-bpmA)*k/duration)));
}
double DJPlan::progressAt(double time)const{
    double x=clamp(time/duration,0.,1.);
    return locked?(bpmA*x+.5*(bpmB-bpmA)*x*x)/(.5*(bpmA+bpmB)):x;
}
DJPlan planDJ(const DJDeck& a,const DJDeck& b,DJLink settings,float limit){
    DJPlan p;
    limit=clamp(limit,.2f,.96f);
    p.meter=clamp(settings.meter,2,7);
    p.bpmA=a.bpm;p.bpmB=adjustedTempo(b.bpm,a.bpm);
    p.swap=clamp(settings.cross,.1f,99.9f)*.01f;p.frequency=clamp(settings.frequency,60.f,400.f);
    bool beats=p.bpmA>0&&p.bpmB>0&&settings.speed!=DJSpeed::Free;
    if(settings.speed==DJSpeed::Smart){
        bool sure=(a.confidence>=.33f||a.bpm!=a.detected)&&(b.confidence>=.33f||b.bpm!=b.detected);
        beats=beats&&sure&&std::abs(std::log2(std::max(1.,p.bpmA)/std::max(1.,p.bpmB)))<=.21;
    }
    if(beats){
        double barA=60.*p.meter/p.bpmA,barB=60.*p.meter/p.bpmB;
        int bars=clamp(settings.bars,1,64);
        int fit=int(std::floor(std::min(a.length()/barA,b.length()/barB)*limit));
        while(bars>fit&&bars>0)bars/=2;
        if(bars){
            p.locked=true;p.bars=bars;p.beats=bars*p.meter;
            p.lenA=barA*bars;p.lenB=barB*bars;
            p.duration=p.beats*120./(p.bpmA+p.bpmB);
            p.a=cue(a,a.stop-a.length()*limit,a.stop-p.lenA,barA,false);
            p.b=cue(b,b.start,b.start+b.length()*limit-p.lenB,barB,true);
        }
    }
    if(!p.locked){
        p.duration=p.lenA=p.lenB=std::min({double(clamp(settings.seconds,.1f,120.f)),a.length()*limit,b.length()*limit});
        p.a=a.stop-p.duration;p.b=b.start;
    }
    if(settings.out>=0)p.a=clamp(settings.out,a.stop-a.length()*limit,a.stop-p.lenA);
    if(settings.in>=0)p.b=clamp(settings.in,b.start,b.start+b.length()*limit-p.lenB);
    p.style=settings.style;
    if(p.style==DJStyle::Smart){
        bool different=a.key>=0&&b.key>=0&&harmonicDistance(a,b)>2;
        p.style=p.locked?(different?DJStyle::Filter:DJStyle::Bass):DJStyle::Blend;
    }
    return p;
}
void DJSet::syncLinks(){
    links.resize(decks.empty()?0:decks.size()-1);
}
DJPlan DJSet::plan(size_t i)const{
    return planDJ(decks.at(i),decks.at(i+1),links.at(i),decks.size()>2?.46f:.92f);
}
void DJSet::organize(){
    if(decks.size()<3)return;
    for(size_t i=0;i+2<decks.size();++i){
        size_t next=i+1;
        for(size_t j=i+2;j<decks.size();++j)
            if(deckAffinity(decks[i],decks[j])>deckAffinity(decks[i],decks[next]))next=j;
        std::swap(decks[i+1],decks[next]);
    }
    for(auto& link:links)link.in=link.out=-1;
}
float djGain(const DJSet& playlist,const DJDeck& deck){
    if(!playlist.match)return deck.clip.gain;
    auto target=clamp(playlist.level,-30.f,-6.f);
    return clamp(std::min(target-deck.lufs,-1.5f-deck.peak),-30.f,12.f);
}
float djFader(const DJPlan& p,bool incoming,double phase){
    double x=p.style==DJStyle::Cut?clamp(.5+(phase-p.swap)*14,0.,1.):
        phase<=p.swap?.5*phase/p.swap:.5+.5*(phase-p.swap)/(1.-p.swap);
    return float(std::sin(.5*pi*(incoming?x:1-x)));
}
namespace {
void crossLane(Track& t,const DJPlan& p,double start,bool incoming){
    Lane* gain=t.lane(Target::Volume,0,0,true);
    for(int j=0;j<=96;++j){
        double phase=j/96.;
        float g=djFader(p,incoming,phase);
        gain->set(start+phase*p.duration,clamp(toDb(g),-100.f,0.f),1e-8);
    }
    if(p.style==DJStyle::Bass||p.style==DJStyle::Filter){
        auto& fx=t.fx.emplace_back(Fx::Eq);
        for(int j=1;j<bands;++j)fx.p[j*6+5]=0;
        fx.p[0]=p.frequency;
        bool shelf=p.style==DJStyle::Bass;
        auto* lane=t.lane(Target::Parameter,fx.id,shelf?1:0,true);
        if(!shelf){fx.p[0]=20;fx.p[3]=int(FilterType::HighPass);}
        float a=shelf?-18.f:880.f,b=shelf?0.f:20.f;
        if(!incoming)std::swap(a,b);
        auto at=[&](double v){return start+p.duration*clamp(v,0.,1.);};
        float width=shelf?.08f:.46f;
        double low=at(p.swap-width),high=at(p.swap+width);
        lane->set(low,a);lane->set(high,b);
        lane->points.edit()[0].bend=shelf?0.f:(incoming?-.89f:.89f);
    }
    if(!incoming&&p.style==DJStyle::Echo){
        auto& fx=t.fx.emplace_back(Fx::Delay);
        fx.p[0]=p.bpmA>0?float(45000./p.bpmA):380.f;fx.p[1]=44;fx.p[2]=5600;fx.p[3]=68;
        int index=0;
        auto& link=t.mapMacro(index,fx.id,-1);
        t.macros.dials[index].name=tr("Эхо","Echo");
        link.low=0;link.high=83;
        auto* lane=t.lane(Target::Macro,0,index,true);
        lane->set(start,0);lane->set(start+p.duration*p.swap,40);lane->set(start+p.duration,100);
        lane->points.edit().front().bend=.52f;
    }
}
Clip part(const DJDeck& deck,double from,double to,double start,float gain){
    const auto& c=deck.clip;
    Clip clip=c.section(c.start+from,c.start+to,120.);
    clip.start=start;clip.muted=clip.sessionOnly=false;
    clip.fadeIn=clip.fadeOut=0;clip.bothCurves(Curve::Smooth);
    clip.gain=gain;clip.scene=-1;
    return clip;
}
bool warpNeeded(const DJPlan& p){
    return p.locked&&std::abs(p.bpmA-p.bpmB)>.0001;
}
Clip transition(const DJDeck& d,const DJPlan& p,bool incoming,float gain,double start,double pad,
                const Paths& paths,const Path& folder,const Progress& cb){
    double span=incoming?p.lenB:p.lenA;
    double from=incoming?p.b:p.a-pad;
    auto c=part(d,from,from+span+pad,start,gain);
    // Analyse the audible source. Pre-existing Warp metadata describes an
    // earlier edit, while these markers are relative to the rendered clip.
    c.warp.reset();c.tuning.reset();
    auto map=makeWarp(c,120.);
    map.follow=false;map.beats=2*(pad+p.duration);
    double lead=incoming?0:pad;
    for(int i=0;i<=p.beats;++i){
        double at=lead+span*i/p.beats;
        double dest=lead+p.clock(i);
        if(at<.001||at>=c.duration-.001)continue;
        map.markers.push_back({at*c.speed,dest*2});
    }
    fs::create_directories(folder);
    auto result=applyWarp(c,std::move(map),120.,paths,folder,cb);
    if(incoming)result.fadeOut=float(pad);else result.fadeIn=float(pad);
    return result;
}
}
}

namespace ml {
DJResult mixDJ(const DJSet& playlist,const Paths& paths,Path folder,const Progress& cb,int preview){
    int n=int(playlist.decks.size());
    if(n<2||n>maxDecks||int(playlist.links.size())!=n-1||preview>=n-1)
        throw Error(tr("Добавьте как минимум два трека","Add at least two tracks"));
    int first=preview<0?0:preview,stop=preview<0?n:preview+2;
    vector<DJPlan> plans;
    for(int i=first;i<stop-1;++i)plans.push_back(playlist.plan(i));
    DJResult result;
    result.tempo=playlist.decks[first].bpm;
    struct Created {
        Path dir;
        bool keep{};
        ~Created(){
            if(keep||dir.empty())return;
            std::error_code ec;
            for(fs::directory_iterator it(dir,ec),end;!ec&&it!=end;it.increment(ec)){
                if(it->path().extension()==".wav"&&it->is_regular_file(ec))fs::remove(it->path(),ec);
            }
            fs::remove(dir,ec);
        }
    } created;
    if(std::any_of(plans.begin(),plans.end(),warpNeeded)){
        fs::create_directories(folder);
        folder/=("AutoMix-"+std::to_string(newId()));
        if(!fs::create_directory(folder))throw Error(tr("Нет папки для перехода","Unable to stage the transition"));
        created.dir=folder;
    }
    double position=0;
    for(int k=first;k<stop;++k){
        int i=k-first;
        auto& deck=playlist.decks[k];
        auto* incoming=k>first?&plans[i-1]:nullptr;
        auto* outgoing=k+1<stop?&plans[i]:nullptr;
        double start=incoming?incoming->b:playlist.skip?std::max(0.,deck.start-.12):0;
        double end=outgoing?outgoing->a+outgoing->lenA:playlist.skip?std::min(deck.stop+.12,deck.clip.duration):deck.clip.duration;
        if(preview>=0){
            if(outgoing)start=std::max(start,outgoing->a-3.);
            if(incoming)end=std::min(end,incoming->b+incoming->lenB+3.);
        }
        auto& t=result.tracks.emplace_back();
        t.name=fmt("%02d   ",k+1)+deck.clip.name;t.color=(k%2==0?0:1);
        float gain=djGain(playlist,deck);
        auto stage=[&](float v){progress(cb,(i+v)/float(stop-first));};
        bool left=incoming&&warpNeeded(*incoming);
        bool right=outgoing&&warpNeeded(*outgoing);
        double x0=left?incoming->b+incoming->lenB:start;
        double x1=right?outgoing->a:end;
        if(x1<=x0||end>deck.clip.duration+.0001)
            throw Error(tr("Переходы перекрываются. Уменьшите число тактов.","Overlapping transitions. Reduce the bar count."));
        double pad=std::min(.12,(x1-x0)*.25);
        if(pad<.01)pad=0;
        if(incoming)crossLane(t,*incoming,position,true);
        if(left)t.clips.push_back(transition(deck,*incoming,true,gain,position,pad,paths,folder,[&](float v){stage(v*.48f);}));
        double bodyStart=position+(left?incoming->duration:0.);
        double bodyEnd=bodyStart+(x1-x0);
        auto body=part(deck,x0,x1,bodyStart,gain);
        if(left)body.fadeIn=float(pad);
        if(right)body.fadeOut=float(pad);
        if(!incoming)body.fadeIn=std::min(.008f,float(body.duration*.1));
        if(!outgoing)body.fadeOut=std::min(.015f,float(body.duration*.1));
        t.clips.push_back(std::move(body));
        if(right)t.clips.push_back(transition(deck,*outgoing,false,gain,bodyEnd-pad,pad,paths,folder,[&](float v){stage(.49f+.50f*v);}));
        if(outgoing){
            position=right?bodyEnd:bodyEnd-outgoing->duration;
            crossLane(t,*outgoing,position,false);
            if(playlist.markers)result.markers.push_back({position,deck.clip.name+" → "+playlist.decks[k+1].clip.name});
            if(k==first)result.start=position;
        }
        result.end=std::max(result.end,t.end());
        stage(1);
    }
    progress(cb,1.f);
    created.keep=preview<0;
    return result;
}
void insertDJ(Project& doc,DJResult result,const DJSet& settings,double where){
    if(doc.tracks.size()+result.tracks.size()>maxTracks)
        throw Error(tr("Слишком много дорожек в проекте","Track limit exceeded"));
    where=std::max(0.,where);
    if(!doc.tempoMap&&doc.duration()<=.001&&result.tempo>0)doc.bpm=clamp(result.tempo,30.,320.);
    Id group=0;
    if(doc.groups.size()<maxGroups)group=doc.addGroup("AutoMix").id;
    if(settings.mute)for(auto& d:settings.decks){
        auto [t,clip]=doc.find(d.clip.id);
        if(t&&clip&&!t->frozen&&!clip->midi&&clip->src&&
           (clip->src==d.clip.src||(!clip->file.empty()&&clip->file==d.clip.file&&clip->stream==d.clip.stream)))clip->muted=true;
    }
    for(auto& t:result.tracks){
        for(auto& clip:t.clips)clip.start+=where;
        for(auto& lane:t.lanes)for(auto& point:lane.points.edit())point.t+=where;
        t.output=group;
        doc.tracks.push_back(std::move(t));
    }
    for(auto& m:result.markers){m.time+=where;doc.markers.push_back(std::move(m));}
    std::stable_sort(doc.markers.begin(),doc.markers.end(),[](auto& a,auto& b){return a.time<b.time;});
}
}
