#include "media.hpp"
#include "ma.h"
#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace ml {
class MappedPCM {
    size_t size{};
    const Frame* buffer{};
#ifdef _WIN32
    HANDLE fd{INVALID_HANDLE_VALUE}, mapping{};
#else
    int fd{-1};
#endif
public:
    explicit MappedPCM(const Path& directory) {
        fs::create_directories(directory);
        const auto fn=directory/("ml-"+std::to_string(newId())+".pcm");
#ifdef _WIN32
        fd=CreateFileW(fn.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_DELETE,
                       nullptr,CREATE_NEW,FILE_FLAG_DELETE_ON_CLOSE,nullptr);
        if(fd==INVALID_HANDLE_VALUE) throw Error(tr("Не удалось создать временный файл аудио","Could not create a temporary audio file"));
#else
        fd=::open(fn.c_str(),O_RDWR|O_CREAT|O_EXCL|O_CLOEXEC,0600);
        if(fd<0) throw Error(tr("Не удалось создать временный файл аудио","Could not create a temporary audio file"));
        ::unlink(fn.c_str());
#endif
    }
    void append(std::span<const Frame> frames) {
        size_t remaining=frames.size_bytes();
        auto src=reinterpret_cast<const char*>(frames.data());
        while(remaining) {
#ifdef _WIN32
            DWORD n{};
            if(!WriteFile(fd,src,DWORD(remaining),&n,nullptr)||!n) throw Error(tr("Мало места для кэша аудио","Not enough space for the audio cache"));
#else
            auto n=::write(fd,src,remaining);
            if(n<0 && errno==EINTR) continue;
            if(n<=0) throw Error(tr("Мало места для кэша аудио","Not enough space for the audio cache"));
#endif
            remaining-=n;src+=n;size+=n;
        }
    }
    const Frame* map() {
#ifdef _WIN32
        mapping=CreateFileMappingW(fd,nullptr,PAGE_READONLY,0,0,nullptr);
        if(mapping) buffer=static_cast<const Frame*>(MapViewOfFile(mapping,FILE_MAP_READ,0,0,0));
#else
        auto* addr=::mmap(nullptr,size,PROT_READ,MAP_PRIVATE,fd,0);
        if(addr!=MAP_FAILED) buffer=static_cast<const Frame*>(addr);
#endif
        if(!buffer) throw Error(tr("Не удалось открыть кэш аудио","Could not open the audio cache"));
        return buffer;
    }
    ~MappedPCM() {
#ifdef _WIN32
        if(buffer)UnmapViewOfFile(buffer);
        if(mapping)CloseHandle(mapping);
        if(fd!=INVALID_HANDLE_VALUE)CloseHandle(fd);
#else
        if(buffer)::munmap(const_cast<Frame*>(buffer),size);
        if(fd>=0)::close(fd);
#endif
    }
};

PCMStore::PCMStore(Path cache,int rate):folder(std::move(cache)),src(make_shared<Source>()){
    if(rate<8000||rate>384000)throw Error(tr("Неверная частота звука","Invalid sample rate"));
    src->rate=rate;src->channels=2;src->bits=32;
}
void PCMStore::append(std::span<const Frame> audio){
    if(!src)throw Error(tr("Поток PCM закрыт","PCM stream closed"));
    if(!src->backing&&src->count+int64_t(audio.size())>512*1024){
        src->backing=make_shared<MappedPCM>(folder);
        src->backing->append(src->small);
        vector<Frame>().swap(src->small);
    }
    if(src->backing)src->backing->append(audio);
    else src->small.insert(src->small.end(),audio.begin(),audio.end());
    src->count+=int64_t(audio.size());
}
shared_ptr<Source> PCMStore::finish(const Progress& cb,bool peaks){
    if(!src||!src->count)throw Error(tr("Нет данных для прослушивания","No audio for preview"));
    auto s=std::move(src);
    s->samples=s->backing?s->backing->map():s->small.data();
    if(peaks)s->buildPeaks(cb);else progress(cb,1.f);
    return s;
}

static constexpr int peakBlock=128;
static Peak peakOf(const Frame* v, int64_t count) {
    Peak p{};
    float variation=0,total=0;
    Frame prev{};
    for(int64_t i=0;i<count;++i) {
        auto s=v[i];
        p.lo=std::min(p.lo,std::min(s.l,s.r));
        p.hi=std::max(p.hi,std::max(s.l,s.r));
        variation+=(s-prev).peak(); total+=s.peak();prev=s;
    }
    p.air=clamp(variation/(total+.000001f),0.f,1.f);
    return p;
}
void Source::buildPeaks(const Progress& cb) {
    auto& first=levels.emplace_back();
    first.reserve(size_t((count+peakBlock-1)/peakBlock));
    // Compare decoded stereo samples when relinking, without rereading the file on every save.
    uint64_t digest=14695981039346656037ull;
    for(int64_t i=0;i<count;i+=peakBlock) {
        auto n=std::min<int64_t>(peakBlock,count-i);
        auto x=peakOf(samples+i,n);
        for(int64_t j=0;j<n;++j)digest=std::rotl(digest^std::bit_cast<uint64_t>(samples[i+j]),29)*0x9e3779b185ebca87ull;
        peak=std::max(peak,std::max(x.hi,-x.lo));
        first.push_back(x);
        if((i&0xfffff)==0) progress(cb,.82f+.17f*float(double(i)/count));
    }
    fingerprint=digest?digest:1;
    while(levels.back().size()>1) {
        vector<Peak> next;
        const auto& prev=levels.back();
        next.reserve((prev.size()+1)/2);
        for(size_t i=0;i<prev.size();i+=2) {
            auto a=prev[i];
            if(i+1<prev.size()) {
                const auto& b=prev[i+1];
                a.lo=std::min(a.lo,b.lo);a.hi=std::max(a.hi,b.hi);a.air=(a.air+b.air)*.5f;
            }
            next.push_back(a);
        }
        levels.push_back(std::move(next));
    }
    progress(cb,1.f);
}
Peak Source::overview(int64_t start,int64_t end) const {
    start=std::max<int64_t>(0,start);end=std::min(count,end);
    if(end<=start || !samples)return {};
    if(levels.empty()||end-start<peakBlock*2) return peakOf(samples+start,end-start);
    int level=0;
    int64_t step=peakBlock;
    while(step*6<=end-start && level+1<int(levels.size())) {step*=2;++level;}
    Peak p{};
    const auto& l=levels[level];
    for(int64_t i=start/step;i<=(end-1)/step;++i) p.include(l[size_t(i)]);
    return p;
}

bool isAudioFile(const Path& p) {
    auto e=ext(p);
    return e==".wav"||e==".wave"||e==".mp3"||e==".flac"||e==".ogg"||e==".oga";
}
shared_ptr<Source> Source::fromPCM(vector<Frame> data,int r,Path file) {
    if(data.empty()||r<8000||r>384000) throw Error(tr("Пустой источник или недопустимая частота","Empty source or invalid sample rate"));
    auto s=make_shared<Source>();
    s->small=std::move(data);s->file=std::move(file);s->rate=r;
    s->count=s->small.size();s->samples=s->small.data();s->bits=32;s->channels=2;
    s->buildPeaks({});
    return s;
}
void decodeAudio(const Path& file,const DecodeBlock& consume,const Progress& cb) {
    if(!isAudioFile(file)) throw Error(tr("Поддерживаются WAV, FLAC, MP3 и Ogg Vorbis","Supported native formats are WAV, FLAC, MP3 and Ogg Vorbis"));
    if(!fs::is_regular_file(file)) throw Error(string(tr("Не найден файл ","File not found — "))+utf8(file));
    DecodeInfo info;
    auto decoder=std::make_unique<ma_decoder>();
    ma_decoder_config cfg=ma_decoder_config_init(ma_format_f32,2,0);
#ifdef _WIN32
    auto result=ma_decoder_init_file_w(file.c_str(),&cfg,decoder.get());
#else
    auto result=ma_decoder_init_file(file.c_str(),&cfg,decoder.get());
#endif
    if(result!=MA_SUCCESS) throw Error(string(tr("Не удалось декодировать ","Could not decode "))+utf8(file.filename()));
    struct Finish {ma_decoder* d; ~Finish(){ma_decoder_uninit(d);}} finish{decoder.get()};
    info.rate=int(decoder->outputSampleRate);
    info.channels=int(decoder->converter.channelsIn);
    if(info.rate<8000||info.rate>384000) throw Error(tr("Ожидалась частота от 8 до 384 кГц","Expected a sample rate between 8 and 384 kHz"));
    if(info.channels>2) throw Error(tr("Для мастеринга нужен моно- или стереофайл","Use a mono or stereo file for mastering"));
    if(ext(file)==".wav"||ext(file)==".wave") {
        std::ifstream in(file,std::ios::binary);
        char id[4];uint32_t len{};
        in.seekg(12);
        for(int i=0;i<128 && in.read(id,4).read(reinterpret_cast<char*>(&len),4);++i) {
            if(!std::memcmp(id,"fmt ",4)&&len>=16) {
                uint16_t bits=0;in.seekg(14,std::ios::cur);in.read(reinterpret_cast<char*>(&bits),2);
                info.bits=bits;break;
            }
            in.seekg(int64_t(len)+(len&1),std::ios::cur);
        }
    }
    ma_uint64 total=0;
    ma_decoder_get_length_in_pcm_frames(decoder.get(),&total);
    vector<Frame> buf(16384);
    info.estimatedFrames=uint64_t(total);
    int64_t count=0;
    while(true) {
        ma_uint64 n{};
        auto code=ma_decoder_read_pcm_frames(decoder.get(),buf.data(),buf.size(),&n);
        if(code!=MA_SUCCESS && code!=MA_AT_END)throw Error(string(tr("Ошибка декодирования ","Decoding failed — "))+utf8(file.filename()));
        if(!n)break;
        for(size_t i=0;i<n;++i) {
            auto& x=buf[i];
            x.l=clamp(finite(x.l),-32.f,32.f);x.r=clamp(finite(x.r),-32.f,32.f);
        }
        consume(info,{buf.data(),size_t(n)});
        count+=int64_t(n);
        progress(cb,total?std::min(1.f,float(double(count)/total)):.25f);
        if(code==MA_AT_END) break;
    }
    if(!count) throw Error(string(tr("В файле нет звука — ","File contains no audio — "))+utf8(file.filename()));
    progress(cb,1);
}

shared_ptr<Source> Source::read(const Path& file,const Path& cache,const Progress& cb) {
    auto s=make_shared<Source>();
    s->file=fs::absolute(file);
    std::error_code ec;
    auto bytes=fs::file_size(s->file,ec);
    if(!ec)s->fileBytes=bytes;
    constexpr int64_t memoryFrames=512*1024;
    decodeAudio(file,[&](const DecodeInfo& info,std::span<const Frame> audio){
        if(!s->count){
            s->rate=info.rate;s->channels=info.channels;s->bits=info.bits;
            s->small.reserve(size_t(std::min<uint64_t>(info.estimatedFrames,memoryFrames)));
        }
        if(!s->backing && s->count+int64_t(audio.size())>memoryFrames){
            s->backing=make_shared<MappedPCM>(cache);
            s->backing->append(s->small);vector<Frame>().swap(s->small);
        }
        if(s->backing)s->backing->append(audio);
        else s->small.insert(s->small.end(),audio.begin(),audio.end());
        s->count+=int64_t(audio.size());
    },[&](float x){progress(cb,.82f*x);});
    s->samples=s->backing?s->backing->map():s->small.data();
    s->buildPeaks(cb);
    return s;
}

SincTable::SincTable(double ratio) {
    double cutoff=std::min(1.,1./ratio);
    if(ratio>1.)cutoff*=.955;
    for(int i=0;i<=phases;++i) {
        double sum=0;
        for(int j=0;j<taps;++j) {
            double t=j-(taps/2-1)-double(i)/phases;
            double w=.42+.5*std::cos(pi*t/(taps/2))+.08*std::cos(2*pi*t/(taps/2));
            double a=pi*t*cutoff;
            double c=w*cutoff*(std::abs(a)<1.e-10?1.:std::sin(a)/a);
            coeff[i][j]=float(c);sum+=c;
        }
        for(float& c:coeff[i])c/=float(sum);
    }
}
Frame SincTable::read(const Source& s,double frame) const {
    auto base=int64_t(std::floor(frame));
    auto* c=coeff[int((frame-base)*phases+.5)];
    base-=taps/2-1;
    Frame y{};
    if(base>=0 && base+taps<=s.count){
        const Frame* f=s.samples+base;
        for(int j=0;j<taps;++j)y+=f[j]*c[j];
    } else for(int j=0;j<taps;++j)y+=s[base+j]*c[j];
    return y;
}
}
