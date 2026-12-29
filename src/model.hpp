#pragma once
#include "audio/converter.hpp"
#include "host/protocol.hpp"
#include "series.hpp"
#include "patterns.hpp"
#include "timing.hpp"
#include "midi_route.hpp"
#include <map>
#include <set>

namespace ml {
enum class Fx:int {
    Eq,Graphic,Filter,Tilt,Dynamic,Comp,Multiband,Gate,DeEss,Transient,Saturate,Exciter,
    Stereo,Imager,Bass,Clipper,Limiter,Utility,Delay,Room,Chorus,Phaser,Tremolo,Crush,FourBand,Rotate,Poly,Arp,Convolution,Echo,Parallel,Spectral,Plugin,Count
};
constexpr int pluginFileId=24;
inline int storedDevice(Fx kind){
    if(kind==Fx::Plugin)return pluginFileId;
    return int(kind)+(int(kind)>=pluginFileId);
}
inline Fx loadDevice(int kind){
    if(kind==pluginFileId)return Fx::Plugin;
    return Fx(kind-(kind>pluginFileId));
}
constexpr int bandOffset(int i){return 4+i*11;}
enum class Unit:int {dB,Hz,Ms,Ratio,Percent,Q,Times,DbOct,Semitone,Second,LUFS,TruePeak,Plain,Division};
struct Param {
    Text title;
    float min{},max{},initial{},step{};
    Unit unit{Unit::Plain};
    bool log{};
    string value(float v) const;
    float normalized(float x)const;
    float actual(float x)const;
    float safe(float x)const;
};
struct Device {
    Text name,summary;
    vector<Param> args;
    float mix{1};
};
const Device& device(Fx type);
constexpr int bands=8, eqStride=6, maxParams=48;
constexpr std::array<float,20> graphicHz={31,44,63,88,125,177,250,354,500,707,1000,1414,2000,2828,4000,5657,8000,11314,16000,20000};
enum class FilterType:int {Bell,LowShelf,HighShelf,HighPass,LowPass,Notch,BandPass};
const char* filterName(int kind);
const char* channelName(int ch);
struct Impulse {
    static constexpr int spaces=7;
    static constexpr double maxTime=8.;
    int preset{};
    Path file;
    shared_ptr<Source> src;
    double start{},end{}; // seconds. An unset end extends to the file end or the maximum window.
    float size{100},attack{},slope{};
    bool reverse{},normalize{true};
    bool missing()const{return preset<0&&!src;}
    bool operator==(const Impulse&)const=default;
};
enum class SplitMode {Blend,Sum,Zones,MidSide,LeftRight,Bands2,Bands3,Bands4,Count};
struct Branches {
    SplitMode mode{};
    int count{2};
    std::array<float,3> cuts{140,1100,6200};
    std::array<string,4> names;
    bool power{};
    int size()const{
        if(mode>=SplitMode::Bands2)return 2+int(mode)-int(SplitMode::Bands2);
        return mode>=SplitMode::MidSide?2:clamp(count,2,4);
    }
    bool bands()const{return mode>=SplitMode::Bands2;}
    void constrain(int rate);
    string name(int branch)const;
    bool operator==(const Branches&)const=default;
};
namespace split {
enum Param {Level,Balance,Width,Active,Solo,Flip,First,Last,FadeIn,FadeOut,Stride};
constexpr int selector=0,output=1;
constexpr int part(int index,int arg=0){return 2+Stride*index+arg;}
const char* title(SplitMode);
}
struct Slot {
    Id id{newId()};
    Fx type{Fx::Eq};
    bool enabled{true};
    float mix{1};
    std::array<float,maxParams> p{};
    bool assisted{};
    shared_ptr<const Impulse> impulse;
    int phase{},oversampling{1}; // 0 IIR, 1..3 linear-phase lengths. 1/2/4/8 times oversampling.
    int resolution{2048}; // Spectral dynamics FFT size. A setup change, never automated.
    Id sidechain{};
    Id parent{}; // Parent parallel device in this bus, 0 for serial processing.
    int branch{};
    shared_ptr<const Branches> split;
    plug::Info info;
    shared_ptr<plug::Bridge> plugin;
    shared_ptr<const vector<uint8_t>> state;
    bool detachedForRender{}; // Runtime-only. Never loaded from a project file.
    Slot(Fx type=Fx::Eq);
    void reset();
    string name() const {return type==Fx::Plugin?info.name:device(type).name.get();}
    bool branchable()const{return type!=Fx::Parallel&&type!=Fx::Arp&&!generator();}
    bool generator()const{return type==Fx::Poly||(type==Fx::Plugin&&info.instrument);}
    bool missing()const{return type==Fx::Plugin&&(!plugin||!plugin->healthy());}
};
using Chain=vector<Slot>;
namespace split {
Device definition();
void zones(Slot&,int count);
void order(Chain&);
bool assign(Chain&,Id child,Id parent,int branch,bool before=false);
float weight(const float* row,float selector);
}
Chain masterPreset(int index);
const vector<Text>& presetNames();
Slot* findSlot(Chain& chain,Id id);
namespace mpe { struct Gesture; }
struct Note {
    double beat{},length{1};
    int key{60},velocity{100};
    float chance{1};
    bool muted{};
    Id id{newId()};
    int8_t deviation{};
    uint8_t release{};
    shared_ptr<const mpe::Gesture> gesture;
    bool operator==(const Note&)const=default;
};
enum class Curve:int {Inherit=-1,Line,Power,Smooth,EqualPower,EqualSmooth,Root};
constexpr int fadeCurves=int(Curve::Root)+1;
const char* fadeName(Curve);
float fadeLevel(Curve,float phase,float bend=0);
struct FadeShape {
    Curve law{Curve::Inherit};
    float bend{};
    double from{},to{1};
    bool partial()const{return from>0||to<1;}
    bool custom()const{return law!=Curve::Inherit||bend!=0||partial();}
    void resetRange(){from=0;to=1;}
};
enum class FollowKind:int {Loop,Stop,Next,Previous,First,Last,Jump,Any,Other,Restart};
struct Follow {
    FollowKind kind{FollowKind::Loop};
    int repeats{1},target{},chance{100};
    double beats{}; // zero follows clip length, or the longest clip of the scene
};
struct Scene {
    string name;
    int color{-1};
    Follow follow;
    bool stopEmpty{true};
};
struct WarpPoint {double source{},beat{};};
struct WarpMap {
    shared_ptr<Source> src;
    Path file;
    int stream{};
    double offset{},duration{},beats{},tempo{120};
    float transpose{};
    bool reverse{},formant{},follow{true};
    vector<WarpPoint> markers;
    shared_ptr<const TempoMap> rendered;
    Timebase localTime()const{Timebase t(tempo);t.tempoMap=rendered;return t;}
    double renderLength()const{return localTime().seconds(beats);}
    double beatAtFraction(double portion)const{
        if(!rendered)return beats*portion;
        auto t=localTime();
        return t.quarter(t.seconds(beats)*portion);
    }
    double sourceAtBeat(double beat)const;
    double beatAtSource(double second)const;
    void setBeats(double length);
    int insert(double source);
    void move(int index,double beat);
    bool valid()const;
};
inline constexpr int pitchBend=128,channelPressure=129,programChange=130,polyPressure=131;
struct MidiPoint {
    double beat{};
    int value{};
    bool operator==(const MidiPoint&)const=default;
};
using Controllers=std::map<int,Series<MidiPoint>>;
struct MidiExpression {
    float volume{1},expression{1},pan{},wheel{},pressure{};
    bool sustain{};
    Frame balance{1,1};
    void set(int cc,int value){
        switch(cc){
            case 1:wheel=value/127.f;return;
            case 7:volume=value/127.f;break;
            case 10:pan=(value-64)/(value<64?64.f:63.f);break;
            case 11:expression=value/127.f;break;
            case 64:sustain=value>=64;return;
            case 121:*this={};return;
            default:return;
        }
        balance=Frame{std::min(1.f,1-pan),std::min(1.f,1+pan)}*(volume*expression);
    }
};
inline int controlMax(int control){return control==pitchBend?16383:127;}
inline int controlBase(int control){return control==pitchBend?8192:control==10?64:control==7||control==11?127:0;}
MidiEvent controllerEvent(int type,int value,int position=0,int channel=0);
void setController(Controllers&,int type,double beat,int value,double tolerance=.00005);
void appendControls(MidiBuffer&,const Controllers&,int64_t start,int64_t stop,int64_t head,int size,int rate,const Timebase&,bool seek,int channel=0);
struct TuneMap;
struct ClipEnvelopes;
struct PatternLink {
    Id pattern{},track{},clip{},group{};
    int ordinal{};
    double beats{};
    Series<Note> notes;
};
struct Clip {
    shared_ptr<const PatternLink> origin;
    Id id{newId()};
    shared_ptr<const ClipEnvelopes> envelopes;
    shared_ptr<const TuneMap> tuning;
    shared_ptr<const WarpMap> warp;
    string name;
    Path file;
    int stream{};
    shared_ptr<Source> src;
    double start{},offset{},duration{},speed{1};
    float gain{},fadeIn{},fadeOut{};
    Curve curve{Curve::Smooth};
    FadeShape inShape,outShape;
    Curve edgeCurve(bool start)const{
        auto law=(start?inShape:outShape).law;
        return law==Curve::Inherit?curve:law;
    }
    void bothCurves(Curve law){curve=law;inShape={};outShape={};}
    void fade(bool start,float seconds,Curve law,float bend=0);
    bool reverse{},muted{},midi{},sessionOnly{};
    int scene{-1};
    Follow follow;
    Series<Note> notes;
    Controllers controllers;
    double end()const{return start+duration;}
    float envelope(double local)const;
    double sourceAt(double local)const;
    Clip section(double a,double b,const Timebase&)const;
    void moveTo(double at,const Timebase&);
    void trimEnvelopes(double first,double length);
    void constrain();
    static Clip audio(shared_ptr<Source> source,double start=0);
    static Clip pattern(double start,double beats,const Timebase&);
};
struct Point {
    double t{};
    float value{},bend{};
    bool hold{};
    float to(const Point& right,double time)const{
        if(time>=right.t)return right.value;
        if(hold||time<=t)return value;
        float u=float((time-t)/(right.t-t));
        if(bend!=0)u=u*(1-bend)/(1+bend*(1-2*u));
        return std::lerp(value,right.value,u);
    }
};
enum class LaneShape {Rise,Fall,Triangle,Sine,Square,Saw,Steps,Random};
enum class Target:int {Volume,Pan,Width,SendA,SendB,SendC,SendD,SendE,SendF,SendG,SendH,SendI,SendJ,SendK,SendL,Parameter,Macro,Crossfade,Trim};
inline constexpr int maxReturns=int(Target::SendL)-int(Target::SendA)+1;
constexpr bool isSend(Target t){return t>=Target::SendA&&t<=Target::SendL;}
constexpr Target sendTarget(int n){return Target(int(Target::SendA)+n);}
constexpr int sendIndex(Target t){return int(t)-int(Target::SendA);}
enum class CrossLaw:int {Power,Linear,Full,Soft,Overlap,Dip,Cut,Count};
const char* crossName(CrossLaw law);
float crossGain(int group,float position,CrossLaw law);
struct Lane {
    Target target{Target::Volume};
    Id slot{};
    int param{};
    bool enabled{true};
    Series<Point> points;
    uint32_t pluginId{};
    string pluginName;
    int midiCC{-1},midiChannel{};
    float rawAt(double time,float fallback=0)const;
    float at(double time,float fallback)const{return enabled?rawAt(time,fallback):fallback;}
    size_t split(double time);
    void keep(double from,double to);
    void paste(double at,double length,std::span<const Point> data);
    void fill(double start,double end,float low,float high,LaneShape shape,int repetitions,uint32_t seed=0);
    size_t simplify(float tolerance,double start=0,double end=86400);
    void paint(double start,float a,double end,float b,double step,bool hold);
    void set(double time,float value,double tolerance=.00005);
    void trim(double from,double to,bool closeGap);
    void insert(double from,double length);
};
// A lane belongs to a frozen audio graph. The iterator follows playback
// forward, and repositions in logarithmic time after jumps and loop wraps.
struct LaneCursor {
    const Lane* lane{};
    size_t index{};
    explicit operator bool()const{return lane!=nullptr;}
    void bind(const Lane* l){
        lane=l&&l->enabled&&!l->points.empty()?l:nullptr;
        index=0;
    }
    double nextTime()const{return index<lane->points.size()?lane->points[index].t:std::numeric_limits<double>::infinity();}
    float read(double t){
        const auto& pts=lane->points;
        if((index&&pts[index-1].t>t)||(index+6<pts.size()&&pts[index+6].t<=t)){
            auto end=std::upper_bound(pts.begin(),pts.end(),t,[](double t,const Point& q){return t<q.t;});
            index=size_t(end-pts.begin());
        }else while(index<pts.size()&&pts[index].t<=t)++index;
        if(!index)return pts.front().value;
        return index==pts.size()?pts.back().value:pts[index-1].to(pts[index],t);
    }
};
inline constexpr int clipTargets=6;
Param clipRange(bool midi,int target);
// Stored points use a normalized phase. A zero period follows the length
// of the clip. Otherwise the period and offset are measured in quarters.
struct ClipLane {
    Lane curve;
    double period{},offset{};
    bool loop{true},restart{};
    double duration(double length)const{return std::max(.0000001,period>0?period:length);}
    double phase(double q,double length,double elapsed=0)const{
        auto time=(q+offset+(period>0&&!restart?elapsed:0))/duration(length);
        return period>0&&loop?time-std::floor(time):clamp(time,0.,1.);
    }
    bool active()const{return curve.enabled&&!curve.points.empty();}
};
struct ClipEnvelopes {
    std::array<ClipLane,clipTargets> lanes;
    int count(bool enabled=false)const{
        int total=0;
        for(auto& line:lanes)total+=enabled?line.active():!line.curve.points.empty();
        return total;
    }
    void assign(Clip& c)const{c.envelopes=count()?make_shared<const ClipEnvelopes>(*this):nullptr;}
    static ClipEnvelopes get(const Clip& c){return c.envelopes?*c.envelopes:ClipEnvelopes{};}
};
// A clip-local MIDI transform is evaluated only at note-on. Re-evaluating
// it for a note-off must always yield the same key and length.
Note clipNote(const Clip&,const Note&,double quarters,int64_t iteration=0,double elapsed=0);
bool noteTriggered(const Note&,int64_t cycle=0);
inline constexpr int macroCount=16,macroVariants=8,maxMappings=256;
// The first five destinations use the mixer's units (dB, bipolar pan,
// width and send ratios). The other destinations drive macro dials 0..100.
inline constexpr int maxModulators=8,firstMacroTarget=3+maxReturns,motionTargets=firstMacroTarget+macroCount;
enum class ModWave:int {Sine,Triangle,Pulse,Rise,Fall,Hold,Drift,Shape,Follower,Count};
const char* modName(ModWave);
Param modRange(int target,bool relative=false);
struct MotionLink {
    int target{};
    float low{-6},high{};
    bool relative{true},enabled{true};
    void constrain();
    float apply(float base,float value)const{
        return (relative?base:0.f)+std::lerp(low,high,value);
    }
};
struct Modulator {
    Id id{newId()},source{}; // zero reads this channel before the rack
    string name;
    ModWave wave{ModWave::Sine};
    bool enabled{true},sync{true};
    float frequency{1},beats{1},phase{},skew{},smooth{4},restart{},steps{};
    float gain{},attack{8},release{190},highpass{},lowpass{20000},floor{-42},ceiling{-6};
    int detector{}; // stereo peak, stereo RMS, mid, side, L, R
    uint32_t seed{7543};
    Lane curve;
    vector<MotionLink> links;
    void constrain();
    double speed(double bpm)const{return sync?bpm/(60.*beats):frequency;}
    double clock(double seconds,const Timebase&)const;
    float sample(double cycles,LaneCursor* shape=nullptr)const;
    string title()const{return name.empty()?string(modName(wave)):name;}
    MotionLink* link(int target);
    MotionLink& connect(int target);
};
struct MacroDial {
    string name;
    float value{50};
    bool protect{};
};
struct MacroMap {
    Id slot{};
    int macro{},arg{};
    uint32_t pluginId{};
    string pluginName;
    float low{},high{},curve{};
    bool on{true};
    float start{},end{100};
    Param range(const Slot&)const;
    std::optional<float> position(const Slot&,float value)const;
    float at(const Slot&,float percent,bool continuous=false)const;
    string name(const Slot&)const;
    bool valid(const Slot&)const;
};
struct MacroVariation {
    string name;
    std::array<float,macroCount> values{};
};
struct Macros {
    std::array<MacroDial,macroCount> dials;
    vector<MacroMap> mappings;
    vector<Modulator> modulators;
    bool drives(int target)const;
    void isolateMotion(bool rack,bool mixer,bool sends);
    std::array<MacroVariation,macroVariants> states;
    string name(int)const;
    bool empty()const;
    int count(int dial)const;
    MacroMap* find(Id slot,int param);
    const MacroMap* find(Id slot,int param)const;
    void store(int index,string name={});
    void recall(int index);
    void morph(int from,int to,float amount);
    void randomize(uint32_t seed,float amount);
};
inline constexpr int maxGroups=24;
struct Send {
    float amount{},pan{};
    bool pre{},mute{};
    bool operator==(const Send&)const=default;
};
struct Bus {
    Id id{newId()};
    Id output{}; // Group identifier. Zero routes to the master.
    string name;
    float volume{},pan{},width{1},trim{};
    bool mute{},solo{},invert{},mono{},bypass{};
    std::array<Send,maxReturns> sends{};
    bool sendsTo(int index)const{
        auto target=sendTarget(index);
        return sends[index].amount>0||lane(target)||macros.drives(int(target));
    }
    double trackDelay{}; // ms at the output of a track rack, before the fader
    int crossGroup{}; // -1 A, 0 bypass, 1 B
    float crossfade{}; // Master fader, -1 ... +1
    CrossLaw crossLaw{CrossLaw::Power};
    Chain fx;
    Macros macros;
    vector<Lane> lanes;
    MacroMap& mapMacro(int index,Id slot,int arg,const plug::Parameter* plugin=nullptr);
    float macroAt(int index,double seconds)const;
    void applyMacros(double seconds=-1);
    void pruneMacros();
    bool directLane(Id slot,int arg)const;
    Lane* lane(Target type,Id effect=0,int arg=0,bool create=false);
    const Lane* lane(Target type,Id effect=0,int arg=0) const;
};
enum class Instrument:int {Sine,Triangle,Saw,Square,Keys,Drums,Sample,External,Pads,Poly,Multi};
enum class SampleMode:int {Gate,OneShot,Loop,PingPong};
enum class SampleFilter:int {Off,LowPass,HighPass,BandPass};
struct SampleZone {
    double start{},end{1},loopStart{},loopEnd{1};
    float crossfade{4},gain{},pan{},tune{},root{60};
    float attack{.2f},decay{150.f},sustain{100},release{75};
    float cutoff{16000},resonance{.707f},velocity{100};
    float fadeIn{},fadeOut{};
    double speed{1};
    int choke{},stream{};
    bool reverse{};
    SampleMode mode{SampleMode::OneShot};
    SampleFilter filter{};
    void constrain();
    bool looped()const{return mode==SampleMode::Loop||mode==SampleMode::PingPong;}
    bool operator==(const SampleZone&)const=default;
};
struct Pad {
    Path file;
    shared_ptr<Source> src;
    SampleZone zone;
    string name;
};
inline constexpr int maxLayers=1024;
struct LayerRange {
    int lo{},hi{127},fadeIn{},fadeOut{};
    bool linear{};
    bool contains(int x)const{return x>=lo&&x<=hi;}
    float weight(int)const;
    void constrain(int first=0);
};
struct SampleLayer:Pad {
    // Voice identity only. A copy of a project shares this token until
    // a sample is replaced. Row indices are local to the instrument.
    Id token{newId()};
    LayerRange keys,vel{1,127};
    float tracking{100};
    int sequence{1},step{1},group{},offBy{};
    bool muted{},releaseKey{},sustainLoop{},quadratic{};
    void constrain();
    bool accepts(int key,int velocity)const{return !muted&&keys.contains(key)&&vel.contains(velocity);}
};
struct Track:Bus {
    int color{};
    Instrument instrument{Instrument::Keys};
    int midiChannel{-1};
    MidiRoute midiOut;
    bool mpeMode{};
    float attack{4},release{110},tune{};
    shared_ptr<Source> sampler,frozen;
    Path sampleFile,frozenFile;
    SampleZone sample{.gain=-3.54f,.mode=SampleMode::Gate};
    std::map<int,Pad> pads;
    Series<SampleLayer> layers;
    vector<Clip> clips,takes;
    double end()const;
    Clip* find(Id clip);
    const Clip* find(Id clip)const;
    void activate(Instrument type,Id generator=0){
        instrument=type;
        for(auto& m:fx)if(m.generator())m.enabled=m.id==generator;
    }
    void syncInstrument(){
        for(auto& m:fx)if(m.generator()&&m.enabled){
            activate(m.type==Fx::Poly?Instrument::Poly:Instrument::External,m.id);
            return;
        }
        if(instrument==Instrument::Poly||instrument==Instrument::External)instrument=Instrument::Keys;
    }
    void sort();
    int freeScene() const;
    Clip* sceneAt(int scene);
    const Clip* sceneAt(int scene)const;
    void split(Id clip,double time,const Timebase&);
    vector<Clip> portion(double from,double to,const Timebase&)const;
    void remove(double from,double to,const Timebase&,bool ripple,bool trimAutomation=true);
    void insert(double where,double width,const Timebase&);
};
struct MixVersion {
    string name;
    vector<Bus> mix;
    float target{-14},ceiling{-1};
    int devices()const;
    bool external()const;
};
struct Marker{double time{};string title,artist,isrc;};
struct Artwork;
struct AlbumInfo{
    string title,artist,genre,date,barcode;
    Path artFile;
    shared_ptr<const Artwork> artwork;
};
struct Tonality {
    int root{},scale{};
    bool fold{},snap{true},ghost{};
    bool contains(int key)const;
    int nearest(int key,int direction=0)const;
    int transpose(int key,int degrees)const;
    string name(bool compact=false)const;
    bool operator==(const Tonality&)const=default;
};
inline constexpr int scaleCount=17;
const char* pitchName(int pc);
const char* scaleName(int scale);
struct Analysis;
struct Reference {
    shared_ptr<Source> src;
    Path file;
    float gain{};
    double offset{},start{},end{};
    float weight{1};
    shared_ptr<const Analysis> analysis;
    bool region()const{return end>start+.001;}
    double length()const{return region()?end-start:src?src->duration():0;}
    void constrain(){
        gain=clamp(finite(gain),-48.f,24.f);offset=clamp(finite(offset),-86400.,86400.);
        weight=clamp(finite(weight),0.f,1.f);
        if(src){
            start=clamp(finite(start),0.,src->duration());
            end=clamp(finite(end),0.,src->duration());
            if(!region())start=end=0;
        }
    }
};
inline constexpr int referenceCount=6;
inline constexpr int maxInputs=8;
struct InputAssignment {
    Id track{};
    int channel{};
    float gain{};
    bool stereo{},armed{};
    bool operator==(const InputAssignment&)const=default;
};
using InputLayout=std::array<InputAssignment,maxInputs>;
inline InputLayout defaultInputs(){
    InputLayout a{};
    for(int i=0;i<maxInputs;++i){a[i].channel=i;a[i].armed=i<2;}
    return a;
}
struct EditGroup {
    int index{};
    string name;
    vector<Id> tracks;
    bool enabled{true},edges{true},levels{},takes{true};
    bool contains(Id id)const{return std::find(tracks.begin(),tracks.end(),id)!=tracks.end();}
};
namespace media {struct Index;}
struct Project:Timebase {
    shared_ptr<const media::Index> mediaIndex;
    string title;
    InputLayout inputs=defaultInputs();
    Tonality key;
    int rate{48000};
    float target{-14},ceiling{-1};
    vector<Track> tracks;
    vector<Bus> groups;
    vector<EditGroup> editGroups;
    vector<Pattern> patterns;
    const EditGroup* linkFor(Id track)const{
        for(auto& g:editGroups)if(g.contains(track))return &g;
        return nullptr;
    }
    const EditGroup* linkNumber(int index)const{
        for(auto& g:editGroups)if(g.index==index)return &g;
        return nullptr;
    }
    void pruneLinks(){
        for(auto& g:editGroups)std::erase_if(g.tracks,[this](Id id){return track(id)==nullptr;});
        std::erase_if(editGroups,[](const auto& g){return g.tracks.size()<2;});
    }
    std::array<Scene,64> scenes;
    Bus master;
    vector<Bus> returns=vector<Bus>(2);
    int returnIndex(Id id)const;
    Bus& addReturn(string name={},Fx type=Fx::Count);
    void removeReturn(Id id);
    AlbumInfo album;
    vector<Marker> markers;
    std::array<shared_ptr<const MixVersion>,4> versions;
    std::array<Reference,referenceCount> references;
    int referenceIndex{};
    Reference& ref(){return references[referenceIndex];}
    const Reference& ref()const{return references[referenceIndex];}
    bool loop{};
    double loopStart{},loopEnd{};
    double duration() const;
    Track* track(Id id);
    const Track* track(Id id)const;
    std::pair<Track*,Clip*> find(Id clip);
    Bus* bus(Id id);
    const Bus* bus(Id id)const;
    Track& addTrack(string name);
    Bus* group(Id id);
    const Bus* group(Id id)const;
    Bus& addGroup(string name={},Id parent=0);
    void ungroup(Id id);
    bool canRoute(Id id,Id target)const;
    int groupDepth(Id id)const;
    void validateRouting(bool repair=false);
    bool memberOf(Id id,Id group)const;
    void changeTempo(double tempo);
    void changeTimebase(const Timebase&,bool follow=true);
    void capturePlugins(bool strict);
    shared_ptr<const MixVersion> captureMix(string name) const;
    size_t recallMix(const MixVersion&,bool masterOnly=false);
    void eachBus(const std::function<void(Bus&)>& f);
    int missingPlugins()const;
    Project();
};
struct Edit {
    Id track{},clip{};
    double cursor{},a{},b{};
    Id through{};
    bool allRows{};
    std::set<Id> clips;
    bool range()const{return b>a+minSpan;}
    bool selected(Id id)const{return id==clip||(clips.contains(clip)&&clips.contains(id));}
    bool multi()const{return clips.size()>1&&clips.contains(clip);}
    void clear(){a=b=0;through=0;allRows=false;clips.clear();}
};
class History {
    // All revisions referencing one plug-in share one checkpoint. A removed
    // device is serialized once and its process can exit until the next undo.
    struct Checkpoint {
        shared_ptr<plug::Bridge> instance;
        shared_ptr<const vector<uint8_t>> state;
    };
    struct ParameterEdit {Id slot{};uint32_t id{};int index{};float value{};};
    struct Snapshot {
        Project project;
        Edit edit;
        string action;
        vector<std::pair<Id,shared_ptr<Checkpoint>>> plugins;
        vector<ParameterEdit> parameters;
    };
    using Loader=std::function<void(Slot&)>;
    vector<Snapshot> past,future;
    vector<shared_ptr<Checkpoint>> running;
    void detach(Snapshot&);
    string transfer(vector<Snapshot>&,vector<Snapshot>&,Project&,Edit&,const Loader&);
public:
    void clear(){past.clear();future.clear();running.clear();}
    void push(const Project&,const Edit&,string action);
    void parameter(Id slot,uint32_t id,int index,float previous);
    std::function<int()> unloadRemoved(Project&);
    bool needsReload(bool redo)const;
    string undo(Project&,Edit&,const Loader& load={});
    string redo(Project&,Edit&,const Loader& load={});
    bool canUndo()const{return !past.empty();}
    bool canRedo()const{return !future.empty();}
};
string noteName(int key);
void quantize(Clip&,double step,float strength,float swing);
void humanize(Clip&,float amount);
void putOnScene(Track& track,Clip& clip,int index);
}
