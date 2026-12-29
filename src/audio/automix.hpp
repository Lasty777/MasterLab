#pragma once
#include "editing.hpp"
#include "meter.hpp"

namespace ml {
inline constexpr int maxDecks=64;
struct DJDeck {
    Clip clip;
    double start{},stop{},anchor{};
    float detected{},bpm{},confidence{},keyScore{},lufs{-160},peak{-160};
    int key{-1};  // 0..11 C..B major, 12..23 C..B minor
    struct Hit {double t;float weight,bass;};
    vector<Hit> hits;
    // About 300 bytes per second. Reused when trying new cue pairs.
    struct Energy {float full{},low{},high{};};
    struct Map {
        vector<Energy> rows;
        double step{};
        float reference{};
        Energy read(double from,double to)const;
    };
    std::shared_ptr<const Map> map;
    string keyName()const;
    double beat()const{return 60./clamp(bpm,30.f,320.f);}
    double length()const{return stop-start;}
    int wheel()const;
};
DJDeck scanDeck(Clip clip,const Progress& cb={});
float deckAffinity(const DJDeck&,const DJDeck&);
enum class DJStyle {Smart,Blend,Bass,Filter,Echo,Cut};
enum class DJSpeed {Smart,Ramp,Free};
struct DJLink {
    DJStyle style{DJStyle::Smart};
    DJSpeed speed{DJSpeed::Smart};
    int bars{8},meter{4};
    float seconds{8},cross{50},frequency{150};
    double out{-1},in{-1};
    bool operator==(const DJLink&)const=default;
};
struct DJPlan {
    DJStyle style{};
    double a{},b{},lenA{},lenB{},duration{},bpmA{},bpmB{};
    int beats{},bars{},meter{4};
    bool locked{};
    float swap{},frequency{};
    double clock(double beatsIn)const;
    double progressAt(double t)const;
};
DJPlan planDJ(const DJDeck&,const DJDeck&,DJLink,float limit=.85f);
struct DJSet {
    vector<DJDeck> decks;
    vector<DJLink> links;
    bool match{true},skip{true},mute{true},markers{true};
    float level{-16};
    void organize();
    void move(int from,int to); // Negative destination deletes the row.
    vector<double> timeline()const; // Track starts followed by the set end.
    void syncLinks();
    DJPlan plan(size_t i)const;
};
struct DJCue {
    static constexpr int bins=40;
    double out{},in{};
    float cross{},score{},continuity{},rhythm{},bass{},trim{},delta{};
    std::array<float,bins> a{},b{},mix{}; // Predicted level relative to the programme, dB.
    void assign(DJLink& link)const{link.out=out;link.in=in;link.cross=cross;}
};
struct DJOptions {
    DJCue current;
    vector<DJCue> best;
    int scanned{};
};
float djGain(const DJSet&,const DJDeck&);
float djFader(const DJPlan&,bool incoming,double phase);
DJOptions suggestCues(const DJSet&,int pair);
int improveCues(DJSet&,bool keepManual=true,const Progress& cb={});
bool isDJList(const Path&);
void saveDJList(const DJSet&,const Path& file);
DJSet readDJList(const Path&,const Paths&,bool allowVideo=true,const Progress& cb={});
struct DJResult {
    vector<Track> tracks;
    vector<Marker> markers;
    double start{},end{},tempo{};
};
DJResult mixDJ(const DJSet&,const Paths&,Path folder,const Progress& cb={},int preview=-1);
void insertDJ(Project&,DJResult,const DJSet&,double where);
}
