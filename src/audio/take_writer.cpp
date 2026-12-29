#include "take_writer.hpp"
#include <fcntl.h>
#ifdef _WIN32
#include <io.h>
#include <sys/stat.h>
#else
#include <unistd.h>
#endif

namespace ml {
TakeWriter::Header TakeWriter::header(int rate,int channels,uint64_t count,bool forceRF64){
    static_assert(sizeof(Frame)==2*sizeof(float));
    uint64_t bytes=count*channels*4;
    bool large=forceRF64||bytes>0xffffffffu-72;
    Header h{};
    auto put=[&](int i,uint64_t v,int n=4){for(int j=0;j<n;++j)h[i+j]=uint8_t(v>>(8*j));};
    std::memcpy(&h[0],large?"RF64":"RIFF",4);put(4,large?0xffffffffu:bytes+72);
    std::memcpy(&h[8],"WAVE",4);
    // EBU Tech 3306. Reserve ds64 before recording so promotion to RF64
    // never moves the audio or requires a second large temporary file.
    std::memcpy(&h[12],large?"ds64":"JUNK",4);put(16,28);
    if(large){put(20,bytes+72,8);put(28,bytes,8);put(36,count,8);}
    std::memcpy(&h[48],"fmt ",4);
    put(52,16);put(56,3,2);put(58,channels,2);put(60,rate);
    put(64,rate*channels*4);put(68,channels*4,2);put(70,32,2);
    std::memcpy(&h[72],"data",4);put(76,large?0xffffffffu:bytes);
    return h;
}
static Error captureFailure(const Path& file){
    return Error(string(tr("Не удалось записать файл. Проверьте свободное место и доступ к папке. ",
                            "Could not write recording. Check disk space and folder permissions. "))+utf8(file));
}
TakeWriter::TakeWriter(const Path& dest,int sr,bool mono):file(dest),rate(sr),channels(mono?1:2){
    if(sr<8000||sr>384000)throw Error(tr("Недопустимая частота записи","Invalid capture rate"));
#ifdef _WIN32
    int fd=_wopen(file.c_str(),_O_BINARY|_O_WRONLY|_O_CREAT|_O_EXCL,_S_IREAD|_S_IWRITE);
    if(fd<0)throw captureFailure(file);
    out=_fdopen(fd,"wb");
    if(!out)_close(fd);
#else
    int fd=::open(file.c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);
    if(fd<0)throw captureFailure(file);
    out=::fdopen(fd,"wb");
    if(!out)::close(fd);
#endif
    auto bytes=header(rate,channels,0);
    if(!out||std::fwrite(bytes.data(),1,bytes.size(),out)!=bytes.size()){
        if(out)std::fclose(out);
        out=nullptr;
        std::error_code ec;fs::remove(file,ec);
        throw captureFailure(file);
    }
}
TakeWriter::~TakeWriter(){
    if(out){
        if(frames)try{checkpoint();}catch(...){}
        std::fclose(out);
        if(!frames){std::error_code ec;fs::remove(file,ec);}
    }
}
void TakeWriter::checkpoint(){
    if(saved==frames)return;
    std::fpos_t tail;
    auto bytes=header(rate,channels,frames);
    if(std::fgetpos(out,&tail)||std::fseek(out,0,SEEK_SET)||
        std::fwrite(bytes.data(),1,bytes.size(),out)!=bytes.size()||std::fflush(out)||
        std::fsetpos(out,&tail))throw captureFailure(file);
    saved=frames;
}
void TakeWriter::write(std::span<const Frame> data){
    if(!out)throw captureFailure(file);
    if(channels==2){
        if(std::fwrite(data.data(),sizeof(Frame),data.size(),out)!=data.size())throw captureFailure(file);
        frames+=data.size();
    }else{
        std::array<float,4096> mono;
        while(!data.empty()){
            size_t n=std::min(data.size(),mono.size());
            for(size_t i=0;i<n;++i)mono[i]=data[i].l;
            if(std::fwrite(mono.data(),sizeof(float),n,out)!=n)throw captureFailure(file);
            data=data.subspan(n);frames+=n;
        }
    }
    if(frames-saved>=uint64_t(rate)*2)checkpoint();
}
void TakeWriter::finish(){
    if(!out||!frames)return;
    checkpoint();
    auto status=std::ferror(out);
    if(std::fclose(std::exchange(out,nullptr))||status)throw captureFailure(file);
}
}
