#include "media.hpp"
#include <lame.h>
#include <FLAC/stream_encoder.h>

namespace ml {
struct Writer::Impl {
    Path file,temp;
    FILE* out{};
    Encode opt;
    lame_t lame{};
    FLAC__StreamEncoder* flac{};
    vector<uint8_t> bytes;
    vector<int32_t> integers;
    uint32_t rng{0x71a1b394u};
    uint64_t count{},overs{};
    double error[2]{};
    int bits{};
    bool done{};
    ~Impl() {
        if(lame) lame_close(lame);
        if(flac) FLAC__stream_encoder_delete(flac);
        if(out)std::fclose(out);
        if(!done && !temp.empty()) { std::error_code ec;fs::remove(temp,ec); }
    }
    void raw(const void* ptr,size_t n) {
        if(n && std::fwrite(ptr,1,n,out)!=n) throw Error(tr("Ошибка записи. Проверьте свободное место.","Write failed. Check free disk space."));
    }
    void wavHeader() {
        uint8_t h[44]{};
        auto word=[&](int i,unsigned x){ h[i]=uint8_t(x);h[i+1]=uint8_t(x>>8); };
        auto dword=[&](int i,unsigned x){ word(i,x);word(i+2,x>>16); };
        auto size=uint32_t(count*2*bits/8);
        std::memcpy(h,"RIFF",4);dword(4,36+size);std::memcpy(h+8,"WAVEfmt ",8);dword(16,16);
        word(20,bits==32?3:1);word(22,2);dword(24,opt.rate);dword(28,opt.rate*bits/4);
        word(32,bits/4);word(34,bits);std::memcpy(h+36,"data",4);dword(40,size);
        if(std::fseek(out,0,SEEK_SET)!=0) throw Error(tr("Ошибка завершения WAV","Could not finalize WAV"));
        raw(h,44);
    }
    float uniform() {
        rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;
        return float(rng>>8)*(1.f/16777216);
    }
    void encode(std::span<const Frame> data) {
        if(data.empty())return;
        if(done)throw Error(tr("Файл уже закрыт","File already closed"));
        auto samples=reinterpret_cast<const float*>(data.data());
        size_t n=data.size()*2;
        if(!lame && !flac && (count+data.size())*(bits/4)>0xffffffffu-36)
            throw Error(tr("WAV превысил 4 ГБ. Используйте FLAC или экспортируйте по частям.","WAV exceeds 4 GB. Use FLAC or export in sections."));
        count+=data.size();
        for(size_t i=0;i<n;++i)if(std::abs(samples[i])>1.f)++overs;
        if(lame) {
            bytes.resize((data.size()*5)/4+8192);
            int k=lame_encode_buffer_interleaved_ieee_float(lame,samples,int(data.size()),bytes.data(),int(bytes.size()));
            if(k<0) throw Error(tr("Не удалось закодировать MP3","Could not encode MP3"));
            raw(bytes.data(),size_t(k));return;
        }
        if(bits==32){raw(samples,data.size_bytes());return;}
        integers.resize(n);
        int scale=1<<(bits-1);
        for(size_t i=0;i<n;++i) {
            double sample=clamp(finite(samples[i]),-1.f,1.f)*scale;
            const auto channel=i&1;
            // Keep each channel's previous error in LSBs. TPDF is inside
            // the loop, so the dither also follows 1 - 0.86 z^-1.
            const double adjusted=sample-0.86*error[channel];
            double dither=0;
            if(opt.dither){
                const auto a=uniform(),b=uniform();
                dither=a-b;
            }
            const auto q=std::lrint(adjusted+dither);
            integers[i]=int32_t(clamp<long>(q,-scale,scale-1));
            if(opt.dither&&opt.shaped)
                error[channel]=q==integers[i]?double(q)-adjusted:0;
        }
        if(flac) {
            if(!FLAC__stream_encoder_process_interleaved(flac,integers.data(),unsigned(data.size())))
                throw Error(tr("Не удалось закодировать FLAC","Could not encode FLAC"));
            return;
        }
        bytes.resize(n*bits/8);auto* dst=bytes.data();
        for(int32_t x:integers){
            *dst++=uint8_t(x);*dst++=uint8_t(x>>8);
            if(bits==24)*dst++=uint8_t(x>>16);
        }
        raw(bytes.data(),bytes.size());
    }
};
Writer::Writer(Path dest,Encode opt,uint64_t sampleFrames) : p(std::make_unique<Impl>()) {
    if(opt.rate<8000||opt.rate>384000) throw Error(tr("Недопустимая частота экспорта","Invalid export sample rate"));
    p->file=std::move(dest);p->opt=opt;
    p->temp=p->file;p->temp+=path("."+std::to_string(newId())+".part");
    p->out=openFile(p->temp,"w+b");
    if(!p->out) throw Error(tr("Не удалось создать файл. Проверьте папку назначения.","Could not create the file. Check the destination folder."));
    auto f=opt.format;
    p->bits=(f==Format::Wav16||f==Format::Flac16)?16:f==Format::Float32?32:24;
    if(isMp3(f)){
        if(opt.rate!=44100&&opt.rate!=48000) throw Error(tr("Для MP3 выберите 44,1 или 48 кГц","Choose 44.1 or 48 kHz for MP3"));
        p->lame=lame_init();
        if(!p->lame)throw Error(tr("Не удалось открыть кодировщик MP3","Could not start the MP3 encoder"));
        lame_set_num_channels(p->lame,2);
        lame_set_in_samplerate(p->lame,opt.rate);lame_set_out_samplerate(p->lame,opt.rate);
        lame_set_brate(p->lame,f==Format::Mp3192?192:f==Format::Mp3256?256:320);
        lame_set_quality(p->lame,2);lame_set_bWriteVbrTag(p->lame,1);
        if(sampleFrames && sampleFrames<=0xffffffffu) lame_set_num_samples(p->lame,static_cast<unsigned long>(sampleFrames));
        if(lame_init_params(p->lame)<0) throw Error(tr("Ошибка параметров MP3","Invalid MP3 options"));
    }else if(isFlac(f)){
        p->flac=FLAC__stream_encoder_new();
        if(!p->flac)throw Error(tr("Не удалось открыть кодировщик FLAC","Could not start the FLAC encoder"));
        FLAC__stream_encoder_set_channels(p->flac,2);
        FLAC__stream_encoder_set_bits_per_sample(p->flac,p->bits);
        FLAC__stream_encoder_set_sample_rate(p->flac,opt.rate);
        FLAC__stream_encoder_set_compression_level(p->flac,5);
        if(sampleFrames) FLAC__stream_encoder_set_total_samples_estimate(p->flac,sampleFrames);
        auto init=FLAC__stream_encoder_init_FILE(p->flac,p->out,nullptr,nullptr);
        p->out=nullptr;
        if(init!=FLAC__STREAM_ENCODER_INIT_STATUS_OK) throw Error(tr("Ошибка параметров FLAC","Invalid FLAC options"));
    }else p->wavHeader();
}
Writer::~Writer()=default;
void Writer::write(std::span<const Frame> data) {
    while(!data.empty()) {
        auto n=std::min<size_t>(data.size(),65536);
        p->encode(data.first(n));data=data.subspan(n);
    }
}
uint64_t Writer::clipped() const {return p->overs;}
void Writer::finish() {
    if(p->done)return;
    if(!p->count)throw Error(tr("Нет данных для записи","No data to write"));
    if(p->lame){
        p->bytes.resize(16384);
        int n=lame_encode_flush(p->lame,p->bytes.data(),int(p->bytes.size()));
        if(n<0) throw Error(tr("Ошибка завершения MP3","Could not finalize MP3"));
        p->raw(p->bytes.data(),size_t(n));
        lame_mp3_tags_fid(p->lame,p->out);
    }else if(p->flac){
        if(!FLAC__stream_encoder_finish(p->flac))throw Error(tr("Ошибка завершения FLAC","Could not finalize FLAC"));
    }else p->wavHeader();
    if(p->out){
        bool failed=std::ferror(p->out)!=0;
        if(std::fclose(p->out)!=0)failed=true;
        p->out=nullptr;
        if(failed)throw Error(tr("Не удалось записать файл целиком","Could not write the entire file"));
    }
    replaceFile(p->temp,p->file);p->done=true;
}
}
