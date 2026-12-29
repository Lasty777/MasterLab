#include "stems.hpp"
#include "demucs.hpp"
#include "render.hpp"
#include <signalsmith-linear/fft.h>

namespace ml {
vector<string> stemNames(StemMode mode){
    switch(mode){
        case StemMode::MidSide:return {tr("Центр","Mid"),tr("Разность","Side")};
        case StemMode::Transients:return {tr("Атаки","Percussive"),tr("Тональная часть","Harmonic")};
        case StemMode::Bands:return {tr("Низ","Low"),tr("Середина","Mid"),tr("Верх","High")};
        case StemMode::Vocals:return {tr("Вокал","Vocals"),tr("Минус","Backing")};
        default:{
            vector<string> names{tr("Ударные","Drums"),tr("Бас","Bass"),tr("Остальное","Other"),tr("Вокал","Vocals")};
            if(mode==StemMode::Six){names.push_back(tr("Гитара","Guitar"));names.push_back(tr("Фортепиано","Piano"));}
            return names;
        }
    }
}
namespace {
struct Separation {
    const Clip& clip;
    StemOptions opt;
    int rate;
    int64_t total;
    double step,base;
    std::unique_ptr<SincTable> sinc;
    vector<std::unique_ptr<Writer>> writers;
    Progress cb;
    Separation(const Clip& c,StemOptions o,const Progress& notify)
        :clip(c),opt(o),rate(usesModel(opt.mode)?44100:clamp(c.src->rate,8000,192000)),
        total(frames(clip.duration,rate)),step(double(c.src->rate)*c.speed/rate),base(c.sourceAt(0)*c.src->rate),cb(notify){
        if(total<1||total>536870900)throw Error(tr("Выберите фрагмент короче 4 ГБ в WAV Float","Select a section under 4 GB of float WAV audio"));
        if(std::abs(step-1)>1.e-9)sinc=std::make_unique<SincTable>(step);
        if(c.reverse)step=-step;
    }
    Frame at(int64_t i)const{
        if(i<0||i>=total)return {};
        double pos=base+step*i;
        return sinc?sinc->read(*clip.src,pos):(*clip.src)[std::llround(pos)];
    }
    void report(int64_t n){progress(cb,.01f+.77f*float(double(std::max<int64_t>(0,n))/total));}
    void midSide(){
        std::array<Frame,4096> mid{},side{};
        for(int64_t pos=0;pos<total;pos+=mid.size()){
            int n=int(std::min<int64_t>(mid.size(),total-pos));
            for(int j=0;j<n;++j){
                auto x=at(pos+j);mid[j]={x.mid(),x.mid()};side[j]={x.side(),-x.side()};
            }
            writers[0]->write({mid.data(),size_t(n)});writers[1]->write({side.data(),size_t(n)});
            report(pos+n);
        }
    }
    void demucs(const Paths& paths){
        Demucs net(paths,opt.threads);
        constexpr int n=Demucs::segment,overlap=n/4,hop=n-overlap;
        int groups=int(writers.size());
        vector<Frame> mix(n);
        vector<vector<Frame>> blocks(groups,vector<Frame>(n));
        float normalization=1.f/std::max(1.f,clip.src->peak);
        for(int64_t pos=0;pos<total;pos+=hop){
            int count=int(std::min<int64_t>(n,total-pos));
            bool last=pos+count==total;
            for(int j=0;j<count;++j)mix[j]=at(pos+j)*normalization;
            report(pos);
            net.process({mix.data(),size_t(count)});
            for(int j=0;j<count;++j){
                Frame components[6]{};
                if(opt.mode==StemMode::Vocals){
                    components[0]=net.get(3,j);
                    components[1]=mix[j]-components[0];
                }else{
                    Frame sum{};
                    for(int i=0;i<6;++i){
                        auto current=net.get(i,j);sum+=current;
                        components[i>=groups?2:i]+=current;
                    }
                    if(opt.reconstruct)components[2]+=mix[j]-sum;
                }
                float fade=pos&&j<overlap?float(.5-.5*std::cos(pi*(j+.5)/overlap)):1.f;
                for(int i=0;i<groups;++i){
                    auto& b=blocks[i];
                    auto x=components[i]*(1.f/normalization);
                    b[j]=fade<1?b[hop+j]*(1-fade)+x*fade:x;
                }
            }
            size_t length=size_t(last?count:hop);
            for(int i=0;i<groups;++i)writers[i]->write({blocks[i].data(),length});
            report(pos+length);
            if(last)break;
        }
    }
    // A frequency mask and its complement guarantee reconstruction even
    // at the start and end of the clip. Two real channels share a complex FFT.
    void spectral(){
        using Z=std::complex<float>;
        constexpr int n=2048,hop=n/4,bins=n/2+1,history=17,half=history/2;
        bool bands=opt.mode==StemMode::Bands;
        int count=int(writers.size());
        signalsmith::linear::Pow2FFT<float> fft(n);
        vector<Z> work(n),freq(n),ring(history*n);
        vector<float> window(n),energy(history*bins),weight(bins);
        vector<vector<Frame>> output(count,vector<Frame>(n));
        for(int i=0;i<n;++i)window[i]=float(.5-.5*std::cos(2*pi*i/n));
        auto index=[](int64_t k){return int((k%history+history)%history);};
        auto transform=[&](int64_t frame){
            for(int j=0;j<n;++j){
                auto x=at(frame*hop+j)*window[j];work[j]={x.l,x.r};
            }
            auto* f=ring.data()+index(frame)*n;
            fft.fft(work.data(),f);
            if(!bands)for(int j=0;j<bins;++j)
                energy[index(frame)*bins+j]=std::norm(f[j])+std::norm(f[(n-j)%n]);
        };
        auto lowPass=[](float f,float cutoff){
            float a=clamp((f/cutoff-.8f)*2.5f,0.f,1.f);
            return 1-a*a*(3-2*a);
        };
        if(!bands)for(int t=-3-half;t<-3+half;++t)transform(t);
        for(int64_t frame=-3;frame*hop<total;++frame){
            transform(frame+(bands?0:half));
            auto* input=ring.data()+index(frame)*n;
            auto* power=energy.data()+index(frame)*bins;
            for(int k=0;k<count-1;++k){
                for(int j=0;j<bins;++j){
                    if(bands){
                        float f=float(rate)*j/n;
                        float low=lowPass(f,opt.low);
                        weight[j]=k?lowPass(f,opt.high)-low:low;
                    }else{
                        float across[history],along[history];
                        for(int i=0;i<history;++i){
                            across[i]=energy[index(frame+i-half)*bins+j];
                            along[i]=power[clamp(j+i-half,0,bins-1)];
                        }
                        std::nth_element(across,across+half,across+history);
                        std::nth_element(along,along+half,along+history);
                        float percussive=along[half],harmonic=across[half];
                        weight[j]=percussive/(percussive+harmonic+1.e-21f);
                    }
                }
                for(int j=0;j<n;++j)freq[j]=input[j]*weight[std::min(j,n-j)];
                fft.ifft(freq.data(),work.data());
                for(int j=0;j<n;++j){
                    auto z=work[j]*(window[j]*(2.f/(3*n)));
                    output[k][j]+={z.real(),z.imag()};
                }
            }
            if(frame>=0){
                int use=int(std::min<int64_t>(hop,total-frame*hop));
                for(int i=0;i<use;++i){
                    auto x=at(frame*hop+i);
                    for(int k=0;k<count-1;++k)x=x-output[k][i];
                    output.back()[i]=x;
                }
                for(int k=0;k<count;++k)writers[k]->write({output[k].data(),size_t(use)});
                report(frame*hop+use);
            }
            for(int k=0;k<count-1;++k){
                auto& b=output[k];std::move(b.begin()+hop,b.end(),b.begin());std::fill(b.end()-hop,b.end(),Frame{});
            }
        }
    }
};
}
vector<Stem> separateClip(const Clip& c,const Paths& paths,StemOptions options,const Progress& cb){
    if(c.midi||!c.src)throw Error(tr("Выберите аудиоклип","Select an audio clip"));
    options.low=clamp(options.low,30.f,800.f);options.high=clamp(options.high,1600.f,16000.f);
    auto names=stemNames(options.mode);
    Separation run(c,options,cb);
    auto folder=paths.data/"Stems"/std::to_string(newId());
    fs::create_directories(folder);
    vector<Path> files;
    try{
        std::error_code ec;
        auto free=fs::space(folder,ec);
        auto required=uintmax_t(run.total)*sizeof(Frame)*names.size();
        if(!ec&&free.available<required+16*1024*1024)
            throw Error(tr("Мало места для разделённых дорожек","Not enough space for separated tracks"));
        progress(cb,.001f);
        for(auto& name:names){
            files.push_back(availableName(folder,name,".wav"));
            run.writers.push_back(std::make_unique<Writer>(files.back(),Encode{Format::Float32,run.rate,false},run.total));
        }
        if(usesModel(options.mode))run.demucs(paths);
        else if(options.mode==StemMode::MidSide)run.midSide();
        else run.spectral();
        for(auto& w:run.writers)w->finish();
        run.writers.clear();
        vector<Stem> result;
        for(size_t i=0;i<names.size();++i){
            auto source=Source::read(files[i],paths.cache,[&](float f){progress(cb,.78f+.22f*(i+f)/names.size());});
            result.push_back({names[i],std::move(source)});
        }
        progress(cb,1.f);return result;
    }catch(...){
        run.writers.clear();std::error_code ec;
        for(auto& file:files)fs::remove(file,ec);
        fs::remove(folder,ec);
        throw;
    }
}
}
