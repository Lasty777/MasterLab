#include "check.hpp"
#include "audio/restoration.hpp"
#include <random>

using namespace ml;
constexpr int rate=48000;
float sine(int i,int hz){return float(std::sin(2*pi*i*hz/rate));}
double component(const Source& s,int hz,int a,int b,int channel=0){
    double p=0,q=0;
    for(int i=a;i<b;++i){
        double v=channel?s[i].r:s[i].l;
        p+=v*sine(i,hz);q+=v*std::cos(2*pi*i*hz/rate);
    }
    return 2*std::sqrt(p*p+q*q)/(b-a);
}
int main()try{
    TestArea temp;
    Paths dirs{temp.dir,temp.dir,{},temp.dir};
    vector<Frame> buf(rate*3);
    std::mt19937 rng(84);
    std::uniform_real_distribution<float> noise(-.1f,.1f);
    for(int i=0;i<rate*3;++i)buf[i]={.24f*sine(i,1000)+.33f*sine(i,3000),.15f*sine(i,1000)};
    auto clip=Clip::audio(Source::fromPCM(buf,rate),2);
    clip.name="Sweep";clip.gain=-7;clip.fadeIn=.04f;
    RepairOptions op;op.channel=RepairChannel::Left;
    op.start=.5;op.end=2.5;op.low=920;op.high=1080;op.gain=-36;
    auto image=analyzeSpectrum(clip,0,clip.duration,op.channel,256,256);
    int tone=int(image.row(1000)*256);
    std::cout<<"1 kHz image "<<image.db[tone*256+128]<<" other "<<image.db[(tone-20)*256+128]<<"\n";
    CHECK(image.db[tone*256+128]>-18&&image.db[(tone-20)*256+128]<-60);
    auto p=previewRepair(clip,op);
    auto restored=restoreAudio(clip,op,dirs,temp.dir);
    CHECK(restored.id==clip.id&&restored.start==clip.start&&restored.gain==-7&&restored.fadeIn==clip.fadeIn);
    auto& out=*restored.src;
    double mid=component(out,1000,rate,2*rate),high=component(out,3000,rate,2*rate);
    std::cout<<"1 kHz band "<<toDb(float(mid/.24))<<" dB, 3 kHz band "<<toDb(float(high/.33))<<" dB\n";
    CHECK(std::abs(toDb(float(mid/.24))+36)<.02&&std::abs(high-.33)<1.e-5);
    for(int i=0;i<rate*3;++i){
        CHECK(out[i].r==buf[i].r);
        if(i<rate/2||i>=rate*5/2)CHECK(out[i].l==buf[i].l);
    }
    for(int i=0;i<p.after->count;++i)CHECK((*p.after)[i].l==out[i+frames(p.start,rate)].l);
    op.channel=RepairChannel::Side;
    auto side=previewRepair(clip,op);
    for(int i=0;i<side.after->count;++i)CHECK(std::abs((*side.before)[i].mid()-(*side.after)[i].mid())<1.e-6);
    auto reversed=clip;reversed.reverse=true;op={};op.gain=0;
    auto unchanged=previewRepair(reversed,op);
    for(int i=0;i<unchanged.after->count;++i)CHECK(((*unchanged.after)[i]-buf[buf.size()-i-1]).peak()==0);
    for(int i=0;i<rate*3;++i)buf[i]={.12f*sine(i,50)+.11f*sine(i,100)+.25f*sine(i,1000)+.08f,0};
    auto hum=Clip::audio(Source::fromPCM(buf,rate));
    op={};op.kind=RepairKind::Hum;
    auto filtered=previewRepair(hum,op);
    auto& signal=*filtered.after;
    auto a=component(signal,50,rate*2,rate*3),b=component(signal,100,rate*2,rate*3);
    std::cout<<"50 / 100 Hz hum "<<toDb(float(a/.12))<<" / "<<toDb(float(b/.11))<<" dB\n";
    CHECK(a<.00005&&b<.00005&&std::abs(component(signal,1000,rate*2,rate*3)-.25)<.00001);
    op.kind=RepairKind::DC;
    auto centered=previewRepair(hum,op);
    double dc=0;
    for(int i=0;i<rate*3;++i)dc+=(*centered.after)[i].l;
    CHECK(std::abs(dc/rate/3)<1.e-6);
    for(int i=0;i<rate*3;++i)buf[i]={.3f*sine(i,440),0};
    buf[rate].l=1;
    op.kind=RepairKind::Click;
    auto fixed=previewRepair(Clip::audio(Source::fromPCM(buf,rate)),op);
    CHECK(std::abs((*fixed.after)[rate].l)<.00001);
    for(int i=0;i<rate*3;++i)buf[i]={clamp(1.05f*sine(i,440),-1.f,1.f),0};
    op.kind=RepairKind::Clip;
    auto repaired=previewRepair(Clip::audio(Source::fromPCM(buf,rate)),op);
    double old=0,current=0;
    for(int i=0;i<rate*3;++i){
        old+=std::pow(buf[i].l-1.05f*sine(i,440),2);
        current+=std::pow((*repaired.after)[i].l-1.05f*sine(i,440),2);
    }
    std::cout<<"Clipped samples squared error "<<old<<" -> "<<current<<"\n";CHECK(current<old*.3);
    for(int i=0;i<rate*3;++i)buf[i]={noise(rng)+(i>=rate?.4f*sine(i,1500):0),noise(rng)};
    auto noisy=Clip::audio(Source::fromPCM(buf,rate));
    op={};op.kind=RepairKind::Noise;op.end=.8;
    op.profile=learnNoise(noisy,op);
    op.end=0;
    auto clean=previewRepair(noisy,op);old=0;current=0;
    for(int i=rate*2;i<rate*3;++i){
        old+=buf[i].r*buf[i].r;current+=(*clean.after)[i].r*(*clean.after)[i].r;
    }
    std::cout<<"Noise floor change "<<10*std::log10(current/old)<<" dB\n";
    std::cout<<"Retained 1500 Hz "<<component(*clean.after,1500,2*rate,3*rate)<<"\n";
    CHECK(current/old<.12&&std::abs(component(*clean.after,1500,2*rate,3*rate)-.4)<.008);
    auto count=std::distance(fs::directory_iterator(temp.dir),fs::directory_iterator{});
    bool cancelled=false;
    try{restoreAudio(noisy,op,dirs,temp.dir,[&](float v){if(v>.24)throw Cancelled();});}catch(const Cancelled&){cancelled=true;}
    CHECK(cancelled&&count==std::distance(fs::directory_iterator(temp.dir),fs::directory_iterator{}));
    std::cout<<"Spectrogram, region, M/S, preview, reverse, declick, declip, noise print, DC and cancellation OK\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
