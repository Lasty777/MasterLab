#include "field_scan.hpp"
#include <signalsmith-linear/fft.h>
namespace ml {
using FieldComplex=std::complex<float>;
struct FieldScan::Data {
    struct Bin {
        double left{},right{},cross{};
        float high{};
        int64_t center{};
    };
    shared_ptr<FieldReport> result=make_shared<FieldReport>();
    FieldReport::Stats partial;
    signalsmith::linear::FFT<float> fft;
    vector<Frame> ring;
    vector<float> weights;
    vector<FieldComplex> input,output;
    vector<Bin> bins;
    int n{},cursor{},hop{};
    int64_t clock{};
    bool done{};
    explicit Data(int rate){
        result->rate=clamp(rate,8000,384000);
        n=4096;
        while(n<32768&&n<result->rate*.14)n*=2;
        result->fftSize=n;hop=n/4;
        ring.resize(n);weights.resize(n);
        bins.resize(n/2+1);input.resize(n);output.resize(n);fft.resize(n);
        for(int i=0;i<n;++i)weights[i]=float(.5-.5*std::cos(2*pi*i/n));
    }
    void frame(){
        for(int i=0;i<n;++i){
            auto a=ring[(cursor+i)&(n-1)];
            input[i]=FieldComplex(a.l,a.r)*weights[i];
        }
        // Unpack two real signals. Periodic Hann at one-quarter hops has
        // a constant squared-window sum of 1.5, including the padded ends.
        fft.fft(input.data(),output.data());
        ++result->windows;
        for(int i=0;i<=n/2;++i){
            auto a=output[i],b=std::conj(output[(n-i)&(n-1)]);
            auto l=(a+b)*.5f,r=(a-b)*FieldComplex(0,-.5f);
            float ll=std::norm(l),rr=std::norm(r);
            auto& bin=bins[i];
            bin.left+=ll;bin.right+=rr;
            bin.cross+=l.real()*r.real()+l.imag()*r.imag();
            if(ll+rr>bin.high){
                bin.high=ll+rr;
                bin.center=clock-n/2;
            }
        }
    }
    void feed(Frame sample){
        ring[cursor]=sample;
        cursor=(cursor+1)&(n-1);
        ++clock;
        if((cursor&(hop-1))==0)frame();
    }
    void closeSlice(){
        if(!partial.count)return;
        if(partial.validPair()&&partial.rms()>3.16227766e-4f&&partial.correlation()<-.15f){
            auto& r=*result;
            double end=double(r.total.count)/r.rate,duration=double(partial.count)/r.rate;
            r.negativeSeconds+=duration;
            // Keep the twelve windows with the most cancelled absolute power.
            auto where=std::find_if(r.events.begin(),r.events.end(),[&](auto& e){
                return partial.cross<e.value.cross;
            });
            if(r.events.size()<12||where!=r.events.end()){
                r.events.insert(where,{partial,end-duration,end});
                if(r.events.size()>12)r.events.pop_back();
            }
        }
        partial={};
    }
    void add(std::span<const Frame> signal){
        if(done)throw Error("Field analysis is already complete");
        for(auto f:signal){
            if(!std::isfinite(f.l)||!std::isfinite(f.r)||f.peak()>1.e12f)throw Error(tr("Недопустимый сигнал","Invalid signal"));
            result->total.add(f);partial.add(f);
            if(partial.count*5>=result->rate)closeSlice();
            feed(f);
        }
    }
    void complete(){
        if(done)return;
        done=true;
        closeSlice();
        auto& r=*result;
        if(!r.total.count)return;
        const int64_t last=r.total.count+n-1;
        while(clock<last)feed({});
        const double norm=1./(1.5*n*r.total.count);
        vector<float> spectrum(bins.size(),-160.f);
        float step=float(r.rate)/n;
        size_t b=0;
        for(int i=0;i<=n/2;++i){
            float hz=i*step;
            if(hz<phaseEdges.front())continue;
            while(b<r.bands.size()&&hz>=phaseEdges[b+1])++b;
            if(b==r.bands.size())break;
            const auto& src=bins[i];
            double k=(i==n/2||!i?1:2)*norm;
            auto& band=r.bands[b];
            band.count=1;
            band.left+=k*src.left;band.right+=k*src.right;band.cross+=k*src.cross;
            // Average equivalent sine peak level in a bin for a bin-centred
            // sustained tone, with Hann equivalent noise bandwidth correction.
            spectrum[i]=toDb(float(std::sqrt(1.5*k*(src.left+src.right))));
        }
        for(const auto& peak:detectPeaks(spectrum,step,12,20,std::min(20000.f,.5f*r.rate))){
            auto& bin=bins[clamp(int(peak.hz/step+.5f),0,n/2)];
            FieldReport::Peak p;
            static_cast<LocalPeak&>(p)=peak;
            p.seconds=clamp(bin.center,int64_t(0),r.total.count-1)/double(r.rate);
            p.maximum=toDb(float(std::sqrt(.5*bin.high)*4/n));
            r.peaks.push_back(p);
        }
    }
};
FieldScan::FieldScan(int sr):data(std::make_unique<Data>(sr)){}
FieldScan::~FieldScan()=default;
void FieldScan::add(std::span<const Frame> signal){data->add(signal);}
shared_ptr<const FieldReport> FieldScan::finish(){
    data->complete();return data->result;
}
}
