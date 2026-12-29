#include "calibration.hpp"
#include "transport.hpp"
#include <signalsmith-linear/fft.h>

namespace ml {
IOProbe::IOProbe(int sr):rate(sr){
    if(sr<8000||sr>384000)throw Error(tr("Некорректная частота проекта","Invalid project rate"));
    send.resize(size_t(frames(2.64,sr)));
    length=int(frames(.037,sr))|1;
    // Three different, tapered, low-level noise bursts. Band-limit the
    // excitation so a lower interface rate does not erase the timing mark.
    uint32_t seed=0x75bcd15;
    auto noise=[&](){
        seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
        return float(seed>>8)/8388608.f-1.f;
    };
    float alpha=float(1-std::exp(-2.*pi*std::min(.21*sr,7000.)/sr));
    for(int k=0;k<3;++k){
        start[k]=int(frames(.60+.67*k,sr));
        float a=0,b=0,c=0,peak=0;
        auto* pulse=send.data()+start[k];
        double mean=0,weight=0;
        auto taper=[&](int i){return .5-.5*std::cos(pi*std::min(1.,std::min(i,length-1-i)*12./length));};
        for(int i=0;i<length;++i){
            a+=alpha*(noise()-a);b+=alpha*(a-b);c+=alpha*(b-c);
            pulse[i]=c;mean+=c*taper(i);weight+=taper(i);
        }
        for(int i=0;i<length;++i){
            pulse[i]=float((pulse[i]-mean/weight)*taper(i));
            peak=std::max(peak,std::abs(pulse[i]));
        }
        for(int i=0;i<length;++i)pulse[i]*=toGain(-30)/peak;
    }
}

IOCheck IOProbe::detect(std::span<const float> received,double applied,const Progress& cb)const{
    enableFloatMode();
    const int margin=rate/2;
    if(received.size()<size_t(start.back()+length+margin))
        throw Error(tr("Не хватило входных данных. Проверьте драйвер и размер блока.",
                       "Incomplete capture. Check the driver and buffer size."));
    float peak=0;
    for(auto x:received){
        if(!std::isfinite(x))throw Error(tr("Ошибка входного сигнала","Invalid input signal"));
        peak=std::max(peak,std::abs(x));
    }
    auto weak=[](){return Error(tr("Тестовый сигнал не найден. Проверьте кабель, каналы и уровень линейного входа.",
                                    "Test signal not found. Check the cable, channels and line input level."));};
    if(peak<.0001f)throw weak();
    if(peak>=.999f)throw Error(tr("Перегрузка. Уменьшите усиление линейного входа и повторите тест.",
                               "Clipping. Lower the line input gain and repeat the test."));
    IOCheck result;result.rate=rate;result.applied=applied;result.peakDb=toDb(peak);
    result.correlation=1;
    int n=1024;
    while(n<2*margin+length)n*=2;
    using Bin=std::complex<float>;
    signalsmith::linear::RealFFT<float> fft(n);
    vector<float> x(n),y(n);
    vector<Bin> a(n/2),b(n/2);
    for(int k=0;k<3;++k){
        progress(cb,float(k)/3);
        const auto* ref=send.data()+start[k];
        const auto* observed=received.data()+start[k]-margin;
        std::fill(x.begin(),x.end(),0);
        std::copy_n(ref,length,x.begin());
        std::copy_n(observed,length+2*margin,y.begin());
        fft.fft(x.data(),a.data());fft.fft(y.data(),b.data());
        a[0]={a[0].real()*b[0].real(),a[0].imag()*b[0].imag()};
        for(int i=1;i<n/2;++i)a[i]=std::conj(a[i])*b[i];
        fft.ifft(a.data(),x.data());
        int best=0;
        for(int i=1;i<=2*margin;++i)if(std::abs(x[i])>std::abs(x[best]))best=i;
        if(!best||best==2*margin)throw weak();
        double source=0,energy=0,sum=0;
        for(int i=0;i<length;++i){
            double v=observed[best+i];
            source+=double(ref[i])*ref[i];energy+=v*v;sum+=v;
        }
        energy-=sum*sum/length;
        if(!(energy>1.e-11*length))throw weak();
        auto score=float(std::abs(x[best])/(n*std::sqrt(source*energy)));
        if(!(score>.48f))throw weak();
        result.correlation=std::min(result.correlation,score);
        if(k&&result.inverted!=(x[best]<0))throw weak();
        result.inverted=x[best]<0;
        const int guard=std::max(6,rate/800);
        for(int i=0;i<=2*margin;++i)if(std::abs(i-best)>guard&&std::abs(x[i])>.72f*std::abs(x[best]))
            throw Error(tr("Несколько возвратов. Отключите мониторинг и дублирующие маршруты.",
                           "Multiple returns. Disable monitoring and duplicate routes."));
        double l=x[best-1],r=x[best+1],m=x[best];
        double bend=l-2*m+r;
        result.residual[k]=best-margin+(bend?clamp(.5*(l-r)/bend,-.5,.5):0.);
    }
    auto v=result.residual;std::sort(v.begin(),v.end());
    result.spread=1000.*(v.back()-v.front())/rate;
    if(result.spread>1.0)
        throw Error(tr("Нестабильная задержка. Проверьте частоту, размер буфера и повторите тест.",
                       "Unstable latency. Check the sample rate and buffer size, then try again."));
    // A positive recorder offset places the take later. A late return must
    // therefore be corrected with a negative offset, never added twice.
    result.correction=-1000.*v[1]/rate;
    if(std::abs(result.correction)<.05*1000./rate)result.correction=0;
    progress(cb,1);
    return result;
}

IOCheck measureIO(AudioOptions device,int rate,bool rightOut,bool rightIn,const Progress& cb){
    progress(cb,0);
    IOProbe test(rate);
    Project project;project.rate=rate;
    project.master=Bus{};project.returns={};project.loop=false;
    vector<Frame> values(test.send.size());
    for(size_t i=0;i<values.size();++i)(rightOut?values[i].r:values[i].l)=test.send[i];
    auto& track=project.addTrack("I/O");
    track.clips.emplace_back(Clip::audio(Source::fromPCM(std::move(values),rate),0.));
    device.cuePair=-1;device.cueOutput.clear();device.room={};device.recordOffset=0;
    Monitor m;m.gainDb=0;
    auto& run=m.recording;
    run.active=true;run.feed=make_shared<RecordFeed>();
    auto& feed=*run.feed;
    feed.probe=make_shared<vector<float>>();feed.probe->reserve(size_t(rate)*3);
    RecordOptions options;
    options.channels=rightIn?RecordChannels::Right:RecordChannels::Left;
    Transport transport;
    Recorder recorder;
    recorder.start({},rate,device,options,run);
    transport.configure(device);transport.publish(project,m);transport.play(0,true);
    const auto deadline=now()+14.;
    const double duration=double(test.send.size())/rate;
    try{
        while(transport.playing()&&!recorder.failed()&&now()<deadline&&
              (transport.timeline()<duration||recorder.seconds()<duration-.06)){
            progress(cb,.92f*float(std::min(1.,transport.timeline()/duration)));
            SDL_Delay(6);
        }
        auto error=transport.error();
        bool complete=transport.timeline()>=duration;
        transport.stop();recorder.finish();
        if(!error.empty())throw Error(error);
        if(!complete)throw Error(tr("Время калибровки истекло. Проверьте соединение.","Calibration timed out. Check the connection."));
        if(transport.glitches())throw Error(tr("Пропуск звука. Увеличьте буфер и попробуйте ещё раз.",
                                                "Audio dropout. Increase the buffer size and retry."));
    }catch(...){
        transport.stop();
        try{recorder.finish();}catch(...){}
        throw;
    }
    double applied=feed.direct?feed.direct->appliedFrames():0.;
    transport.releaseDevices();
    return test.detect(*feed.probe,applied,[&](float v){progress(cb,.92f+.08f*v);});
}
}
