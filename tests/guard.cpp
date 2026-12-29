#include "check.hpp"
#include <SDL3/SDL.h>
#include "audio/render.hpp"
#include "audio/converter.hpp"
using namespace ml;

int main()try{
    TestArea temp;
    Paths paths{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    english=true;
    Project doc;
    doc.master.fx.clear();doc.rate=48000;doc.ceiling=-5.25f;
    vector<Frame> buf(46080);
    // Flat-topped broadband test and decorrelated transients challenge psychoacoustic codecs.
    uint32_t state=124;
    auto noise=[&](){state=1664525u*state+1013904223u;return (int32_t(state)>>8)/8388608.f;};
    for(size_t i=0;i<buf.size();++i){
        float left=std::tanh(5.5f*noise()),right=std::tanh(4.f*noise());
        if(i%599<133)right=left;
        float g=i%8100<1000?.06f:1.04f;
        buf[i]={g*left,g*right};
    }
    doc.addTrack("Guard test").clips.push_back(Clip::audio(Source::fromPCM(std::move(buf),doc.rate)));
    auto original=analyze(doc,paths);
    CHECK(original.wet.truePeak>0);
    RenderOptions settings;settings.report=true;settings.guard=true;
    bool external=fs::is_regular_file(paths.binary/
#ifdef _WIN32
            "ffmpeg.exe"
#else
            "ffmpeg"
#endif
    );
    int retried=0,formatsTested=0,correction=-1;
    auto out=temp.dir/path("Проверка");
    fs::create_directories(out);
    for(int f=0;f<int(formats.size());++f){
        if(!external&&f>=8)break;
        settings.format=f;
        auto file=out/(std::to_string(f)+formats[f].suffix);
        float previous=0;
        auto result=exportMix(doc,paths,file,settings,[&](float x){
            CHECK(x>=previous-.00001f);previous=x;
        });
        CHECK(previous==1&&result.verified&&result.encoderPasses>=1&&result.encoderPasses<=5);
        auto read=importMedia(file,paths);
        auto independent=scanSource(*read);
        CHECK(std::abs(result.wet.truePeak-independent.wet.truePeak)<.0005f);
        std::cout<<formats[f].name<<" "<<result.initialPeak<<" -> "<<result.wet.truePeak<<" dBTP, "
                 <<result.encoderPasses<<" pass(es), "<<result.encoderTrim<<" dB\n";
        CHECK(result.wet.truePeak<=doc.ceiling&&result.ceiling==doc.ceiling);
        CHECK(std::abs(result.appliedGain-result.encoderTrim-(doc.ceiling-original.wet.truePeak))<.0035f);
        CHECK(std::abs(independent.wet.integrated-result.wet.integrated)<.00001f);
        CHECK(independent.wet.peakQuarter==result.wet.peakQuarter&&independent.history.size()==result.history.size());
        CHECK(std::abs(result.dry.truePeak-original.dry.truePeak)<.0005f);
        CHECK(readText(Path(file).concat(".txt")).find("Encoding passes")!=string::npos);
        if(result.encoderPasses>1){
            CHECK(result.encoderTrim<0&&result.initialPeak>doc.ceiling);
            if(correction<0)correction=f;
            ++retried;
        }else CHECK(result.encoderTrim==0&&result.initialPeak==result.wet.truePeak);
        ++formatsTested;
    }
    CHECK(retried>0&&formatsTested==(external?int(formats.size()):8));
    {
        // A decoded file longer than the in-memory threshold can be analyzed
        // even if no on-disk cache is available to the decoder.
        auto noCache=paths;
        noCache.cache=temp.dir/"a-file";
        saveText(noCache.cache,"cache path deliberately occupied");
        auto longFile=out/"stream.wav";
        Writer w(longFile,{Format::Float32,48000,false});
        vector<Frame> silent(8192);
        for(int j=0;j<90;++j)w.write(silent);
        w.finish();
        auto r=scanMedia(longFile,noCache);
        CHECK(r.wet.samples==90*8192&&r.wet.truePeak<-120&&r.rate==48000);
    }
    auto dest=out/(string("Existing")+formats[correction].suffix);
    saveText(dest,"untouched");
    auto prior=Path(dest).concat(".txt");
    saveText(prior,"prior report");
    settings.format=correction;
    bool cancelled=false;
    try{exportMix(doc,paths,dest,settings,[](float x){if(x>.89f)throw Cancelled();});}
    catch(const Cancelled&){cancelled=true;}
    CHECK(cancelled&&readText(dest)=="untouched"&&readText(prior)=="prior report");
    settings.verify=false;
    auto fast=exportMix(doc,paths,dest,settings);
    CHECK(!fast.verified&&fast.encoderPasses==1&&fast.encoderTrim==0);
    CHECK(std::abs(fast.wet.truePeak-doc.ceiling)<.001f);
    settings.verify=true;settings.guard=false;
    auto untreated=exportMix(doc,paths,dest,settings);
    CHECK(untreated.verified&&untreated.encoderPasses==1&&untreated.appliedGain==0);
    doc.target=-8;doc.ceiling=-3;settings.normalize=true;
    auto normalized=exportMix(doc,paths,dest,settings);
    CHECK(normalized.verified&&normalized.wet.truePeak<=doc.ceiling&&normalized.wet.valid());
    for(const auto& item:fs::recursive_directory_iterator(temp.dir)){
        auto file=utf8(item.path().filename());
        CHECK(!file.starts_with("ml-render-")&&!file.starts_with("pcm-")&&!file.starts_with("level-")&&!file.starts_with("decode-"));
    }
    std::cout<<"Re-encoded "<<retried<<" of "<<formatsTested<<" targets. Normalized "<<normalized.wet.integrated
             <<" LUFS, "<<normalized.wet.truePeak<<" dBTP.\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
