#include "alignment.hpp"
#include "time_shift.hpp"
#include <signalsmith-linear/fft.h>

namespace ml {
PhaseSignals phaseSignals(Project p,Id ref,Id target,const Paths& paths,Range range,const Progress& cb){
    enableFloatMode();
    auto* a=p.track(ref);auto* b=p.track(target);
    if(!a||!b||a==b)throw Error(tr("Выберите две разные дорожки","Select two different tracks"));
    PhaseSignals data;
    int sr=p.rate;
    data.rate=sr;data.baseMs=a->trackDelay;data.oldMs=b->trackDelay;
    data.basePolarity=a->invert;data.oldPolarity=b->invert;
    data.start=std::max(0.,range.start);
    auto end=range.end>data.start?range.end:std::max(a->end(),b->end());
    double length=std::min(PhaseSignals::limit,end-data.start);
    if(length<.04)throw Error(tr("Нужно хотя бы 40 мс аудио","Select at least 40 ms of audio"));
    data.length=int(frames(length,sr));
    data.padding=int(std::ceil(.25*sr))+32;
    std::set<Id> side;
    for(auto* t:{a,b})for(auto& m:t->fx)if(m.enabled&&m.sidechain)side.insert(m.sidechain);
    for(auto* t:{a,b})for(auto& d:t->macros.modulators)if(d.enabled&&d.wave==ModWave::Follower&&d.source)side.insert(d.source);
    std::erase_if(p.tracks,[&](auto& t){return t.id!=ref&&t.id!=target&&!side.contains(t.id);});
    p.master=Bus{};p.returns={};p.groups.clear();p.loop=false;
    for(auto& t:p.tracks){
        t.output=0;t.trim=0;t.sends={};t.solo=false;t.crossGroup=0;t.trackDelay=0;
        t.mute=t.id!=ref&&t.id!=target;
        t.macros.isolateMotion(true,false,false);
        std::erase_if(t.lanes,[](auto& l){return l.target!=Target::Parameter&&l.target!=Target::Macro;});
        if(t.mute)std::erase_if(t.fx,[](auto& m){return m.type!=Fx::Arp&&m.type!=Fx::Poly;});
        if(!t.frozen)for(const auto& clip:t.clips)
            if(!clip.midi&&!clip.src&&!clip.muted&&!clip.sessionOnly&&clip.start<end+.25&&clip.end()>data.start-2.25)
                throw Error(string(tr("Нет исходника — ","Missing source — "))+clip.name);
    }
    progress(cb,0);
    p.capturePlugins(true);preparePlugins(p,paths,true,true);
    MixGraph graph(p,{},true);
    int count=data.length+2*data.padding;
    vector<Frame> left(count),right(count);
    auto from=frames(data.start,sr)-data.padding;
    auto first=std::max<int64_t>(0,from-sr*2);
    auto finish=from+count+graph.latency();
    ScopeBlock t;t.source=ref;t.other=target;
    AudioBlock out;
    for(auto pos=first;pos<finish;){
        int n=int(std::min<int64_t>(blockMax,finish-pos));
        graph.render(pos,n,out,nullptr,&t);
        if(!out.ok||!t.gotOut||!t.gotOther)throw Error(tr("Не удалось получить сигналы после эффектов","Could not render both post-effect signals"));
        auto capture=[&](auto& dest,auto& src,int lag){
            auto offset=pos-lag-from;
            int lo=int(clamp<int64_t>(-offset,0,n)),hi=int(clamp<int64_t>(count-offset,0,n));
            if(hi>lo)std::copy(src.begin()+lo,src.begin()+hi,dest.begin()+(offset+lo));
        };
        capture(left,t.after,t.lagOut);capture(right,t.overlay,t.lagOther);
        pos+=n;
        if((pos-first)%16384==0)progress(cb,float(pos-first)/(finish-first));
    }
    data.a=Source::fromPCM(std::move(left),sr);
    data.b=Source::fromPCM(std::move(right),sr);
    progress(cb,1);
    return data;
}

double PhaseResult::at(double samples)const{
    if(curve.empty())return 0;
    double x=clamp(samples+margin,0.,double(curve.size()-1));
    int pos=int(std::round(x));
    if(std::abs(x-pos)<1.e-7)return curve[pos];
    constexpr int radius=18;
    double sum=0,norm=0;
    for(int i=std::max(0,pos-radius);i<=std::min(int(curve.size())-1,pos+radius);++i){
        double u=pi*(x-i);
        double w=(.42+.5*std::cos(u/(radius+1))+.08*std::cos(2*u/(radius+1)))*std::sin(u)/u;
        sum+=w*curve[i];norm+=w;
    }
    return clamp(sum/norm,-1.,1.);
}

double PhaseResult::fit(bool fractional)const{
    if(!fractional||std::abs(strongest)+1>=margin)return strongest;
    double lo=strongest-.7,hi=strongest+.7;
    for(int i=0;i<20;++i){
        double x=std::lerp(lo,hi,1./3),y=std::lerp(lo,hi,2./3);
        if(std::abs(at(x))>std::abs(at(y)))hi=y;else lo=x;
    }
    auto best=(lo+hi)*.5;
    return std::abs(best-strongest)<.002||std::abs(at(strongest))>=std::abs(at(best))-1.e-7?strongest:best;
}
namespace {
PhaseChannel strongestComponent(const PhaseSignals& data){
    double energy[2][4]{};
    for(int c=0;c<2;++c){
        auto& src=c?*data.b:*data.a;
        for(int i=0;i<src.count;i+=3){
            auto p=src[i];
            for(int j=0;j<4;++j){
                double x=phaseComponent(p,PhaseChannel(j+1));
                energy[c][j]+=x*x;
            }
        }
    }
    int best=0;
    for(int k=1;k<4;++k)
        if(energy[0][k]*energy[1][k]>energy[0][best]*energy[1][best]*1.18)best=k;
    return PhaseChannel(best+1);
}
}
}

namespace ml {
PhaseResult measurePhase(const PhaseSignals& data,PhaseScan opt,const Progress& cb){
    enableFloatMode();
    int count=data.length,rate=data.rate,base=data.padding;
    if(!data.a||!data.b||count<32||base<2||data.a->count<count+2*base||data.b->count<count+2*base||
        rate<8000||rate>384000)throw Error(tr("Недостаточно данных","Insufficient audio"));
    PhaseResult result;
    result.channel=opt.channel==PhaseChannel::Auto?strongestComponent(data):opt.channel;
    auto channel=result.channel;
    int margin=result.margin=std::min(base,int(std::round(clamp(opt.window,.25,250.)*rate*.001)));
    auto ref=[&](int i){return phaseComponent((*data.a)[base+i],channel);};
    auto mov=[&](int i){return phaseComponent((*data.b)[base+i],channel);};
    // Convolve fixed reference segments with overlapping windows of the
    // moving signal. Both margins are zero in A, so all requested shifts
    // are linear correlations, with a constant comparison duration.
    int n=16384;
    while(n<4*margin+2)n*=2;
    using Bin=std::complex<float>;
    signalsmith::linear::RealFFT<float> fft(n);
    vector<float> x(n),y(n);
    vector<Bin> A(n/2),B(n/2),total(n/2);
    double sum=0,power=0,sumB=0,powerB=0;
    for(int i=0;i<count;++i){
        double u=ref(i),v=mov(i-margin);
        sum+=u;power+=u*u;sumB+=v;powerB+=v*v;
    }
    auto weak=[](){return Error(tr("Слишком тихо. Выберите участок с общей атакой или другой канал.",
                                   "Signal too quiet. Select a shared transient or another channel."));};
    double variance=power-sum*sum/count;
    if(!(variance>count*1.e-12))throw weak();
    double mean=sum/count;
    for(int first=0;first<count;first+=n-2*margin){
        int len=std::min(count-first,n-2*margin);
        std::fill(x.begin()+margin+len,x.end(),0);
        std::fill(y.begin()+2*margin+len,y.end(),0);
        for(int i=0;i<len;++i)x[margin+i]=float(ref(first+i)-mean);
        for(int i=0;i<len+2*margin;++i)y[i]=mov(first+i-margin);
        fft.fft(x.data(),A.data());fft.fft(y.data(),B.data());
        total[0]+=Bin(A[0].real()*B[0].real(),A[0].imag()*B[0].imag());
        for(int i=1;i<n/2;++i)total[i]+=std::conj(A[i])*B[i];
        progress(cb,.92f*(first+len)/count);
    }
    fft.ifft(total.data(),x.data());
    result.curve.resize(2*margin+1);
    double best=0,maxPower=0;
    for(int lag=-margin;lag<=margin;++lag){
        double pv=powerB-sumB*sumB/count;
        maxPower=std::max(maxPower,pv);
        double v=pv>count*1.e-12?x[lag>=0?lag:lag+n]/(n*std::sqrt(variance*pv)):0;
        v=std::isfinite(v)?clamp(v,-1.,1.):0.;
        result.curve[lag+margin]=float(v);
        if(std::abs(v)>best+1.e-6||(std::abs(v)>best-1.e-6&&std::abs(lag)<std::abs(result.strongest))){
            result.strongest=lag;best=std::abs(v);
        }
        double a=mov(lag),b=mov(lag+count);
        sumB+=b-a;powerB+=b*b-a*a;
    }
    if(maxPower<=count*1.e-12)throw weak();
    result.lag=result.fit(opt.fractional);
    result.coefficient=float(result.at(result.lag));
    result.invert=data.basePolarity!=(result.coefficient<0);
    result.delayMs=data.baseMs-result.lag*1000./rate;
    result.outside=std::abs(result.delayMs)>250.000001;
    result.boundary=std::abs(result.strongest)>=margin-1;
    // Reject strongly periodic matches and unrelated material. The user
    // can still see the peaks, audition a proposed offset and edit it.
    int radius=std::max(3,int(rate*.00075));
    for(int i=-margin;i<=margin;++i)if(std::abs(i-result.strongest)>radius)
        result.runnerUp=std::max(result.runnerUp,std::abs(result.curve[i+margin]));
    result.confident=!result.boundary&&!result.outside&&best>.18&&best-result.runnerUp>std::max(.025,best*.045);
    progress(cb,1);
    return result;
}
}

namespace ml {
PhasePreview previewPhase(const PhaseSignals& data,double delay,bool inverted,const Progress& cb){
    PhasePreview mix;
    if(!data.a||!data.b||data.length<1)throw Error(tr("Сначала выполните замер","Measure first"));
    enableFloatMode();
    int n=data.length;
    auto read=[&](const Source& src,double delta,bool flip,const Progress& report){
        TimeShift effect(clamp(delta,-250.,250.)*data.rate*.001);
        vector<Frame> buf(n);
        int start=data.padding+effect.latency();
        float gain=(flip?-.425f:.425f)/std::max(.0001f,src.peak);
        for(int i=0;i<start+n;++i){
            auto pair=effect.tick(src[i]);
            if(i>=start)buf[i-start]=pair*gain;
            if(i%16384==0)progress(report,float(i)/(start+n));
        }
        return buf;
    };
    auto ref=read(*data.a,data.baseMs,data.basePolarity,[&](float v){progress(cb,v*.3f);});
    auto compose=[&](bool after){
        auto sum=read(*data.b,after?delay:data.oldMs,after?inverted:data.oldPolarity,
                   [&](float v){progress(cb,(after?.65f:.30f)+v*.30f);});
        int fade=std::max(1,std::min(n/4,data.rate/200));
        for(int i=0;i<n;++i){
            float g=std::min({1.f,i/float(fade),(n-1-i)/float(fade)});
            sum[i]=(sum[i]+ref[i])*g;
        }
        return Source::fromPCM(std::move(sum),data.rate);
    };
    mix.before=compose(false);mix.after=compose(true);
    progress(cb,1);
    return mix;
}
}
