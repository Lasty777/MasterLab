#pragma once
#include "media.hpp"
namespace ml {
enum class OtherFormat:int {AAC,ALAC,AIFF16,AIFF24,CAF,Opus,WavPack,Ac3,Wave64,Vorbis5,Vorbis8,Aac128,Aac320,Opus96,Opus256};
struct FormatInfo {
    const char* name;
    const char* suffix;
    int fixedRate{};
};
inline constexpr std::array<FormatInfo,23> formats{{
    {"WAV · 16-bit",".wav"},{"WAV · 24-bit",".wav"},{"WAV · 32-bit float",".wav"},
    {"FLAC · 16-bit",".flac"},{"FLAC · 24-bit",".flac"},{"MP3 · 192 kbps",".mp3"},
    {"MP3 · 256 kbps",".mp3"},{"MP3 · 320 kbps",".mp3"},
    {"AAC · 256 kbps",".m4a"},{"ALAC · Apple Lossless",".m4a"},{"AIFF · 16-bit",".aiff"},
    {"AIFF · 24-bit",".aiff"},{"CAF · 32-bit float",".caf"},{"Opus · 192 kbps",".opus",48000},
    {"WavPack · Lossless",".wv"},{"Dolby Digital AC-3 · 448 kbps",".ac3",48000},{"Wave64 · 32-bit float",".w64"},
    {"OGG Vorbis · Q5",".ogg",48000},{"OGG Vorbis · Q8",".ogg",48000},{"AAC · 128 kbps",".m4a"},
    {"AAC · 320 kbps",".m4a"},{"Opus · 96 kbps",".opus",48000},{"Opus · 256 kbps",".opus",48000}
}};
inline bool limitedRates(int f){return (f>=5&&f<=8)||f==19||f==20;}
inline int formatRate(int f,int rate){
    return formats[f].fixedRate?formats[f].fixedRate:limitedRates(f)&&rate!=44100&&rate!=48000?48000:rate;
}
struct TemporaryFile{
    Path name;
    explicit TemporaryFile(Path p):name(std::move(p)){}
    TemporaryFile(const TemporaryFile&)=delete;
    ~TemporaryFile(){std::error_code err;if(!name.empty())fs::remove(name,err);}
};
bool isVideo(const Path& file);
bool supported(const Path& file);
string mediaFilter();
// A fallback WAV belongs to this call only. The visitor must not retain its path.
using DecodedFileReader=std::function<void(const Path&,const Progress&)>;
void withDecodedFile(const Path&,const Paths&,const DecodedFileReader&,const Progress& notify={},int audioStream=0);
shared_ptr<Source> importMedia(const Path& file,const Paths& paths,const Progress& notify={},int audioStream=0);
void convert(const Path& pcm,const Path& dest,int format,const Paths& paths,const Progress& notify={});
void runConverter(const Paths&,const Path& source,const vector<string>& args,const Path& output,const Progress& notify={});
}
