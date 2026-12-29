#include "check.hpp"
#include "audio/meter.hpp"
#include "audio/converter.hpp"
#include <SDL3/SDL.h>
using namespace ml;

static vector<Frame> tone(int rate,double seconds,float db,float freq=1000,bool invert=false) {
    vector<Frame> v(size_t(frames(seconds,rate)));
    for(size_t i=0;i<v.size();++i) {
        float s=toGain(db)*float(std::sin(2*pi*freq*i/rate));
        v[i]={s,invert?-s:s};
    }
    return v;
}
int main(int argc,char** argv)try {
    for(int rate:{44100,48000,96000}){
        Meter m(rate);
        auto v=tone(rate,5.,-20,1000,true);
        m.add(v);
        auto r=m.finish();
        std::cout<<rate<<"Hz integrated "<<r.integrated<<" LUFS, TP "<<r.truePeak<<" dBTP"<<std::endl;
        CHECK(std::abs(r.integrated+20)<.13);CHECK(std::abs(r.truePeak+20)<.06);
        CHECK(r.correlation<-.999);
        CHECK(std::abs(r.rms+23.0103f)<.003f);
        CHECK(r.loudnessRange<2.8);
        m.add(tone(rate,10.,-90));
        auto g=m.finish();
        CHECK(std::abs(g.integrated+20)<.4);
        CHECK(std::abs(g.integrated-g.rms)>4);
        CHECK(std::abs(g.truePeak+20)<.06);
    }
    {
        Meter m;vector<Frame> v(48000);
        for(size_t i=0;i<v.size();++i) {
            float s=float(.999*std::sin(pi*i/2+pi/4));
            if(i<3000||i>45000)s*=float(std::min(i,v.size()-i))/3000.f;
            v[i]={s,s};
        }
        m.add(v);auto r=m.finish();
        std::cout<<"Inter-sample test "<<r.samplePeak<<" dBFS, "<<r.truePeak<<" dBTP"<<std::endl;
        CHECK(r.samplePeak<-2.9&&std::abs(r.truePeak)<.06);
        Spectrum fft;fft.compute(tone(48000,1.,-9,1500,true));
        CHECK(std::abs(fft.value(1500,48000)+9.f)<.03f);
    }
    TestArea temp;
    Paths paths;
    paths.binary=path(SDL_GetBasePath());paths.cache=temp.dir;
    auto file=temp.dir/path("Частота.wav");
    auto v=tone(48000,1.,-16);
    Writer w(file,{Format::Float32,48000,false});w.write(v);w.finish();
    if(fs::is_regular_file(paths.binary/
#ifdef _WIN32
        "ffmpeg.exe"
#else
        "ffmpeg"
#endif
    )){
        for(int i=8;i<int(formats.size());++i){
            auto dest=temp.dir/path("Проверка "+std::to_string(i)+formats[i].suffix);
            convert(file,dest,i,paths);
            auto input=importMedia(dest,paths);
            std::cout<<formats[i].name<<" "<<input->count<<" frames, peak "<<input->peak<<std::endl;
            CHECK(std::abs(input->duration()-1.)<.08);CHECK(input->peak>.12&&input->peak<.25);
        }
        // A refused conversion must fail even when there is a nonempty
        // destination. No pre-existing file may be silently overwritten.
        const auto existing=temp.dir/path("Готовый результат 1.wav");
        fs::copy_file(file,existing);
        bool failed=false;
        try{runConverter(paths,file,{"-f","wav"},existing,{});}
        catch(const Error&){failed=true;}
        CHECK(failed&&fs::file_size(existing)==fs::file_size(file));
        auto absent=temp.dir/"invalid.wav";
        failed=false;
        try{runConverter(paths,file,{"-map","0:a:31","-f","wav"},absent,{});}
        catch(const Error&){failed=true;}
        CHECK(failed&&!fs::exists(absent));
        if(argc>1) {
            auto media=importMedia(path(argv[1]),paths);
            std::cout<<"Audio from video "<<media->duration()<<"s, "<<media->rate<<"Hz, peak "<<media->peak<<std::endl;
            CHECK(media->duration()>1.9&&media->duration()<2.1&&media->peak>.05);
        }
    }
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
