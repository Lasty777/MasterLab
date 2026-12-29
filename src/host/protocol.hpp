#pragma once
#include "common.hpp"
#include <type_traits>

namespace ml::plug {
inline constexpr uint32_t version=0x4d4c3209;
inline constexpr int maxState=8*1024*1024, pageSize=64, maxClasses=256;
enum class Kind:int32_t {Vst2=2,Vst3=3};
enum class Command:int32_t {Idle, OpenEditor, CloseEditor, Parameters, Set, Save, Restore, Prepare, Quit, SaveProgram};
enum class Signal:int {Process, Done, Control, Response, Ready};

template<size_t N> void copy(char (&dst)[N],string_view source) {
    auto n=std::min(N-1,source.size());
    if(n)std::memcpy(dst,source.data(),n);
    dst[n]=0;
}
template<size_t N> string str(const char (&a)[N]) {
    return string(a,std::find(a,a+N,'\0'));
}

struct Description {
    char name[192],vendor[128],uid[48];
    int32_t instrument;
};
struct Parameter {
    char name[112],text[96];
    float value;
    int32_t index,flags;
    uint32_t id;
};
enum class EditPhase:int32_t {Begin,Value,End};
struct EditorMove {
    uint32_t id{};
    int32_t index{};
    float before{},value{};
    EditPhase phase{};
    int32_t held{};
    double stamp{};
    char name[96]{};
};
static_assert(sizeof(EditorMove)==128);
static_assert(std::atomic<uint32_t>::is_always_lock_free&&sizeof(std::atomic<uint32_t>)==4);
// The plug-in message thread is the sole producer. The studio consumes
// UI gestures independently from the audio and RPC buffers.
struct alignas(64) EditorFeed {
    static constexpr uint32_t capacity=256;
    alignas(64) std::atomic<uint32_t> head{};
    std::atomic<uint32_t> lost{};
    alignas(64) std::atomic<uint32_t> tail{};
    alignas(64) EditorMove events[capacity]{};
    bool push(const EditorMove& edge){
        auto h=head.load(std::memory_order_relaxed);
        if(h-tail.load(std::memory_order_acquire)>=capacity){
            lost.fetch_add(1,std::memory_order_relaxed);return false;
        }
        events[h%capacity]=edge;
        head.store(h+1,std::memory_order_release);
        return true;
    }
    bool pop(EditorMove& edge){
        auto t=tail.load(std::memory_order_relaxed);
        if(t==head.load(std::memory_order_acquire))return false;
        edge=events[t%capacity];
        tail.store(t+1,std::memory_order_release);
        return true;
    }
};
static_assert(sizeof(EditorFeed)==128+EditorFeed::capacity*sizeof(EditorMove));
struct Change {
    struct Knot {int32_t sample;float value;};
    uint32_t id;
    float begin,end;
    int32_t count{};
    Knot knots[14]{};
};
static_assert(sizeof(Change)==128);
// The on-wire layout has no pointers or compiler-dependent size_t fields.
struct alignas(64) Wire {
    uint32_t tag,bytes,owner;
    int32_t probe,rate,mode;
    Kind kind;
    int32_t classCount;
    char location[8192],uid[48],error[1024];
    Description classes[maxClasses];
    alignas(64) int32_t ready,alive,latency,numParameters,editor,editorOpen,revision,hasInput,hasOutput;
    alignas(64) int64_t frame;
    double bpm;
    int64_t continuous;
    BeatClock clock;
    int32_t samples,eventCount,good,transport;
    MidiEvent events[maxEvents];
    int32_t auxiliary,hasSide,changeCount;
    Change changes[maxEvents];
    alignas(64) float side[2][blockMax];
    alignas(64) float in[2][blockMax],out[2][blockMax];
    alignas(64) Command command;
    int32_t index,returned,ok,stateSize;
    float value;
    Parameter params[pageSize];
    EditorFeed edits;
    alignas(64) uint8_t state[maxState];
};
static_assert(std::is_standard_layout_v<Wire>);
static_assert(sizeof(MidiEvent)==8);
static_assert(sizeof(Wire)%64==0);

class Channel {
    struct Impl;
    std::unique_ptr<Impl> p;
public:
    Wire* data{};
    string token;
    explicit Channel(string existing={});
    ~Channel();
    void post(Signal);
    bool wait(Signal,int timeoutMs);
    bool parentAlive();
};
struct Info {
    Path file;
    string name,vendor,uid;
    Kind kind{Kind::Vst3};
    bool instrument{};
    int bits{64};
    string label() const {return kind==Kind::Vst3?"VST3":"VST2";}
};
bool isPlugin(const Path& file);
Path binaryIn(const Path& path);
int architecture(const Path& path);
vector<Path> standardFolders();
vector<Path> candidates(const vector<Path>& folders);
class Bridge {
    struct Impl;
    std::unique_ptr<Impl> p;
    explicit Bridge(std::unique_ptr<Impl> instance);
public:
    ~Bridge();
    static vector<Info> inspect(const Path& programDir,const Path& file,int timeoutMs=15000);
    static shared_ptr<Bridge> create(const Path& programDir,const Info& info,int rate,
                                     std::span<const uint8_t> state={});
    bool process(Frame* audio,int n,int64_t frame,double bpm,const MidiBuffer& notes,bool offline,
                 std::span<const Change> automation={},const Frame* side=nullptr,BeatClock clock={});
    bool hasSidechain() const;
    bool prepare(int rate,bool offline);
    bool openEditor();
    bool closeEditor();
    bool hasEditor() const;
    bool editorOpen() const;
    int parameterCount() const;
    vector<Parameter> parameters(int start);
    bool set(int index,float normalized);
    vector<uint8_t> save(bool program=false,int32_t* version=nullptr);
    bool restore(std::span<const uint8_t> state);
    int latency() const;
    int revision() const;
    bool editorMove(EditorMove&);
    uint32_t lostEdits();
    void forgetEdits();
    bool healthy() const;
    string message() const;
};
}
