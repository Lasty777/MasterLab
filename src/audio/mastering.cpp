#include "mastering.hpp"
namespace ml {
Text masterStyleName(MasterStyle style){
    static constexpr Text names[]={
        {"Естественный","Natural"},{"Тёплый","Warm"},{"Разборчивый","Presence"},{"Плотный","Punch"},
        {"Речь","Speech"},{"Только уровень","Level only"},{"Референс","Reference"},{"Смесь референсов","Reference blend"}
    };
    static_assert(int(std::size(names))==int(MasterStyle::Count));
    return names[clamp(int(style),0,int(MasterStyle::Count)-1)];
}
void MasterConfig::preset(MasterStyle kind){
    style=kind;cleanDC=kind!=MasterStyle::Level;
    tone=45;compression=35;center=45;width=100;budget=4;
    switch(style){
    case MasterStyle::Warm:tone=60;compression=42;center=52;width=98;break;
    case MasterStyle::Presence:tone=70;compression=35;center=38;width=104;break;
    case MasterStyle::Punch:tone=60;compression=63;center=68;width=103;budget=5;break;
    case MasterStyle::Speech:tone=75;compression=68;center=65;width=93;target=-16;break;
    case MasterStyle::Level:tone=compression=center=0;break;
    case MasterStyle::Reference:case MasterStyle::Combined:tone=60;break;
    default:break;
    }
}
namespace {
Progress part(const Progress& cb,float start,float end){
    return [=](float f){progress(cb,std::lerp(start,end,clamp(f,0.f,1.f)));};
}
void flatFader(Bus& b){
    b.volume=b.trim=b.pan=0;b.width=1;b.mono=b.invert=false;b.macros.isolateMotion(true,false,false);
    std::erase_if(b.lanes,[](auto& l){return l.target!=Target::Parameter&&l.target!=Target::Macro;});
}
bool independent(const Bus& b,const Slot& m){
    if(m.type==Fx::Plugin||m.sidechain||!m.enabled)return false;
    for(auto& map:b.macros.mappings)if(map.slot==m.id)return false;
    for(auto& l:b.lanes)if(l.slot==m.id)return false;
    return true;
}
bool untouched(const Bus& b){
    return !b.invert&&!b.mono&&!b.bypass&&!b.mute&&b.volume==0&&b.trim==0&&b.pan==0&&b.width==1&&b.lanes.empty()&&b.fx.empty()&&b.macros.modulators.empty();
}
void checkSignal(const Analysis& a){
    if(!a.wet.valid())throw Error(tr("Нужно хотя бы 400 мс слышимого звука","Use at least 400 ms of audible material"));
}
Analysis print(Project p,const Paths& paths,shared_ptr<Source>& dest,const Progress& cb){
    PCMStore cache(paths.cache,p.rate);
    auto a=analyze(std::move(p),paths,{},part(cb,0,.94f),[&](auto x){cache.append(x);});
    checkSignal(a);
    dest=cache.finish(part(cb,.94f,1));return a;
}
void bandStats(MasterStudy& d,const Source& s,const Progress& cb){
    Filter bass;bass.c=Coeff::design(FilterType::LowPass,115,0,.707f,s.rate);
    double l=0,r=0,lr=0,energy=0;
    for(int64_t i=0;i<s.count;++i){
        auto x=s.samples[i],y=bass.next(x);
        l+=y.l*y.l;r+=y.r*y.r;lr+=y.l*y.r;
        energy+=x.l*x.l+x.r*x.r;
        if(!(i&65535))progress(cb,float(double(i)/s.count));
    }
    if(l+r>1.e-6*energy&&l+r>1.e-12){
        d.bassSide=clamp(float(.5-lr/(l+r)),0.f,1.f);
        d.bassCorrelation=clamp(float(lr/std::sqrt(std::max(1.e-24,l*r))),-1.f,1.f);
    }
    vector<float> peaks;
    auto& a=d.raw;
    for(auto& h:a.history)if(h.peak>a.wet.integrated-14)peaks.push_back(h.peak);
    if(!peaks.empty()){
        auto q=peaks.begin()+std::min(peaks.size()-1,peaks.size()*85/100);
        std::nth_element(peaks.begin(),q,peaks.end());d.typicalPeak=*q;
    }else d.typicalPeak=a.wet.truePeak;
    float loud=-160;
    for(size_t i=0;i<d.original.history.size();++i){
        auto& m=d.original.history[i];float v=m.shortTerm>-100?m.shortTerm:m.momentary;
        if(v>loud){d.loudest=i*.1;loud=v;}
    }
    progress(cb,1.f);
}
Slot toneShape(const MasterStudy& s,const MasterConfig& x){
    float amount=x.tone*.01f;
    if(x.style==MasterStyle::Reference||x.style==MasterStyle::Combined){
        auto& reference=x.style==MasterStyle::Reference?s.reference:s.combined;
        if(!reference)throw Error(tr("Сначала выберите измеренный референс в F5","Choose an analyzed reference in F5 first"));
        return matchEqualizer(s.raw,*reference,amount,2,4,36,15400);
    }
    Slot eq(Fx::Graphic);
    auto& db=s.raw.spectrum;
    float strongest=*std::max_element(db.begin(),db.end());
    int occupied=int(std::count_if(db.begin(),db.end(),[&](float v){return v>strongest-45;}));
    for(int i=0;i<20;++i){
        if(db[i]<strongest-55||graphicHz[i]>s.raw.rate*.45f)continue;
        float gain=0;
        // Correct a small part of a persistent local excess. Do not force a
        // narrow-band source or an isolated note towards a flat spectrum.
        if(occupied>=9&&i>=2&&i<18){
            float average=(db[i-2]+2*db[i-1]+2*db[i+1]+db[i+2])/6.f;
            gain=clamp((average-db[i])*.16f,-1.25f,.6f);
        }
        auto around=[&](float hz,float width){
            float distance=std::log2(graphicHz[i]/hz)/width;
            return std::exp(-.5f*distance*distance);
        };
        switch(x.style){
        case MasterStyle::Warm:gain+=1.25f*around(145,1.3f)-.8f*around(7300,1.6f);break;
        case MasterStyle::Presence:gain+=1.2f*around(3300,1.1f)+.6f*around(10500,.8f)-.95f*around(290,.95f);break;
        case MasterStyle::Punch:gain+=1.1f*around(72,.9f)-.65f*around(390,1.1f)+.65f*around(2400,.85f);break;
        case MasterStyle::Speech:gain+=1.25f*around(2700,1)-1.15f*around(235,.9f)-3.f*around(45,.9f);break;
        default:break;
        }
        eq.p[i]=std::round(10*gain*amount)*.1f;
    }
    return eq;
}
Chain design(const MasterStudy& s,const MasterConfig& x){
    Chain fx;
    if(x.cleanDC&&s.raw.wet.dc>.0005f){
        auto& m=fx.emplace_back(Fx::Utility);m.p[4]=1;
    }
    if(x.tone>0){
        auto eq=toneShape(s,x);
        if(std::any_of(eq.p.begin(),eq.p.begin()+20,[](float g){return std::abs(g)>.01f;}))fx.push_back(std::move(eq));
    }
    if(x.center>0&&s.bassSide>.002f){
        auto& m=fx.emplace_back(Fx::Bass);m.p[0]=x.style==MasterStyle::Speech?130:100;
        m.p[1]=std::round(x.center*clamp(.3f+s.bassSide*2.f,.3f,1.f));
    }
    if(x.compression>.01f){
        bool speech=x.style==MasterStyle::Speech,fast=x.style==MasterStyle::Punch;
        float c=x.compression*.01f;
        auto& m=fx.emplace_back(Fx::Comp);
        m.p[0]=clamp(s.typicalPeak-2-c*6,-60.f,-1.f);
        m.p[1]=1+c*(speech?2.f:fast?1.5f:.87f);
        m.p[2]=speech?9.f:fast?31.f:22.f;
        m.p[3]=speech?105.f:fast?92.f:175.f;
        m.p[4]=5;m.p[5]=0;
        if(speech&&s.raw.rate>=16000){
            auto& d=fx.emplace_back(Fx::DeEss);
            d.p[0]=std::min(6400.f,s.raw.rate*.39f);d.p[1]=clamp(s.raw.wet.integrated-7,-50.f,-10.f);d.p[2]=4*c;
        }
    }
    if(x.width!=100&&s.raw.wet.correlation<.99999f){
        auto& m=fx.emplace_back(Fx::Stereo);m.p[0]=x.width;
    }
    for(auto& m:fx)m.assisted=true;
    return fx;
}
}
MasterStudy measureMaster(Project p,const Paths& paths,const Progress& cb){
    progress(cb,0);
    if(p.duration()<.4)throw Error(tr("Добавьте звук в аранжировку","Add audio to the arrangement"));
    if(p.master.mute||p.master.bypass)throw Error(tr("Включите мастер и цепочку эффектов","Enable the master and its processing chain"));
    p.capturePlugins(true);
    MasterStudy result;
    auto& b=p.master;
    auto& tail=result.tail;
    tail.rate=p.rate;static_cast<Timebase&>(tail)=p;
    tail.returns[0].fx.clear();tail.returns[1].fx.clear();
    tail.master=b;tail.master.macros={};
    tail.master.macros.modulators=b.macros.modulators;
    tail.master.macros.isolateMotion(false,true,false);
    // A follower on the master fader listens upstream of all inserts.
    // Re-evaluate the original graph only if the cache cannot reproduce it.
    for(auto& d:tail.master.macros.modulators)if(d.enabled&&d.wave==ModWave::Follower){
        result.full=make_shared<const Project>(p);break;
    }
    std::erase_if(tail.master.lanes,[](auto& l){return l.target==Target::Parameter||l.target==Target::Macro;});
    for(auto& m:b.fx)result.previous.push_back(m.id);
    size_t keep=b.fx.size();
    if(keep&&!b.fx.back().parent&&b.fx.back().type==Fx::Limiter&&independent(b,b.fx.back())){
        result.reuseLimiter=true;
        bool update=b.fx.back().assisted;--keep;
        if(update)while(keep&&!b.fx[keep-1].parent&&b.fx[keep-1].assisted&&independent(b,b.fx[keep-1])){--keep;result.refresh=true;}
    }
    result.keep=int(keep);
    tail.master.fx.erase(tail.master.fx.begin(),tail.master.fx.begin()+keep);
    b.fx.resize(keep);flatFader(b);
    if(p.ref().analysis&&p.ref().analysis->wet.valid())result.reference=*p.ref().analysis;
    int refs=0;
    for(auto& r:p.references)if(r.src&&r.analysis&&r.analysis->wet.valid()&&r.weight>0)++refs;
    if(refs>1)result.combined=referenceTarget(p,true);
    shared_ptr<Source> pre;
    result.raw=print(std::move(p),paths,pre,part(cb,.01f,.69f));
    tail.addTrack("A").clips.push_back(Clip::audio(pre));
    if(untouched(tail.master)){
        result.original=result.raw;result.before=pre;
    }else{
        result.original=print(result.full?*result.full:tail,paths,result.before,part(cb,.69f,.95f));
        result.original.dry=result.raw.dry;
    }
    bandStats(result,*pre,part(cb,.95f,1));
    return result;
}
MasterResult makeMaster(const MasterStudy& s,MasterConfig x,const Paths& paths,const Progress& cb){
    progress(cb,0);
    x.target=clamp(x.target,-36.f,-5.f);x.ceiling=clamp(x.ceiling,-12.f,0.f);
    x.tone=clamp(x.tone,0.f,100.f);x.compression=clamp(x.compression,0.f,100.f);
    x.center=clamp(x.center,0.f,100.f);x.width=clamp(x.width,70.f,130.f);x.budget=clamp(x.budget,0.f,12.f);
    MasterResult r;r.options=x;r.rack=design(s,x);
    if(s.keep+int(r.rack.size())>=maxSlots)throw Error(tr("Не хватает места в мастер-цепи","Not enough space in the master rack"));
    Project mix=s.tail;
    Analysis colored=s.raw;
    if(!r.rack.empty()){
        auto stage=s.tail;flatFader(stage.master);stage.master.fx=r.rack;
        shared_ptr<Source> sound;
        colored=print(std::move(stage),paths,sound,part(cb,0,.38f));
        mix.tracks[0].clips[0]=Clip::audio(std::move(sound));
    }
    mix.master.fx={s.reuseLimiter?s.tail.master.fx.back():Slot(Fx::Limiter)};
    if(s.full){
        auto final=mix.master.fx.front();
        mix=*s.full;
        mix.master.fx.resize(s.keep);
        mix.master.fx.insert(mix.master.fx.end(),r.rack.begin(),r.rack.end());
        mix.master.fx.push_back(std::move(final));
    }
    auto& limiter=mix.master.fx.back();
    limiter.assisted=limiter.enabled=true;limiter.p[4]=1;
    limiter.p[1]=clamp(x.ceiling-std::max(0.f,mix.master.volume+mix.master.trim)-.04f,-12.f,0.f);
    float gain=x.target-colored.wet.integrated-mix.master.volume-mix.master.trim;
    for(int k=0;k<5;++k){
        float maxDrive=clamp(limiter.p[1]+x.budget-colored.wet.truePeak,-24.f,36.f);
        r.drive=limiter.p[0]=clamp(gain,-24.f,maxDrive);
        r.after.reset();
        r.report=print(mix,paths,r.after,part(cb,.38f+k*.124f,.38f+(k+1)*.124f));
        r.iterations=k+1;r.report.dry=s.raw.dry;r.report.ceiling=x.ceiling;
        r.maxReduction=r.report.maxReduction;
        float error=x.target-r.report.wet.integrated;
        float over=r.report.wet.truePeak-x.ceiling;
        r.limited=std::abs(error)>.25f;
        r.over=over>.035f;
        if(k==4||(!r.limited&&!r.over))break;
        if(r.over){
            if(limiter.p[1]<=-12)break;
            limiter.p[1]=std::max(-12.f,limiter.p[1]-over-.07f);
        }else if(std::abs(r.drive-clamp(r.drive+error,-24.f,maxDrive))<.04f)break;
        gain=r.drive+error;
    }
    r.rack.push_back(limiter);
    progress(cb,1);
    return r;
}
void applyMaster(Project& p,const MasterStudy& s,const MasterResult& r){
    auto& fx=p.master.fx;
    if(!r.after||r.rack.empty()||s.previous.size()!=fx.size()||s.keep<0||size_t(s.keep)>fx.size()||
       !std::equal(fx.begin(),fx.end(),s.previous.begin(),[](auto& a,Id b){return a.id==b;}))
        throw Error(tr("Цепочка изменилась. Выполните анализ ещё раз.","Master rack changed. Analyze again."));
    if(r.over)throw Error(tr("Мастер после фейдера превышает потолок. Проверьте автоматизацию уровня или ширины.",
        "Post-fader master exceeds the ceiling. Check level or width automation."));
    Chain updated(fx.begin(),fx.begin()+s.keep);
    updated.insert(updated.end(),r.rack.begin(),r.rack.end());
    fx.swap(updated);
    p.target=r.options.target;p.ceiling=r.options.ceiling;
}
}
