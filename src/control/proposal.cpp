#include "session.hpp"

namespace ml::ctl {
namespace {
bool owned(const Path& parent,const Path& folder){
    if(folder.empty()||parent.empty()||folder.parent_path()!=parent)return false;
    auto leaf=utf8(folder.filename());
    if(!leaf.starts_with("MasterLab-")||leaf.size()<=10||leaf.find_first_not_of("0123456789",10)!=string::npos)return false;
    std::error_code ec;
    return fs::is_directory(fs::symlink_status(folder,ec))&&!ec&&fs::canonical(folder,ec)==folder&&!ec;
}
bool unchanged(const PendingMedia::Entry& file){
    std::error_code ec;
    auto type=fs::symlink_status(file.name,ec);
    if(ec||fs::is_symlink(type)||fs::canonical(file.name,ec)!=file.name||ec)return false;
    if(file.directory)return fs::is_directory(type);
    return fs::is_regular_file(type)&&fs::file_size(file.name,ec)==file.size&&!ec&&
        fs::last_write_time(file.name,ec)==file.modified&&!ec;
}
}
PendingMedia::PendingMedia(const Path& p,const Path& dir):parent(p),folder(dir){
    ensure(owned(parent,folder),"The generated media folder changed");
    for(auto& child:fs::recursive_directory_iterator(dir)){
        ensure(!child.is_symlink()&&(child.is_regular_file()||child.is_directory())&&fs::canonical(child.path())==child.path(),
            "Invalid generated media path");
        items.push_back({child.path(),child.last_write_time(),child.is_directory()?0:child.file_size(),child.is_directory()});
    }
}
bool PendingMedia::intact()const{
    return owned(parent,folder)&&std::all_of(items.begin(),items.end(),unchanged);
}
PendingMedia::~PendingMedia(){
    // A user can edit the exchange folder while A/B is open. Leave any new
    // or changed file in place, and remove only empty private directories.
    try{
        if(!owned(parent,folder))return;
        std::error_code ec;
        for(auto it=items.rbegin();it!=items.rend();++it)if(unchanged(*it))fs::remove(it->name,ec);
        fs::remove(folder,ec);
    }catch(...){}
}
void Outcome::prepare(Project before,Project& after,const Context& env,const J& j,const Progress& notify){
    draft=make_shared<Proposal>();
    auto& d=*draft;
    auto length=std::max(before.duration(),after.duration());
    ensure(length>=.04,"An A/B proposal needs at least 40 ms of arrangement material");
    d.span.start=number(j,"from",0,length,0);
    d.span.end=number(j,"to",d.span.start,length,std::min(d.span.start+30.,length));
    ensure(d.span.end-d.span.start>=.04-1.e-6&&d.span.end-d.span.start<=120.000001,
        "An A/B proposal spans 40 ms to 120 seconds");
    auto render=[&](Project& mix,Analysis& report,shared_ptr<Source>& audio,float start){
        PCMStore store(env.paths.cache,mix.rate);
        auto part=[&](float value){progress(notify,start+.475f*value);};
        if(mix.duration()<=0){
            // A script may import media into an empty project or remove the
            // last clip. Compare against silence of the same sample length.
            auto count=frames(d.span.end-d.span.start,mix.rate);
            std::array<Frame,4096> silence{};
            while(count>0){
                auto n=std::min<int64_t>(count,silence.size());
                store.append({silence.data(),size_t(n)});count-=n;
            }
            report.rate=mix.rate;report.wet.seconds=d.span.end-d.span.start;report.spectrum.fill(-160);
        }else{
            mix.capturePlugins(true);
            report=analyze(mix,env.paths,d.span,part,[&](std::span<const Frame> block){store.append(block);});
        }
        audio=store.finish([&](float value){progress(notify,start+.475f+.025f*value);});
        ensure(audio&&audio->count,"Empty comparison audio");
    };
    render(before,d.a,d.before,0);render(after,d.b,d.after,.5f);
    ensure(d.before->rate==d.after->rate&&d.before->count==d.after->count,"Comparison audio lengths do not match");
    data["preview"]={{"from",d.span.start},{"to",d.span.end},{"before",report(d.a.wet)},{"after",report(d.b.wet)},
        {"before_db",d.a.spectrum},{"after_db",d.b.spectrum},{"frequencies_hz",graphicHz}};
    data["proposal"]=uid(newId());
}
}
