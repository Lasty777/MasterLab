#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <numbers>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace ml {
namespace fs = std::filesystem;
using std::string;
using std::string_view;
using std::vector;
using std::shared_ptr;
using std::make_shared;
using std::clamp;
using Path = fs::path;
inline std::atomic<bool> english{false};
inline const char* tr(const char* ru,const char* en){return english.load(std::memory_order_relaxed)?en:ru;}
struct Text {
    const char* ru{};const char* en{};
    const char* get()const{return tr(ru,en);}
    operator const char*()const{return get();}
};
using Clock = std::chrono::steady_clock;
using Id = uint64_t;
inline constexpr double pi = std::numbers::pi_v<double>;
inline constexpr int blockMax = 1024;
inline constexpr int maxTracks = 128;
inline constexpr int maxSlots = 48;
inline constexpr int maxEvents = 512;
inline constexpr double minSpan = .00002;
inline double now() { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); }
inline Id newId() {
    static std::atomic<uint64_t> next{uint64_t(std::chrono::system_clock::now().time_since_epoch().count())};
    return next.fetch_add(1, std::memory_order_relaxed);
}
inline Path path(string_view str) {
    return Path(std::u8string_view(reinterpret_cast<const char8_t*>(str.data()), str.size()));
}
inline string utf8(const Path& p) {
    const auto u = p.generic_u8string();
    return {reinterpret_cast<const char*>(u.data()), u.size()};
}
inline string fileUrl(const Path& file) {
    auto absolute=utf8(fs::absolute(file));
    string url="file://";
#ifdef _WIN32
    if(absolute.starts_with("//"))absolute.erase(0,2);
    else url+='/';
#endif
    // RFC 8089. Encode path components as UTF-8 bytes, including literal % and #.
    constexpr char hex[]="0123456789ABCDEF";
    for(unsigned char c:absolute){
        if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||
           c=='/'||c==':'||c=='-'||c=='_'||c=='.'||c=='~')url+=char(c);
        else {url+='%';url+=hex[c>>4];url+=hex[c&15];}
    }
    return url;
}
inline string lower(string s) {
    for (auto& ch : s) if (ch >= 'A' && ch <= 'Z') ch += 32;
    return s;
}
inline string ext(const Path& p) { return lower(utf8(p.extension())); }
inline FILE* openFile(const Path& p, const char* mode) {
#ifdef _WIN32
    return _wfopen(p.c_str(), path(mode).c_str());
#else
    return std::fopen(p.c_str(), mode);
#endif
}
inline float toGain(float db) { return db <= -100 ? 0.f : std::exp2(db * .1660964047443681f); }
inline float toDb(float v) { return 6.020599913279624f * std::log2(std::max(v, 1.e-8f)); }
inline double toLU(double v) { return -.691 + 10 * std::log10(std::max(v, 1.e-16)); }
inline float finite(float x) { return std::isfinite(x) ? x : 0.f; }
inline double finite(double x) { return std::isfinite(x) ? x : 0.; }
inline int64_t frames(double sec, int rate) { return std::llround(sec * rate); }
template<typename... Args> string fmt(const char* form, Args... args) {
    char buf[192];
    int n = std::snprintf(buf, sizeof buf, form, args...);
    if (n <= 0) return {};
    if (n < int(sizeof buf)) return {buf, size_t(n)};
    string result(size_t(n), 0);
    std::snprintf(result.data(), result.size()+1, form, args...);
    return result;
}
inline string timecode(double time, bool precise=true) {
    const auto n = std::llround(std::max(0., time) * 1000.);
    return precise ? fmt("%02lld:%02lld.%03lld", n/60000, (n/1000)%60, n%1000)
                   : fmt("%02lld:%02lld", n/60000, (n/1000)%60);
}
inline string hz(float v) { return v>=1000 ? fmt("%.2f kHz", v/1000.f) : fmt("%.0f Hz", v); }
struct Frame {
    float l{},r{};
    Frame& operator+=(Frame b) {l+=b.l; r+=b.r; return *this;}
    Frame operator+(Frame b) const {return {l+b.l,r+b.r};}
    Frame operator-(Frame b) const {return {l-b.l,r-b.r};}
    Frame operator*(float v) const {return {l*v,r*v};}
    Frame operator*(Frame b) const {return {l*b.l,r*b.r};}
    float peak() const { return std::max(std::abs(l),std::abs(r)); }
    float mid() const {return (l+r)*.5f;}
    float side() const {return (l-r)*.5f;}
};
static_assert(sizeof(Frame)==sizeof(float)*2);
struct Signature {
    int32_t numerator{4},denominator{4};
    double unit()const{return 4./denominator;}
    double quarters()const{return numerator*unit();}
    bool valid()const{return numerator>0&&numerator<=32&&denominator>0&&denominator<=32&&!(denominator&(denominator-1));}
    string text()const{return fmt("%d/%d",numerator,denominator);}
    string position(double beat)const{
        auto pulse=int64_t(std::floor(beat/unit()+1e-6));
        return fmt("%lld.%d",(long long)(pulse/numerator+1),int(pulse%numerator+1));
    }
    bool operator==(const Signature&)const=default;
};
struct BeatClock {
    Signature meter;
    double loopStart{},loopEnd{};
    int32_t recording{},mapped{};
    double ppq{},barStart{},slope{}; // quarter position, downbeat, BPM per second
    double position(int64_t at,int rate,double bpm,int offset=0)const{
        if(!mapped)return (at+offset)*bpm/(60.*rate);
        double dt=double(offset)/rate;
        return ppq+dt*(bpm+.5*slope*dt)/60.;
    }
    double atBar(double q)const{
        auto from=mapped?barStart:0.;
        return from+std::floor((q-from)/meter.quarters()+1e-10)*meter.quarters();
    }
};
struct MidiEvent {
    int32_t sample{};
    uint8_t status{}, key{}, value{}, flags{};
    static constexpr uint8_t Member=1,Initial=2;
    bool member()const{return (flags&Member)!=0;}
};
struct MidiBuffer {
    std::array<MidiEvent,maxEvents> events;
    int count{};
    void add(int32_t sample,uint8_t status,uint8_t key,uint8_t value,uint8_t flags=0) {
        if(count==maxEvents){
            // Preserve a release even on a dense block of per-note curves.
            if((status&240)==128||((status&240)==144&&!value)){
                for(int i=count-1;i>=0;--i)if(events[i].member()&&(events[i].status&240)>=176){
                    events[i]={sample,status,key,value,flags};break;
                }
            }
            return;
        }
        events[count++]={sample,status,key,value,flags};
    }
    void sort(bool offFirst=true) {
        // Keep the player's order for simultaneous note-ons (used by the arpeggiator).
        // Most input is already sorted. Avoid stable_sort's temporary heap storage here.
        auto earlier=[offFirst](auto a,auto b){
            if(a.sample!=b.sample)return a.sample<b.sample;
            if(!offFirst)return false;
            auto order=[](uint8_t status){return (status&240)==128?0:(status&240)==144?2:1;};
            return order(a.status)<order(b.status);
        };
        for(int i=1;i<count;++i)if(earlier(events[i],events[i-1])){
            auto event=events[i];
            auto place=std::upper_bound(events.begin(),events.begin()+i,event,earlier);
            std::move_backward(place,events.begin()+i,events.begin()+i+1);
            *place=event;
        }
    }
};
using Progress = std::function<void(float)>;
inline void progress(const Progress& cb,float v){ if(cb) cb(clamp(v,0.f,1.f)); }
struct Cancelled : std::runtime_error { Cancelled() : std::runtime_error("Операция отменена") {} };
struct Error : std::runtime_error {using runtime_error::runtime_error;};
struct Paths {
    Path binary, data, assets, cache;
    static Paths discover();
};
void replaceFile(const Path& from, const Path& to);
void saveText(const Path& dest, string_view value);
string readText(const Path& src, size_t limit = 64*1024*1024);
string hex(std::span<const uint8_t> data);
vector<uint8_t> unhex(string_view text);
}
