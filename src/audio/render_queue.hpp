#pragma once
#include "render.hpp"
#include <condition_variable>
#include <future>
#include <map>
#include <set>

namespace ml {
struct RenderPreset {
    string name;
    RenderOptions settings;
    float target{-14},ceiling{-1};
    uint32_t mask{2};
    void validate();
    int count()const{return std::popcount(mask);}
};
struct RenderPlan {
    shared_ptr<const Project> mix;
    RenderPreset preset;
    Path folder;
    bool external{};
    // Capture only trusted, connected devices. Each render creates fresh DSP instances.
    static RenderPlan capture(Project,RenderPreset,Path folder,bool external);
};
using JobNumber=uint64_t;
struct RenderResult {
    Analysis scan;
    Path dest;
};
enum class RenderState {Waiting,Running,Done,Failed,Cancelled};
struct RenderJob {
    JobNumber id{newId()};
    RenderState state{RenderState::Waiting};
    RenderPlan plan;
    Path input;
    string name,error;
    int format{};
    double started{},duration{};
    RenderResult result;
    std::atomic<float> progress{};
    std::atomic_bool cancel{};
    std::future<RenderResult> worker;
    bool pending()const{return state==RenderState::Running||state==RenderState::Waiting;}
};
struct FolderStamp {
    uintmax_t bytes{};
    fs::file_time_type modified;
    bool operator==(const FolderStamp& other)const=default;
};
using FolderScan=std::map<Path,FolderStamp>;
class FolderSource {
    struct Entry {FolderStamp stamp;double since{};bool sent{};};
    std::map<Path,Entry> files;
    bool initialized{},includeExisting{};
public:
    explicit FolderSource(bool include=false):includeExisting(include){}
    static FolderScan read(const Path&);
    vector<Path> changed(const FolderScan&,double time);
    bool ready()const{return initialized;}
};
class RenderQueue {
    struct Watch {
        RenderPlan plan;
        Path root;
        FolderSource source;
        double next{};
        std::future<FolderScan> pending;
        Watch(RenderPlan p,Path location,bool include);
    };
    std::unique_ptr<Watch> watch;
    std::future<FolderScan> retiring;
    vector<std::unique_ptr<RenderJob>> entries;
    std::condition_variable changed;
    std::mutex guard;
    std::atomic_bool hold{};
    RenderResult run(RenderJob&,const Paths&);
    int unfinished{};
    void updateFolder(bool video);
public:
    static constexpr int maxJobs=4096;
    RenderQueue()=default;
    RenderQueue(const RenderQueue&)=delete;
    ~RenderQueue();
    void add(const RenderPlan&,const vector<Path>& files={});
    void observe(RenderPlan,Path,bool include=false);
    void stopObserving();
    bool observing()const{return bool(watch);}
    bool initialized()const{return watch&&watch->source.ready();}
    Path observed()const{return watch?watch->root:Path{};}
    const RenderPlan* observedPlan()const{return watch?&watch->plan:nullptr;}
    string warning;
    void pause(bool);
    bool paused()const{return hold.load();}
    void cancel(JobNumber);
    void cancelAll();
    void clear();
    void retry(JobNumber);
    void advance(JobNumber);
    void shutdown();
    const auto& jobs()const{return entries;}
    int pending()const;
    int running()const;
    float fraction()const;
    // Called on the UI thread, including when minimized. Tasks release large
    // project buffers on success while keeping lightweight reports in the list.
    void poll(const Paths&,int workers=1,bool video=true);
};
}
