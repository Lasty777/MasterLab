#include "quality.hpp"
#include "dsp.hpp"
#include <signalsmith-linear/fft.h>

namespace ml {
bool phaseAutomated(const Slot& m,const Bus& b){
    for(auto& map:b.macros.mappings)if(map.on&&map.slot==m.id&&map.arg>=0){
        if(b.macros.drives(firstMacroTarget+map.macro))return true;
        if(auto* l=b.lane(Target::Macro,0,map.macro);l&&l->enabled&&!l->points.empty())return true;
    }
    for(auto& lane:b.lanes)
        if(lane.enabled&&lane.target==Target::Parameter&&lane.slot==m.id&&!lane.points.empty())return true;
    return false;
}
RateMultiplier::RateMultiplier(int n):factor(n){
    double sum=0;
    for(int i=0;i<half/2;++i){
        double x=2*i+1-half;
        double a=pi*x/half;
        double sinc=std::sin(pi*x*.5)/(pi*x);
        taps[i]=float(sinc*(.42+.5*std::cos(a)+.08*std::cos(2*a)));
        sum+=taps[i];
    }
    for(float& w:taps)w*=float(.25/sum);
}
namespace {
using FFT=signalsmith::linear::RealFFT<float>;
using FirBins=FirKernel::Spectrum;
struct Stage { Coeff c;int channel; };
using Matrix=std::array<double,4>;
// Compose a real matrix at each bin. Left/right and mid/side filters may
// alternate, so the four paths cannot in general be collapsed to two.
Matrix response(const vector<Stage>& steps,double omega) {
    auto z=std::polar(1.,-omega);
    auto zz=z*z;
    Matrix m{1,0,0,1};
    for(auto& s:steps){
        const auto& c=s.c;
        double g=std::sqrt(std::norm(c.b0+c.b1*z+c.b2*zz)/std::norm(1.+c.a1*z+c.a2*zz));
        switch(s.channel){
        case 1:case 2:{
            double a=(1+g)*.5,b=(g-1)*(s.channel==1?.5:-.5);
            m={a*m[0]+b*m[2],a*m[1]+b*m[3],b*m[0]+a*m[2],b*m[1]+a*m[3]};
        }break;
        case 3:m[0]*=g;m[1]*=g;break;
        case 4:m[2]*=g;m[3]*=g;break;
        default:for(auto& x:m)x*=g;break;
        }
    }
    return m;
}
constexpr int L=partition;
using Wave=std::array<float,L*2>;
void convolve(FirBins& sum,const FirBins& x,const FirBins& h){
    // Signalsmith packs DC and Nyquist in the real and imaginary halves of bin 0.
    sum[0]+=std::complex<float>{x[0].real()*h[0].real(),x[0].imag()*h[0].imag()};
    for(int bin=1;bin<L;++bin){
        auto a=x[bin],b=h[bin];
        sum[bin]+=std::complex<float>{a.real()*b.real()-a.imag()*b.imag(),a.imag()*b.real()+a.real()*b.imag()};
    }
}
}
FirKernel::FirKernel(const Slot& m,int sr):params(m.p),rate(sr){
    const int taps=linearLength(m),center=taps/2,n=center*4;
    if(!center)throw Error(tr("Неверная длина КИХ-фильтра","FIR length"));
    vector<Stage> steps;
    paths=1;
    if(m.type==Fx::Eq){
        for(int i=0;i<bands;++i){
            auto* p=m.p.data()+i*eqStride;
            if(p[5]<.5f||(int(p[3])<=2&&std::abs(p[1])<.001f))continue;
            if(int(p[4]))paths=4;
            steps.push_back({Coeff::design(FilterType(int(p[3])),p[0],p[1],p[2],sr),int(p[4])});
        }
    }else{
        for(int i=0;i<20;++i)if(std::abs(m.p[i])>.0001f)
            steps.push_back({Coeff::design(FilterType::Bell,graphicHz[i],m.p[i],2.65f,sr),0});
    }
    vector<Matrix> bins(n/2+1);
    for(int k=0;k<=n/2;++k)bins[k]=response(steps,2*pi*k/n);
    signalsmith::linear::RealFFT<double> designer(n);
    vector<std::complex<double>> freq(n/2);
    vector<double> time(n);
    count=(taps+L-1)/L;
    weights.resize(paths*count);
    FFT fft(2*L);
    for(int path=0;path<paths;++path){
        freq[0]={bins[0][path],bins[n/2][path]};
        for(int k=1;k<n/2;++k)freq[k]={bins[k][path],0};
        designer.ifft(freq.data(),time.data());
        // An even impulse shifted by exactly center samples. A flat central
        // region retains narrow features. The cosine taper damps truncation.
        for(int part=0;part<count;++part){
            Wave w{};
            for(int i=0;i<L;++i){
                int d=std::abs(part*L+i-center);
                if(d>center)continue;
                double fade=d*2<=center?1.:.5-.5*std::cos(2*pi*d/center);
                w[i]=float(time[d]*fade/(n*2.*L));
            }
            fft.fft(w.data(),weights[path*count+part].data());
        }
    }
}
vector<double> lowpassTaps(int sr,int taps,double lowpass){
    const int center=taps/2;
    if(taps<3||!(taps&1)||!(lowpass>0&&lowpass<sr*.5))throw Error("FIR crossover");
    // All bands share this delay. Subtract adjacent low-passes rather than
    // designing independent high-passes so unity gain sums back to the input.
    vector<double> h(taps);
    const double cutoff=2*lowpass/sr;
    double sum=0;
    for(int k=-center;k<=center;++k){
        double angle=pi*k/center;
        double window=.42+.5*std::cos(angle)+.08*std::cos(2*angle);
        sum+=h[k+center]=window*(k?std::sin(pi*k*cutoff)/(pi*k):cutoff);
    }
    for(auto& coefficient:h)coefficient/=sum;
    return h;
}
FirKernel::FirKernel(int sr,int taps,double lowpass):params{},rate(sr),paths(1){
    auto h=lowpassTaps(sr,taps,lowpass);
    count=(taps+L-1)/L;
    weights.resize(count);
    FFT fft(2*L);
    for(int p=0;p<count;++p){
        Wave wave{};
        for(int i=0;i<L&&p*L+i<taps;++i)wave[i]=float(h[p*L+i]/(2*L));
        fft.fft(wave.data(),weights[p].data());
    }
}
struct Fir::Buffers {
    FFT fft{2*L};
    shared_ptr<const FirKernel> current;
    std::array<Wave,2> input{};
    std::array<Frame,L> output{};
    vector<FirBins> history;
    int pos{},index{};
    explicit Buffers(shared_ptr<const FirKernel> start):current(std::move(start)),history(current->count*2){}
    void render(const FirKernel& f,std::array<Frame,L>& result){
        std::array<FirBins,2> sums{};
        int count=f.count;
        for(int part=0;part<count;++part){
            int offset=index-part;if(offset<0)offset+=count;
            const auto* signal=history.data()+offset*2;
            auto* w=f.weights.data()+part;
            convolve(sums[0],signal[0],*w);
            if(f.paths==1)convolve(sums[1],signal[1],*w);
            else{
                convolve(sums[0],signal[1],w[count]);
                convolve(sums[1],signal[0],w[2*count]);
                convolve(sums[1],signal[1],w[3*count]);
            }
        }
        Wave left,right;
        fft.ifft(sums[0].data(),left.data());
        fft.ifft(sums[1].data(),right.data());
        for(int i=0;i<L;++i)result[i]={left[L+i],right[L+i]};
    }
    void advance(const shared_ptr<const FirKernel>* kernel){
        for(int ch=0;ch<2;++ch){
            auto& w=input[ch];
            fft.fft(w.data(),history[index*2+ch].data());
            std::copy_n(w.data()+L,L,w.data());
        }
        render(*current,output);
        if(kernel&&*kernel&&kernel->get()!=current.get()&&(*kernel)->count==current->count){
            // Preserve all prior input while a user drags a band.
            std::array<Frame,L> changed;
            render(**kernel,changed);
            for(int i=0;i<L;++i)output[i]+=(changed[i]-output[i])*(float(i+1)/L);
            current=*kernel;
        }
        if(++index==current->count)index=0;
        pos=0;
    }
};
Fir::Fir(shared_ptr<const FirKernel> start):b(std::make_unique<Buffers>(std::move(start))){}
Fir::~Fir()=default;
void Fir::reset(){
    b->pos=b->index=0;
    b->input={};b->output={};
    std::fill(b->history.begin(),b->history.end(),FirBins{});
}
void Fir::process(std::span<Frame> data,const shared_ptr<const FirKernel>* target){
    for(auto& x:data){
        b->input[0][L+b->pos]=x.l;
        b->input[1][L+b->pos]=x.r;
        x=b->output[b->pos];
        if(++b->pos==L)b->advance(target);
    }
}
}
