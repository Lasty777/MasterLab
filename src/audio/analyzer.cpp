#include "analyzer.hpp"
#include "dsp.hpp"
#include <signalsmith-linear/fft.h>

namespace ml {
namespace {
using Complex=std::complex<float>;
double coefficient(int win,double x){
    switch(win){
    case Analyzer::BlackmanHarris:
        return .35875-.48829*std::cos(x)+.14128*std::cos(2*x)-.01168*std::cos(3*x);
    case Analyzer::FlatTop:
        return .21557895-.41663158*std::cos(x)+.277263158*std::cos(2*x)-.083578947*std::cos(3*x)+.006947368*std::cos(4*x);
    case Analyzer::Rectangular:return 1.;
    default:return .5-.5*std::cos(x);
    }
}
}
void BandMonitor::apply(std::span<Frame> samples,int sr,float hz,float q){
    if(sr<1000||samples.empty())return;
    bool on=hz>=20&&std::isfinite(hz)&&std::isfinite(q);
    if(!on&&mix<=0)return;
    const float step=1.f/std::max(16,sr/150);
    const float g=on?std::tan(float(pi)*std::min(hz/sr,.465f)):gNow;
    const float k=on?1.f/clamp(q,.4f,14.f):invQ;
    if(mix<=0){gNow=g;invQ=k;stages[0]={};stages[1]={};}
    // TPT band-pass sections avoid unstable poles when sweeping at high Q.
    const float slew=1-std::exp(-600.f/sr);
    for(auto& x:samples){
        mix=clamp(mix+(on?step:-step),0.f,1.f);
        if(mix<=0)break;
        gNow+=(g-gNow)*slew;invQ+=(k-invQ)*slew;
        auto y=stages[1].step(stages[0].step(x,gNow,invQ),gNow,invQ);
        y=x+(y-x)*mix;
        x={clamp(y.l,-1.f,1.f),clamp(y.r,-1.f,1.f)};
    }
}
struct Analyzer::Data {
    struct TraceData {
        vector<Frame> samples;
        vector<float> db;
        DelayLine align;
        float peak{};
    };
    struct Pair {float left{},right{},cross{};};
    std::array<TraceData,3> streams;
    vector<Complex> input,output;
    vector<float> window;
    vector<Pair> field;
    signalsmith::linear::FFT<float> fft;
    int rate{},length{},shape{-1},cursor{},filled{};
    Id source{},other{};
    bool aligned{true};
    void read(int which,int mode){
        auto& stream=streams[which];
        auto& db=stream.db;
        int n=length;
        for(int i=0;i<n;++i){
            auto a=stream.samples[(i+cursor)&(n-1)];
            input[i]=Complex(a.l,a.r)*window[i];
        }
        fft.fft(input.data(),output.data());
        // Unpack two real FFTs from one complex transform. A bin-centred,
        // full scale sine on both channels reads 0 dBFS for every window.
        for(int i=0;i<=n/2;++i){
            auto a=output[i],b=std::conj(output[(n-i)&(n-1)]);
            float scale=i>0&&i<n/2?1.f:.5f;
            Complex left=(a+b)*scale,right=(a-b)*Complex(0,-scale);
            float l=std::norm(left),r=std::norm(right),cross=left.real()*right.real()+left.imag()*right.imag();
            if(which==Post)field[i]={l,r,cross};
            float v;
            switch(mode){
                case Mid:v=.25f*std::norm(left+right);break;
                case Side:v=.25f*std::norm(left-right);break;
                case Left:v=l;break;
                case Right:v=r;break;
                default:v=.5f*(l+r);break;
            }
            db[i]=toDb(std::sqrt(v));
        }
    }
};
Analyzer::Analyzer():p(std::make_unique<Data>()){configure(48000,4096,Hann);}
Analyzer::~Analyzer()=default;
void Analyzer::configure(int rate,int n,int window){
    if(n<1024||n>65536||(n&(n-1)))n=4096;
    if(rate<1)rate=48000;
    auto& d=*p;
    if(rate!=d.rate||n!=d.length){
        d.rate=rate;d.length=n;d.shape=-1;
        d.input.resize(n);d.output.resize(n);d.fft.resize(n);
        d.field.resize(n/2+1);
        for(auto& trace:d.streams){trace.samples.resize(n);trace.db.resize(n/2+1);}
        clear();
    }
    if(d.shape==window)return;
    d.shape=window;d.window.resize(n);
    double sum=0;
    for(int i=0;i<n;++i){
        double w=coefficient(window,i*(2.*pi/n));d.window[i]=float(w);sum+=w;
    }
    for(auto& w:d.window)w*=float(1./sum);
}
void Analyzer::clear(){
    auto& d=*p;
    for(auto& t:d.streams){
        std::fill(t.samples.begin(),t.samples.end(),Frame{});
        std::fill(t.db.begin(),t.db.end(),-160.f);t.align.clear();t.peak=0;
    }
    std::fill(d.field.begin(),d.field.end(),Data::Pair{});
    d.cursor=d.filled=0;
}
bool Analyzer::push(const ScopeBlock& scope,std::span<const Frame> master){
    auto& d=*p;
    const int lag=std::max({scope.lagIn,scope.lagOut,scope.other?scope.lagOther:0});
    std::array<int,3> waits={lag-scope.lagIn,lag-scope.lagOut,scope.other?lag-scope.lagOther:0};
    // Keep an extreme external plug-in latency from exhausting memory on
    // small machines. Report unaligned views instead of hiding the limit.
    d.aligned=*std::max_element(waits.begin(),waits.end())<=d.rate*4;
    if(!d.aligned)waits={};
    bool reset=d.source!=scope.source||d.other!=scope.other;
    d.source=scope.source;d.other=scope.other;
    for(int i=0;i<3;++i)if(d.streams[i].align.size()!=waits[i]){
        d.streams[i].align.resize(waits[i]);reset=true;
    }
    if(reset)clear();
    int count=int(std::min<size_t>(master.size(),blockMax));
    const Frame* signals[]={scope.before.data(),scope.source?scope.after.data():master.data(),scope.overlay.data()};
    for(int ch=0;ch<(scope.other?3:2);++ch){
        auto& t=d.streams[ch];t.peak=0;
        for(int i=0;i<count;++i){
            auto a=signals[ch][i];
            if(!std::isfinite(a.l)||!std::isfinite(a.r))a={};
            auto sample=t.align.tick(a);
            t.peak=std::max(t.peak,sample.peak());
            t.samples[(d.cursor+i)&(d.length-1)]=sample;
        }
    }
    d.cursor=(d.cursor+count)&(d.length-1);
    d.filled=std::min(d.length,d.filled+count);
    return reset;
}
void Analyzer::compute(int mode,bool pre){
    if(pre)p->read(Pre,mode);
    p->read(Post,mode);
    if(p->other)p->read(Other,mode);
}
Frame Analyzer::recent(int age)const{
    if(age<0||age>=p->filled)return {};
    return p->streams[Post].samples[(p->cursor+p->length-1-age)&(p->length-1)];
}
float Analyzer::blockPeak(int trace)const{return p->streams[clamp(trace,0,2)].peak;}
int Analyzer::size()const{return p->length;}
int Analyzer::filled()const{return p->filled;}
bool Analyzer::aligned()const{return p->aligned;}
float Analyzer::level(int trace,float hz,bool smooth)const{
    if(hz<0||hz>p->rate*.5f||trace<0||trace>2)return -160;
    auto& db=p->streams[trace].db;
    float bin=hz*p->length/p->rate;
    int n=p->length/2,i=clamp(int(bin),0,n);
    float v=std::lerp(db[i],db[std::min(n,i+1)],bin-i);
    if(smooth&&bin>32){
        int half=std::max(1,int(bin*.012f));
        for(int k=i-half;k<=std::min(i+half,n);++k)v=std::max(v,db[k]);
    }
    return v;
}
SpectralPeak Analyzer::peak(int trace,float low,float high)const{
    if(trace<0||trace>2)return {};
    int n=p->length/2;
    float factor=float(p->length)/p->rate;
    auto& db=p->streams[trace].db;
    int a=clamp(int(low*factor+.5f),1,n),b=clamp(int(high*factor+.5f),0,n-1);
    if(b<a)return {};
    int k=int(std::max_element(db.begin()+a,db.begin()+b+1)-db.begin());
    if(db[k]<-130)return {};
    float x=db[k-1],y=db[k],z=db[k+1],den=x+z-2*y;
    float diff=den<-.00001f?clamp(.5f*(x-z)/den,-.5f,.5f):0;
    float hz=(k+diff)/factor;
    if(hz<low||hz>high)return {};
    return {hz,y-.25f*(x-z)*diff};
}
vector<LocalPeak> Analyzer::resonances(int trace,int limit,float low,float high)const{
    if(trace<Pre||trace>Other||low>=high||limit<1||!filled())return {};
    return detectPeaks(p->streams[trace].db,float(p->rate)/p->length,limit,low,high);
}
vector<LocalPeak> detectPeaks(std::span<const float> db,float step,int limit,float low,float high){
    if(db.size()<4||step<=0||!std::isfinite(step)||!std::isfinite(low)||!std::isfinite(high)||low>=high||limit<1)return {};
    const int n=int(db.size())-1;
    auto lo=clamp(int(std::floor(low/step)),1,n-1),hi=clamp(int(std::ceil(high/step)),lo,n-1);
    float loudest=*std::max_element(db.begin()+lo,db.begin()+hi+1);
    float threshold=std::max(-102.f,loudest-42);
    vector<LocalPeak> candidates;
    for(int k=lo;k<=hi;++k){
        float a=db[k-1],b=db[k],c=db[k+1];
        if(!(b>=threshold&&b>a&&b>=c))continue;
        float den=a+c-2*b;
        float adj=den<-.00001f?clamp(.5f*(a-c)/den,-.5f,.5f):0;
        float hz=(k+adj)*step;
        if(hz<low||hz>high)continue;
        // The local valleys separate a narrow peak from a broad spectral slope.
        int radius=clamp(k/8,5,280);
        auto edge=[&](int direction,float& width){
            float bottom=b;int last=k;
            for(int j=1;j<=radius;++j){
                int i=k+j*direction;
                if(i<0||i>n||db[i]>b)break;
                if(last==i-direction&&db[i]>=b-3)last=i;
                bottom=std::min(bottom,db[i]);
                if(bottom<b-30&&j>4)break;
            }
            int next=clamp(last+direction,0,n);
            width=std::abs(last-k)+clamp((db[last]-b+3)/std::max(1.e-6f,db[last]-db[next]),0.f,1.f);
            return b-bottom;
        };
        float left=0,right=0;
        float prominence=std::min(edge(-1,left),edge(1,right));
        if(prominence<2.f)continue;
        LocalPeak found;
        found.hz=hz;found.level=b-.25f*(a-c)*adj;
        found.q=clamp(.65f*hz/(step*std::max(1.f,left+right)),.7f,12.f);
        found.prominence=prominence;
        candidates.push_back(found);
    }
    auto score=[](auto& r){return r.level+.55f*std::min(22.f,r.prominence);};
    std::stable_sort(candidates.begin(),candidates.end(),[&](auto& a,auto& b){return score(a)>score(b);});
    vector<LocalPeak> selected;
    for(auto& peak:candidates){
        if(std::none_of(selected.begin(),selected.end(),[&](auto& s){
            return std::abs(peak.hz-s.hz)<std::max(3.1f*step,.045f*std::max(s.hz,peak.hz));
        }))selected.push_back(peak);
        if(int(selected.size())>=std::min(limit,128))break;
    }
    return selected;
}
StereoBand Analyzer::stereo(float low,float high)const{
    int n=p->length/2;
    float factor=float(p->length)/p->rate;
    int a=clamp(int(low*factor+.5f),0,n+1),b=clamp(int(high*factor+.5f),0,n);
    double l=0,r=0,x=0;
    for(int i=a;i<=b;++i){auto& v=p->field[i];l+=v.left;r+=v.right;x+=v.cross;}
    double sum=l+r;
    if(sum<1.e-14)return {};
    return {clamp(float(x/std::sqrt(std::max(l*r,1e-26))),-1.f,1.f),
            clamp(float(.5-x/sum),0.f,1.f),toDb(float(std::sqrt(sum*.5)))};
}
}
