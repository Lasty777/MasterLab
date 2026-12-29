#include "meter.hpp"

namespace ml {
InterSample::InterSample(){
    // Three fractional phases plus the original sample, Blackman-windowed sinc.
    for(int p=0;p<3;++p){
        double sum=0;
        for(int j=0;j<taps;++j){
            double x=j-delay+.25*(p+1);
            double w=.42+.5*std::cos(pi*x/delay)+.08*std::cos(2*pi*x/delay);
            double k=w*std::sin(pi*x)/(pi*x);
            kernel[p][j]=float(k);sum+=k;
        }
        for(auto& k:kernel[p]) k/=float(sum);
    }
}
KWeighting::KWeighting(int rate){
    // BS.1770 K weighting, bilinear transform for the actual project rate.
    const double k=std::tan(pi*1681.974450955533/rate),q=.7071752369554196;
    const double h=std::pow(10.,3.999843853973347/20.),b=std::pow(h,.4996667741545416);
    const double norm=1/(1+k/q+k*k);
    shelf={(h+b*k/q+k*k)*norm,2*(k*k-h)*norm,(h-b*k/q+k*k)*norm,
           2*(k*k-1)*norm,(1-k/q+k*k)*norm};
    const double u=std::tan(pi*38.13547087602444/rate),v=.5003270373238773;
    const double n=1/(1+u/v+u*u);
    hp={1,-2,1,2*(u*u-1)*n,(1-u/v+u*u)*n};
}
Meter::Meter(int sampleRate,bool keep):weight(sampleRate),rate(sampleRate),tick(std::max(1,(sampleRate+5)/10)),keepHistory(keep) {
    if(keepHistory)trace.reserve(1024);
}
void Meter::step(double mean,bool padding){
    rolling[ticks%30]=mean;++ticks;
    double m=0,s=0;
    for(int i=0;i<30;++i) {
        auto z=rolling[(ticks+29-i)%30];s+=z;if(i<4)m+=z;
    }
    m/=4;s/=30;
    if(!padding){
        moment=float(toLU(m));shortLu=float(toLU(s));
        if(ticks>=4){
            maxM=std::max(maxM,moment);
            if(moment>=-70)blocks.add(m);
        }
        if(ticks>=30)maxS=std::max(maxS,shortLu);
        if(keepHistory)point();
    }
    if(ticks>=30&&toLU(s)>=-70)shortBlocks.add(s);
    // Avoid drift at rates whose 100 ms hop is not an integer frame count.
    tick=std::max(1,int(((ticks+1)*rate+5)/10-(ticks*rate+5)/10));
}
void Meter::point(){
    double n=double(samples-prior.count);
    if(n<=0)return;
    const auto ll=std::max(0.,sumLL-prior.ll),rr=std::max(0.,sumRR-prior.rr);
    HistoryPoint p{moment,shortLu,toDb(intervalPeak)};
    p.peakQuarter=intervalAt;p.overs=uint32_t(overs-prior.overs);
    p.samplePeak=toDb(sampleMax);p.sampleFrame=sampleFrame;
    p.rms=toDb(float(std::sqrt((ll+rr)*.5/n)));
    p.correlation=float(clamp((sumLR-prior.lr)/std::sqrt(std::max(1.e-28,ll*rr)),-1.,1.));
    p.dcL=float((sumL-prior.l)/n);p.dcR=float((sumR-prior.r)/n);
    p.dc=std::max(std::abs(p.dcL),std::abs(p.dcR));
    p.balance=float(clamp(10.*std::log10(std::max(rr,1.e-20)/std::max(ll,1.e-20)),-120.,120.));
    trace.push_back(p);
    prior={sumL,sumR,sumLL,sumRR,sumLR,samples,overs};
    sampleMax=intervalPeak=0;intervalAt=samples*4;
}
void Meter::measured(float peak,uint64_t quarter){
    if(peak>tpMax){tpMax=peak;tpAt=quarter;}
    if(!keepHistory)return;
    // Interpolation has a 12-sample look-ahead. Attribute late results to
    // the true interval even when the next 100 ms bin has already started.
    if(quarter<prior.count*4&&!trace.empty()){
        if(peak>0){
            auto& prev=trace.back();
            auto level=toDb(peak);
            if(level>prev.peak){prev.peak=level;prev.peakQuarter=quarter;}
        }
    }else if(peak>intervalPeak){intervalPeak=peak;intervalAt=quarter;}
}
void Meter::intersample(Frame x,uint64_t at){
    int phase{};
    float value=tp.peak(x,&phase);
    auto when=at<InterSample::delay?0:(at-InterSample::delay)*4+phase;
    if(samples&&at>samples)when=std::min(when,4*samples-1);
    measured(value,when);
}
void Meter::add(std::span<const Frame> signal) {
    for(auto x:signal){
        double l=x.l,r=x.r;
        sumL+=l;sumR+=r;sumLL+=l*l;sumRR+=r*r;sumLR+=l*r;
        sumWeighted+=weight.energy(x);
        lMax=std::max(lMax,std::abs(x.l));rMax=std::max(rMax,std::abs(x.r));
        float raw=x.peak();
        if(raw>sampleMax){sampleMax=raw;sampleFrame=samples;}
        measured(raw,samples*4);
        intersample(x,samples);
        if(raw>=1)++overs;
        ++samples;
        if(++counter==tick){step(sumWeighted/tick);counter=0;sumWeighted=0;}
    }
}
// Ordered one-LU bins only index the original powers. Boundary comparisons,
// relative gating and percentiles still use the full unquantized values.
void Meter::LoudnessPool::add(double power){
    if(!std::isfinite(power)||power<=0)return;
    auto& bin=bins[int(std::floor(toLU(power)))];
    bin.powers.push_back(power);
    bin.sum+=power;bin.lo=std::min(bin.lo,power);bin.hi=std::max(bin.hi,power);
    sum+=power;++count;
}
size_t Meter::LoudnessPool::Bin::above(double gate)const{
    if(hi<gate)return 0;
    if(lo>=gate)return powers.size();
    return size_t(std::count_if(powers.begin(),powers.end(),[gate](double v){return v>=gate;}));
}
double Meter::LoudnessPool::Bin::at(double gate,size_t index)const{
    if(lo==hi)return lo;
    vector<double> selected;
    if(lo>=gate)selected=powers;
    else{
        selected.reserve(powers.size());
        for(double v:powers)if(v>=gate)selected.push_back(v);
    }
    if(index>=selected.size())return hi;
    std::nth_element(selected.begin(),selected.begin()+index,selected.end());
    return selected[index];
}
double Meter::LoudnessPool::integrated()const{
    double gate=mean()*.1,total=0;
    size_t kept=0;
    for(const auto& [key,bin]:bins){
        if(bin.hi<gate)continue;
        if(bin.lo>=gate){total+=bin.sum;kept+=bin.powers.size();}
        else for(auto power:bin.powers)if(power>=gate){total+=power;++kept;}
    }
    return kept?total/double(kept):0.;
}
float Meter::LoudnessPool::range()const{
    if(count<2)return 0;
    double gate=mean()*.01;
    size_t kept=0;
    for(const auto& [key,bin]:bins)kept+=bin.above(gate);
    if(kept<2)return 0;
    auto at=[&](double p){
        auto index=size_t(std::llround(p*(kept-1)));
        for(const auto& [key,bin]:bins){
            auto n=bin.above(gate);
            if(index<n)return toLU(bin.at(gate,index));
            index-=n;
        }
        return -160.;
    };
    return float(at(.95)-at(.10));
}
Report Meter::read(bool includeRange) const {
    Report r;
    r.samples=samples;r.seconds=double(samples)/rate;r.overs=overs;r.peakQuarter=tpAt;
    if(samples==0)return r;
    r.integrated=float(toLU(blocks.integrated()));
    r.shortTerm=shortLu;r.momentary=moment;r.maxShort=maxS;r.maxMomentary=maxM;
    r.truePeak=toDb(tpMax);r.samplePeak=toDb(std::max(lMax,rMax));
    r.peakL=toDb(lMax);r.peakR=toDb(rMax);
    r.rms=toDb(float(std::sqrt((sumLL+sumRR)/(2*samples))));
    r.crest=r.samplePeak-r.rms;
    r.correlation=float(clamp(sumLR/std::sqrt(std::max(1.e-28,sumLL*sumRR)),-1.,1.));
    r.dc=float(std::max(std::abs(sumL),std::abs(sumR))/samples);
    if(includeRange)r.loudnessRange=shortBlocks.range();
    return r;
}
Report Meter::finish(vector<HistoryPoint>* historyOut) const & {
    return Meter(*this).finish(historyOut);
}
Report Meter::finish(vector<HistoryPoint>* historyOut) && {
    for(int i=0;i<24;++i)intersample({},samples+i);
    if(historyOut){
        if(keepHistory&&counter){
            // Preserve a partial final interval for diagnostics only.
            // Integrated loudness uses complete blocks.
            double m=sumWeighted/tick,s=m;
            for(int i=0;i<29;++i){
                auto x=rolling[(ticks+29-i)%30];
                if(i<3)m+=x;
                s+=x;
            }
            auto mBefore=std::exchange(moment,float(toLU(m/4)));
            auto sBefore=std::exchange(shortLu,float(toLU(s/30)));
            point();
            moment=mBefore;shortLu=sBefore;
        }
        *historyOut=std::move(trace);
    }
    if(counter)step(sumWeighted/tick,true);
    for(int i=0;i<15;++i)step(0,true);
    return read(true);
}

Spectrum::Spectrum() {
    values.fill(-160);
    for(int i=0;i<size;++i){
        window[i]=float(.5-.5*std::cos(2.*pi*i/size));
        int b=0;
        for(int bit=1;bit<size;bit<<=1)b=(b<<1)|int((i&bit)!=0);
        reverse[i]=b;
    }
    for(int i=0;i<size/2;++i) factors[i]=std::polar(1.f,float(-2*pi*i/size));
}
void Spectrum::transform(){
    for(int n=2;n<=size;n*=2) {
        for(int i=0;i<size;i+=n)for(int j=0;j<n/2;++j){
            auto a=data[i+j],b=data[i+j+n/2]*factors[j*(size/n)];
            data[i+j]=a+b;data[i+j+n/2]=a-b;
        }
    }
}
void Spectrum::compute(std::span<const Frame> signal,int mode) {
    int count=int(std::min<size_t>(signal.size(),size));
    for(int i=0;i<size;++i) {
        auto x=i<count?signal[signal.size()-count+i]:Frame{};
        if(mode==1)x={x.mid(),0};
        if(mode==2)x={x.side(),0};
        data[reverse[i]]={x.l*window[i],x.r*window[i]};
    }
    transform();
    constexpr float scale=4.f/size;
    for(int i=0;i<bins;++i) {
        auto a=std::norm(data[i]),b=std::norm(data[(size-i)%size]);
        float mag=std::sqrt((a+b)*(mode?.5f:.25f))*scale;
        values[i]=toDb(mag);
    }
}
float Spectrum::value(float freq,int rate) const {
    float idx=clamp(freq*size/rate,0.f,float(bins-1));
    int low=int(idx);
    float value=std::lerp(values[low],values[std::min(bins-1,low+1)],idx-low);
    if(idx>32) {
        int half=std::max(1,int(idx*.015f));
        for(int k=low-half;k<=std::min(bins-1,low+half);++k)value=std::max(value,values[k]);
    }
    return value;
}
}
