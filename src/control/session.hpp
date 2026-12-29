#pragma once
#include "protocol.hpp"
#include "audio/render.hpp"
#include "storage.hpp"

namespace ml::ctl {
// No references to windows or audio threads. A worker owns the copy it edits.
struct Context {
    Paths paths;
    Path folder;
    Access access{Access::Off};
    vector<plug::Info> plugins;
    Id track{},clip{},slot{};
    string version;
    bool allowVideo{true},deferCommit{};
};
struct Proposal {
    Range span;
    shared_ptr<Source> before,after;
    Analysis a,b;
};
struct PendingMedia {
    struct Entry {Path name;fs::file_time_type modified;uintmax_t size;bool directory;};
    Path parent,folder;
    vector<Entry> items;
    PendingMedia(const Path& parent,const Path& folder);
    ~PendingMedia();
    PendingMedia(const PendingMedia&)=delete;
    bool intact()const;
    void retain(){folder.clear();}
};
struct Outcome {
    J data;
    shared_ptr<PendingMedia> pending;
    std::optional<Project> project;
    shared_ptr<Proposal> draft;
    void commit(){if(pending)pending->retain();}
    void prepare(Project before,Project& after,const Context&,const J&,const Progress&);
};
J inspectProject(Project&,const Context&,const J&);
J overview(const Project&);
double scriptPosition(const J&,const Timebase&,const char* key,double fallback);
J report(const Report&);
Outcome run(Project copy,const Context&,const J&,const Progress& cb={});
void validateRequest(const Context&,const J&);
class Script {
public:
    Project& p;
    const Context& env;
    const J& request;
    std::map<string,Id> aliases;
    std::set<Id> freshPlugins;
    Path output;
    J changes=J::array();
    Progress progress;
    Script(Project& p,const Context& env,const J& r):p(p),env(env),request(r){}
    Id resolve(const string&)const;
    Id id(const J& j,const char* key)const{return resolve(word(j,key,80));}
    Track& track(const J& j,const char* key="track")const;
    Bus& bus(const J& j)const;
    std::pair<Track&,Clip&> clip(const J& j)const;
    std::pair<Bus&,Slot&> deviceById(const J& j)const;
    void alias(const J&,Id);
    void editable(Id)const;
    J read()const;
    J sessionView()const;
    J apply(const J&);
    J timing(const J&,const string&);
    J tempoView()const;
    void conform(const Timebase&,const J&);
    J timeline(const J&,const string&);
    J links(const J&,const string&);
    J devices(const J&,const string&);
    J patternEdit(const J&,const string&);
    J patternView()const;
    J motion(const J&,const string&);
    J musical(const J&,const string&);
    J clipAutomation(const J&,const string&);
    J clipCurves()const;
    J advanced(const J&,const string&);
    J arrange(const J&,const string&);
    J arrangeView()const;
    J albumCommand(const J&,const string&);
    J samples(const J&,const string&);
    J layers(const J&,const string&);
    J mediaRepair(const J&,const string&);
    J mediaView()const;
    J phase(const J&,bool apply)const;
    J readAudio()const;
    J processing(const J&,const string&);
    J measurements()const;
    J transitions(const J&)const;
    J autoMix(const J&);
    J mixBalance(const J&,bool apply)const;
    J writeFiles();
    J inspectDevices()const;
    Path exchange()const;
    Path sourcePath(const J&,bool image=false)const;
    const Path& destination();
    void setDevice(Bus&,Slot&,const J&);
    void isolate(Slot&);
    void commitFiles(){keep=true;}
    ~Script();
private:
    bool keep{};
};
inline string uid(Id id){return id?std::to_string(id):string{};}
inline constexpr string_view effects="eq graphic filter tilt dynamic compressor multiband gate deesser transient saturation exciter stereo imager bass clipper limiter utility delay room chorus phaser tremolo crush four_band rotate poly arp convolution echo parallel spectral plugin";
inline constexpr string_view instruments="sine triangle saw square keys drums sample external pads poly multi";
inline constexpr string_view laneNames="volume pan width send_a send_b send_c send_d send_e send_f send_g send_h send_i send_j send_k send_l parameter macro crossfade trim";
inline constexpr string_view modes="blend sum zones mid_side left_right bands2 bands3 bands4";
inline constexpr string_view curveNames="line power smooth equal_power equal_s root";
inline constexpr string_view units="dB Hz ms ratio percent Q x dB/oct semitone s LUFS dBTP number division";
inline constexpr string_view viewNames="overview session tracks clips devices params catalog plugins notes cc lanes points macros markers versions scenes references formats files media meters samples layers warp tuning transforms variations album scales modulators tempo clip_envelopes links takes expression returns sends patterns pattern_rows pattern_steps";
inline constexpr string_view follows="loop stop next previous first last jump any other restart";
inline constexpr string_view crossLaws="power linear full soft overlap dip cut";
J describeFollow(const Follow&);
J describeMotion(const Modulator&);
inline constexpr string_view tabs="devices mixer spectrum spectrogram loudness piano steps clip";
J slotInfo(const Slot&);
J clipInfo(const Clip&,Id);
J busInfo(const Bus&,string_view type);
int stringIndex(const string&,int max);
struct LaneRef {
    Target type;
    Id slot{};
    int param{};
    LaneRef(const Script&,Bus&,const J&);
};
struct Page {
    J values=J::array();
    int total{},offset,limit;
    explicit Page(const J& j):offset(whole(j,"offset",0,20000000,0)),limit(whole(j,"limit",1,1000,100)){}
    bool next(){auto i=total++;return i>=offset&&i-offset<limit;}
    J finish(string_view view);
};
}
