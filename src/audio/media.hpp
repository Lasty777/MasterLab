#pragma once
#include "common.hpp"

namespace ml {
struct Peak {
    float lo{},hi{},air{};
    void include(const Peak& other) {
        lo=std::min(lo,other.lo);hi=std::max(hi,other.hi);
        air=std::max(air,other.air);
    }
};
class MappedPCM;
struct DecodeInfo {
    int rate{},channels{},bits{};
    uint64_t estimatedFrames{};
};
using DecodeBlock=std::function<void(const DecodeInfo&,std::span<const Frame>)>;
void decodeAudio(const Path&,const DecodeBlock&,const Progress& cb={});
struct Source {
    Path file;
    int rate{},channels{},bits{};
    int64_t count{};
    uint64_t fingerprint{},fileBytes{};
    float peak{};
    double duration() const { return rate ? double(count)/rate : 0; }
    Frame operator[](int64_t idx) const {return idx>=0 && idx<count ? samples[idx] : Frame{};}
    const Frame* samples{};
    Peak overview(int64_t start,int64_t end) const;
    static shared_ptr<Source> read(const Path& file,const Path& cache,const Progress& cb={});
    static shared_ptr<Source> fromPCM(vector<Frame> data,int rate,Path file={});
private:
    friend class PCMStore;
    vector<Frame> small;
    shared_ptr<MappedPCM> backing;
    vector<vector<Peak>> levels;
    void buildPeaks(const Progress& cb);
};
// Temporary 32-bit stereo rendering. Long streams spill to a process-private
// mapping that is released as soon as the last consumer lets go.
class PCMStore {
    Path folder;
    shared_ptr<Source> src;
public:
    PCMStore(Path cache,int rate);
    PCMStore(const PCMStore&)=delete;
    void append(std::span<const Frame> audio);
    shared_ptr<Source> finish(const Progress& cb={},bool peaks=true);
};
bool isAudioFile(const Path& p);
struct SincTable {
    static constexpr int taps=48, phases=512;
    float coeff[phases+1][taps]{};
    explicit SincTable(double ratio);
    Frame read(const Source&,double frame) const;
};
enum class Format : int { Wav16,Wav24,Float32,Flac16,Flac24,Mp3192,Mp3256,Mp3320 };
inline bool isMp3(Format f){return int(f)>=int(Format::Mp3192);}
inline bool isFlac(Format f){return f==Format::Flac16||f==Format::Flac24;}
inline const char* extension(Format f){return isMp3(f)?".mp3":isFlac(f)?".flac":".wav";}
struct Encode {
    Format format{Format::Wav24};
    int rate{48000};
    bool dither{true},shaped{};
};
class Writer {
public:
    Writer(Path destination,Encode options,uint64_t sampleFrames=0);
    Writer(const Writer&)=delete;
    ~Writer();
    void write(std::span<const Frame> samples);
    void finish();
    uint64_t clipped() const;
private:
    struct Impl;
    std::unique_ptr<Impl> p;
};
}
