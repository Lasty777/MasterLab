#include "studio.hpp"
namespace ml::ui {
void HistoryMeter::reset(int sr){
    rate=sr;meter=Meter(sr);report={};right.fill({});cursor=0;
    peakL=peakR=holdL=holdR=peakCue=-90;reduction=correlation=0;resetL=resetR=lastLoud=0;
    hasData=changed=false;lastFFT=0;channels.clear();bandsByDevice.clear();motion.clear();
    frozen=false;traceId=otherId=0;analyzer.configure(sr,analyzer.size(),Analyzer::Hann);
    clearTrace();
}
void HistoryMeter::clearTrace(bool history){
    spectral={};
    a.fill(-160);b.fill(-160);peak.fill(-160);other.fill(-160);traceData=false;
    rawA.fill(-160);rawB.fill(-160);rawOther.fill(-160);
    freshFFT=settling=false;
    if(history){
        levels.fill({});live=interval={};collect=nextLevel=0;
        analyzer.clear();
        resetImage();
    }
    changed=true;lastFFT=0;
}
void HistoryMeter::add(const VisualBlock& z,double time){
    auto hold=[time](float peak,float& value,float& last,double& when){
        peak=toDb(peak);
        value=std::max(value,peak);
        if(peak>=last){last=peak;when=time;}
    };
    hold(z.levels.left,peakL,holdL,resetL);
    hold(z.levels.right,peakR,holdR,resetR);
    peakCue=std::max(peakCue,toDb(z.levels.cue));
    reduction=std::max(reduction,z.levels.reduction);
    for(int i=0;i<z.levels.count;++i){
        auto [it,ok]=channels.try_emplace(z.levels.id[i],-90.f);
        it->second=std::max(it->second,toDb(z.levels.gain[i]));
    }
    for(int i=0;i<z.levels.motion.count;++i){
        auto& m=z.levels.motion.values[i];auto& dest=motion[m.id];
        dest.value=m.output;dest.elapsed+=z.count*80;
        while(dest.elapsed>=rate){
            dest.trace[dest.next]=m.output;
            dest.next=(dest.next+1)%int(dest.trace.size());
            dest.elapsed-=rate;
        }
    }
    for(int i=0;i<z.levels.multi;++i){
        auto& m=z.levels.bands[i];auto& dest=bandsByDevice[m.id];
        for(int j=0;j<4;++j){
            dest.levels[j]=std::max(dest.levels[j],m.levels[j]);
            if(std::abs(m.changes[j])>std::abs(dest.changes[j]))dest.changes[j]=m.changes[j];
        }
    }
    meter.add({z.master.data(),size_t(z.count)});
    for(int i=0;i<z.count;++i) {
        right[cursor]=z.master[i];
        cursor=(cursor+1)%Spectrum::size;
    }
    hasData=true;
    if(frozen||z.source!=traceId||z.other!=otherId)return;
    if(analyzer.push(z,{z.master.data(),size_t(z.count)}))clearTrace(false);
    pendingSamples+=z.count;
    if(z.gotCurve)spectral=z.curve;
    if(z.gotLimiter){
        detectorTime=time;
        auto& current=z.limiting;
        for(auto* value:{&interval.limiter,&live.limiter}){
            value->driven=std::max(value->driven,current.driven);
            value->output=std::max(value->output,current.output);
            value->guard=std::max(value->guard,current.guard);
            value->changeL=std::max(value->changeL,current.changeL);
            value->changeR=std::max(value->changeR,current.changeR);
            value->clip=std::max(value->clip,current.clip);
            value->lift=std::max(value->lift,current.lift);
            value->link=current.link;
        }
    }
    float pre=analyzer.blockPeak(Analyzer::Pre),post=analyzer.blockPeak(Analyzer::Post);
    interval.pre=std::max(interval.pre,pre);interval.post=std::max(interval.post,post);
    interval.gr=std::max(interval.gr,z.gainReduction);
    live.pre=std::max(live.pre,pre);live.post=std::max(live.post,post);
    live.gr=std::max(live.gr,z.gainReduction);
    // 40 visual samples per second, including blocks longer than one bin.
    collect+=z.count*40;
    if(collect>=rate){
        do {
            collect-=rate;
            levels[nextLevel]=interval;nextLevel=(nextLevel+1)%int(levels.size());
            interval={};
            if(collect){interval.pre=pre;interval.post=post;interval.gr=z.gainReduction;if(z.gotLimiter)interval.limiter=z.limiting;}
        }while(collect>=rate);
    }
    traceData=changed=true;
}
void HistoryMeter::update(double clock,float dt,bool eco){
    float delta=dt*22;
    peakCue=std::max(-90.f,peakCue-delta);
    peakL=std::max(-90.f,peakL-delta);peakR=std::max(-90.f,peakR-delta);
    if(clock-resetL>1.3)holdL=std::max(peakL,holdL-delta*.53f);
    if(clock-resetR>1.3)holdR=std::max(peakR,holdR-delta*.53f);
    for(auto& [key,v]:channels)v=std::max(-90.f,v-delta);
    reduction=std::max(0.f,reduction-delta);
    float decay=toGain(-delta);
    if(!frozen){
        live.pre*=decay;live.post*=decay;live.gr=std::max(0.f,live.gr-delta);
        auto& l=live.limiter;l.output*=decay;l.driven*=decay;
        for(auto* v:{&l.changeL,&l.changeR,&l.clip,&l.guard,&l.lift})*v=std::max(0.f,*v-delta*.48f);
    }
    for(auto& [key,v]:bandsByDevice)for(int j=0;j<4;++j){
        v.levels[j]*=decay;
        v.changes[j]=std::copysign(std::max(0.f,std::abs(v.changes[j])-delta),v.changes[j]);
    }
    if(clock-lastLoud>.1) {
        if(auto r=meter.read(false);r.samples!=report.samples){
            if(r.seconds>report.seconds&&int(r.seconds)!=int(report.seconds))r.loudnessRange=meter.read(true).loudnessRange;
            else r.loudnessRange=report.loudnessRange;
            report=r;
        }
        lastLoud=clock;
    }
    if(hasData){
        float l=0,r=0,lr=0;
        for(auto z:right){l+=z.l*z.l;r+=z.r*z.r;lr+=z.l*z.r;}
        correlation=std::lerp(correlation,lr/std::sqrt(std::max(1e-16f,l*r)),1-std::exp(-dt*12));
    }
    // Keep motion continuous on displays that refresh faster than a large FFT.
    auto period=std::max(eco?.061:.014,double(analyzer.size())/(eco?350000.:850000.));
    if(changed&&clock-lastFFT>=period){
        transform(float(std::min(.2,clock-lastFFT)),eco);lastFFT=clock;
    }
    if(!settling||frozen)return;
    static constexpr float attack[]={1000,39,16,6},release[]={1000,5.5f,2.4f,1};
    float up=speed?1-std::exp(-dt*attack[speed]):1;
    float down=speed?1-std::exp(-dt*release[speed]):1;
    float remaining=0;
    auto smooth=[&](float& x,float y){
        x=std::lerp(x,y,y>x?up:down);
        remaining=std::max(remaining,std::abs(x-y));
    };
    for(int i=0;i<bins;++i){
        smooth(b[i],rawB[i]);
        if(showPre||!eco)smooth(a[i],rawA[i]);
        if(otherId)smooth(other[i],rawOther[i]);
    }
    settling=remaining>.04f;
}
void HistoryMeter::resetImage(){
    index=written=pendingSamples=0;tick=0;
    waterfall.resize(480);redrawAll=true;
    accumulating.fill(-160);
    for(auto& col:waterfall)col.fill(-160);
}
void HistoryMeter::setImageSpan(int seconds){
    // Re-bin from the end of the recording, preserving both the unfinished
    // column and unprocessed audio. Integer units are samples * column count.
    if(seconds==spanSec||seconds<6||seconds>48||rate<=0)return;
    const int count=int(waterfall.size()),oldSize=written,end=index,queued=pendingSamples;
    const int64_t oldPeriod=int64_t(rate)*spanSec,oldTail=tick;
    auto old=std::move(waterfall);
    auto tail=accumulating;
    spanSec=seconds;
    resetImage();
    pendingSamples=queued;
    if(!count)return;
    const int64_t period=int64_t(rate)*spanSec,total=oldSize*oldPeriod+oldTail;
    written=int(std::min<int64_t>(count,total/period));tick=total%period;
    auto merge=[&](Column& out,const Column& in){
        for(int j=0;j<bins;++j)out[j]=std::max(out[j],in[j]);
    };
    auto range=[&](Column& out,int64_t a,int64_t b){
        if(a<oldTail)merge(out,tail);
        if(b<=oldTail)return;
        int from=int(std::max<int64_t>(0,a-oldTail)/oldPeriod);
        int to=std::min(oldSize,int((b-oldTail+oldPeriod-1)/oldPeriod));
        for(int i=from;i<to;++i)merge(out,old[(count+end-1-i)%count]);
    };
    if(tick)range(accumulating,0,tick);
    for(int age=0;age<written;++age)range(waterfall[count-1-age],tick+age*period,tick+(age+1)*period);
}
void HistoryMeter::updateImage(const Column& column){
    // Each column spans a fixed amount of audio time. Preserve transient maxima
    // when several spectral frames fall inside one display pixel.
    if(!pendingSamples||waterfall.empty())return;
    const auto columns=int(waterfall.size());
    const int64_t period=int64_t(rate)*spanSec;
    tick+=int64_t(std::exchange(pendingSamples,0))*columns;
    for(int i=0;i<bins;++i)accumulating[i]=std::max(accumulating[i],column[i]);
    if(tick<period)return;
    int64_t steps=tick/period;
    tick%=period;
    if(steps>=columns){redrawAll=true;steps=columns;}
    for(int k=0;k<steps;++k){
        waterfall[index]=k?column:accumulating;
        if(++index==columns)index=0;
        written=std::min(written+1,columns);
    }
    if(tick)accumulating=column;else accumulating.fill(-160);
}
void HistoryMeter::transform(float dt,bool eco){
    changed=false;
    if(!analyzer.filled())return;
    analyzer.compute(fftMode,showPre||!eco);
    Column column;
    for(int i=0;i<bins;++i){
        float k=float(i)/(bins-1),f=freq(std::lerp(viewStart,viewEnd,k));
        rawB[i]=analyzer.level(Analyzer::Post,f);
        column[i]=(viewStart==0&&viewEnd==1)?rawB[i]:analyzer.level(Analyzer::Post,freq(k));
        if(showPre||!eco)rawA[i]=analyzer.level(Analyzer::Pre,f);
        if(otherId)rawOther[i]=analyzer.level(Analyzer::Other,f);
        peak[i]=std::max(rawB[i],peak[i]-(peakHold?0:dt*9.f));
    }
    updateImage(column);
    if(!freshFFT||frozen||speed==0){
        a=rawA;b=rawB;other=rawOther;
    }
    traceData=freshFFT=true;settling=!frozen;
}
void Wave::update(const shared_ptr<Source>& src,int n,double from,double stride){
    seen=ImGui::GetFrameCount();
    if(source.lock()==src&&width==n&&start==from&&step==stride)return;
    source=src;width=n;start=from;step=stride;
    data.resize(n);
    for(int x=0;x<n;++x){
        auto i=std::llround(from+x*stride),j=std::llround(from+(x+1)*stride);
        if(i>j)std::swap(i,j);
        data[x]=src->overview(i,std::max(i+1,j));
    }
}
}
