#pragma once
#include "graph.hpp"

namespace ml {
struct Range {double start{},end{},tail{};};
struct RenderOptions {
    Range span;
    int format{1},rate{};
    bool dither{true},normalize{},guard{},verify{true},report{},shaped{};
};
struct FieldReport;
struct Analysis {
    Report wet,dry;
    vector<HistoryPoint> history;
    std::array<float,20> spectrum{};
    float appliedGain{},maxReduction{};
    int rate{};
    bool verified{};
    float ceiling{-1};
    float initialPeak{-160},encoderTrim{};
    int encoderPasses{};
    shared_ptr<const FieldReport> field;
    string summary()const;
};
inline constexpr std::array<int,12> auditionFormats={5,6,7,19,8,20,17,18,21,13,22,15};
struct CodecTest {
    shared_ptr<Source> original,decoded;
    Report input,output;
    int delay{},format{};
    double start{},sizeMB{};
    float similarity{},deltaDb{-160},matchDb{};
};
CodecTest compareCodec(Project,const Paths&,Range,int format,const Progress& cb={});
struct Multiple {int count{};vector<string> errors;};
using Sink=std::function<void(std::span<const Frame>)>;
using MixObserver=std::function<void(const MixGraph&,int64_t at,int n,int64_t length)>;
Analysis analyze(Project project,const Paths&,Range span={},const Progress& cb={},const Sink& sink={},const MixObserver& observer={});
Analysis scanSource(const Source& source,const Progress& cb={},double start=0,double end=0,const Sink& sink={});
Analysis scanMedia(const Path&,const Paths&,const Progress& cb={},int audioStream=0);
Analysis referenceTarget(const Project&,bool blend);
Analysis exportMix(Project project,const Paths&,const Path& output,RenderOptions opts,const Progress& cb={});
Multiple exportReturns(Project project,const Paths&,const Path& folder,RenderOptions opts,const Progress& cb={});
Multiple exportGroups(Project project,const Paths&,const Path& folder,RenderOptions opts,const Progress& cb={});
Multiple exportTracks(Project project,const Paths&,const Path& folder,RenderOptions opts,const Progress& cb={});
Multiple batchMaster(const vector<Path>& files,Project templateProject,const Paths&,const Path& folder,RenderOptions opts,const Progress& cb={});
Path freezeTrack(Project project,Id track,const Paths&,const Path& folder,const Progress& cb={});
void autoMaster(Project& p,const Analysis& scan);
Slot matchEqualizer(const Analysis& source,const Analysis& reference,float amount,int smooth=2,float limit=5,float low=20,float high=20000);
string safeName(string name);
Path availableName(const Path& folder,string stem,string suffix);
struct Inspection;
void writeReport(const Analysis&,const Path& output,const Inspection* custom=nullptr);
}
