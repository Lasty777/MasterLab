#include "balance.hpp"
#include "workers.hpp"
#include "inspection.hpp"
#include <numeric>

namespace ml {
const ChannelStats* MixStats::find(Id id)const{
    for(auto& c:channels)if(c.id==id)return &c;
    return nullptr;
}
namespace {
struct alignas(64) ChannelMeter {
    Meter meter;
    ChannelStats& info;
    MixGraph::ChannelOutput port;
    int64_t total{},cursor{};
    int rate{},slot{},bucket{},activityTick{},activityFrames{};
    int64_t active{};
    double power{},bucketPower{},loudest{};
    int slice{},filled{};
    std::array<Frame,Spectrum::size> fft{},high{};
    std::array<double,10> bandPower{};
    ChannelMeter(ChannelStats& dest,MixGraph::ChannelOutput output,int64_t count,int sr):
        meter(sr,false),info(dest),port(output),total(count),rate(sr),activityTick(std::max(1,sr/10)){
        // At most 256 representative windows per channel. Exact loudness
        // and peak measurements always see every sample in the interval.
        slice=std::max(1,int((count+256*Spectrum::size-1)/(256*Spectrum::size)));
    }
    void activity(){
        if(power>activityFrames*2*3.16227766e-6)active+=activityFrames;
        power=0;activityFrames=0;
    }
    void analyzeBand(Spectrum& spectrum){
        if(loudest<=0)return;
        spectrum.compute(high);
        int band=0;
        for(int i=1;i<Spectrum::bins;++i){
            float hz=float(i)*rate/Spectrum::size;
            if(hz<mixBands[0])continue;
            while(band<10&&hz>=mixBands[band+1])++band;
            if(band==10)break;
            double power=toGain(spectrum.db()[i]);
            bandPower[band]+=power*power;
        }
    }
    void add(int64_t at,int n,Spectrum& spectrum){
        if(!port.signal)return;
        int64_t pos=at-port.lag;
        int begin=int(clamp<int64_t>(-pos,0,n));
        int end=int(clamp<int64_t>(total-pos,0,n));
        if(end<=begin)return;
        std::span<const Frame> signal(port.signal+begin,size_t(end-begin));
        meter.add(signal);
        while(!signal.empty()){
            int64_t boundary=((slot+1)*total+127)/128;
            int k=int(std::min<int64_t>({int64_t(signal.size()),Spectrum::size-filled,
                boundary-cursor,activityTick-activityFrames}));
            if(k<=0||slot>=128)throw Error(tr("Ошибка позиции измерителя","Invalid analysis cursor"));
            double sum=0;
            float peak=info.envelope[slot];
            for(int i=0;i<k;++i){
                auto f=signal[i];
                sum+=double(f.l)*f.l+double(f.r)*f.r;
                peak=std::max(peak,f.peak());
            }
            if(!std::isfinite(sum))throw Error(tr("Не удалось измерить канал","Invalid channel samples"));
            bucketPower+=sum;power+=sum;
            info.envelope[slot]=peak;
            activityFrames+=k;cursor+=k;
            std::copy_n(signal.data(),k,fft.data()+filled);filled+=k;
            if(activityFrames==activityTick||cursor==total)activity();
            if(cursor==boundary){
                // Advance over empty bins for very short selections.
                slot=int(cursor*128/total);
            }
            if(filled==Spectrum::size||cursor==total){
                if(bucketPower>loudest){
                    std::copy_n(fft.data(),filled,high.data());
                    if(filled<Spectrum::size)std::fill(high.begin()+filled,high.end(),Frame{});
                    loudest=bucketPower;
                }
                filled=0;bucketPower=0;
                if(++bucket>=slice||cursor==total){
                    analyzeBand(spectrum);loudest=0;bucket=0;
                }
            }
            signal=signal.subspan(k);
        }
    }
    void finish(double from){
        for(auto& peak:info.envelope)peak=toDb(peak);
        if(!port.signal)return;
        if(cursor!=total)throw Error(tr("Не все блоки прошли измерение","Channel measurement is incomplete"));
        info.sound=std::move(meter).finish();
        info.peakPosition=from+peakTime(info.sound.peakQuarter,rate);
        info.activity=float(double(active)/total);
        double totalPower=std::accumulate(bandPower.begin(),bandPower.end(),0.);
        for(int i=0;i<10;++i)info.energy[i]=float(bandPower[i]/std::max(1.e-20,totalPower));
    }
};
}

MixStats scanChannels(Project p,const Paths& paths,Range span,const Progress& cb){
    MixStats study;
    study.from=std::max(0.,span.start);
    int rate=p.rate;
    auto append=[&](const Bus& b,ChannelRole role,int index,int color){
        auto& m=study.channels.emplace_back();
        m.id=b.id;m.output=b.output;m.name=b.name;m.role=role;m.index=index;m.color=color;m.trim=b.trim;m.pan=b.pan;
        auto* l=b.lane(Target::Trim);
        m.automatic=l&&l->enabled&&!l->points.empty();
    };
    for(int i=0;i<int(p.tracks.size());++i){
        auto& t=p.tracks[i];append(t,ChannelRole::Track,i,t.color);study.channels.back().frozen=bool(t.frozen);
    }
    for(int i=0;i<int(p.groups.size());++i)append(p.groups[i],ChannelRole::Group,i,(5+i)%8);
    for(int i=0;i<int(p.returns.size());++i)append(p.returns[i],ChannelRole::Return,i,(3+i)%8);
    vector<std::unique_ptr<ChannelMeter>> meters;
    vector<int> used;
    vector<Spectrum> spectra;
    std::unique_ptr<AudioWorkers> team;
    auto observe=[&](const MixGraph& graph,int64_t at,int count,int64_t size){
        if(!team){
            auto ports=graph.outputs();
            if(ports.size()!=study.channels.size())throw Error(tr("Изменилась схема микшера","Mixer topology changed"));
            for(int i=0;i<int(ports.size());++i){
                auto& dest=study.channels[i];
                if(ports[i].id!=dest.id)throw Error(tr("Изменился порядок каналов","Channel order changed"));
                dest.audible=bool(ports[i].signal);
                if(dest.audible)used.push_back(i);
                meters.push_back(std::make_unique<ChannelMeter>(dest,ports[i],size,rate));
            }
            int limit=AudioWorkers::preference();
            if(!limit)limit=AudioWorkers::background()?2:6;
            int n=std::max(1,std::min({AudioWorkers::available(),limit,int(used.size()+1)/2}));
            team=std::make_unique<AudioWorkers>(n,true);
            spectra.resize(team->size());
        }
        team->run(int(used.size()),[&](int i,int worker){meters[used[i]]->add(at,count,spectra[worker]);});
    };
    study.master=analyze(std::move(p),paths,span,cb,{},observe);
    study.to=study.from+study.master.wet.seconds;
    double sum=0;
    for(auto& m:meters){
        m->finish(study.from);
        auto& c=m->info;
        if(c.role==ChannelRole::Track&&c.sound.rms>-150){
            auto gain=toGain(c.sound.rms);
            c.share=gain*gain;sum+=c.share;
        }
    }
    if(sum>0)for(auto& c:study.channels)c.share=float(c.share/sum);
    return study;
}
}
