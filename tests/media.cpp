#include "check.hpp"
#include "audio/media.hpp"
using namespace ml;
int main() try {
    TestArea test;
    auto target=test.dir/path("Аудио тест");
    fs::create_directories(target);
    vector<Frame> tone(48000);
    for(size_t i=0;i<tone.size();++i)
        tone[i]={float(.25*std::sin(2*pi*1000*i/48000)),float(.44*std::cos(2*pi*313*i/48000))};
    for(int i=0;i<960;++i) {
        float gain=i/960.f;
        tone[i]=tone[i]*gain;
        tone[tone.size()-1-i]=tone[tone.size()-1-i]*gain;
    }
    for(auto fmt:{Format::Wav16,Format::Wav24,Format::Float32,Format::Flac16,Format::Flac24,Format::Mp3192,Format::Mp3256,Format::Mp3320}){
        auto name=target/(std::to_string(int(fmt))+extension(fmt));
        Writer w(name,{fmt,48000,true},tone.size());
        w.write(tone);w.finish();
        auto src=Source::read(name,test.dir);
        std::cout << utf8(name.filename())<<"  "<<src->rate<<"Hz x"<<src->channels<<"  "<<src->count<<" frames, peak "<<src->peak<<std::endl;
        CHECK(src->channels==2&&src->rate==48000);
        CHECK(std::abs(src->duration()-1)<.075);
        CHECK(src->peak>.38&&src->peak<.51);
        if(isMp3(fmt)) {
            double diff=0,power=0;
            CHECK(src->count==int64_t(tone.size()));
            for(size_t i=1024;i<tone.size()-1024;++i){
                auto d=tone[i]-src->samples[i];
                diff+=d.l*d.l+d.r*d.r;power+=tone[i].l*tone[i].l+tone[i].r*tone[i].r;
            }
            std::cout<<"RMS error relative "<<std::sqrt(diff/power)<<std::endl;
            CHECK(diff<power*.01);
        } else {
            CHECK(src->count==int64_t(tone.size()));
            float err=0;
            for(size_t i=0;i<tone.size();++i)err=std::max(err,(tone[i]-src->samples[i]).peak());
            CHECK(err<.00005f);
            if(fmt==Format::Float32) CHECK(err==0);
        }
    }
    auto name=target/"long.wav";
    {
        Writer w(name,{Format::Wav24,48000,false});
        for(int i=0;i<14;++i)w.write(tone);
        w.finish();
    }
    auto s=Source::read(name,test.dir);
    CHECK(s->count==48000*14);CHECK(s->overview(0,s->count).hi>.43f);
    CHECK(s->overview(-123,0).hi==0);
    SincTable sinc(1.);
    for(int i=0;i<1000;++i) CHECK((sinc.read(*s,i)-tone[i]).peak()<.000001f);
    auto before=fs::file_size(name);
    { Writer aborted(name,{Format::Wav16,44100,false});aborted.write(tone); }
    CHECK(fs::file_size(name)==before);
    CHECK(unhex(hex({reinterpret_cast<uint8_t*>(tone.data()),256})).size()==256);
    std::cout<<"Audio I/O OK\n";
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
