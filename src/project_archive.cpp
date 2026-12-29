#include "project_archive.hpp"
#include <nlohmann/json.hpp>
#include <charconv>
#include <fstream>

namespace ml::archive {
namespace {
using Json=nlohmann::json;
constexpr size_t limit=128u<<20,metaLimit=128u<<10;
constexpr string_view tag="{\"masterlabHistory\":";
string flat(string s,size_t max=160){
    if(s.size()>max){
        while(max>0&&(static_cast<unsigned char>(s[max])&0xc0)==0x80)--max;
        s.resize(max);
    }
    for(char& c:s)if(static_cast<unsigned char>(c)<32)c=' ';
    return s;
}
[[noreturn]] void invalid(){
    throw Error(tr("Повреждённая или изменённая версия проекта","Damaged or changed project version"));
}
Id numeric(const Path& file){
    string s=utf8(file.filename());
    Id n{};
    auto [p,err]=std::from_chars(s.data(),s.data()+s.size(),n);
    return err==std::errc{}&&p==s.data()+s.size()&&std::to_string(n)==s?n:0;
}
string name(const Entry& e){
    return e.slot?fmt("Auto-%02d.mlab",e.slot):"Keep-"+std::to_string(e.token)+".mlab";
}
bool regular(const Path& p){
    std::error_code ec;
    return fs::is_regular_file(fs::symlink_status(p,ec))&&!ec;
}
bool directory(const Path& p){
    std::error_code ec;
    return fs::is_directory(fs::symlink_status(p,ec))&&!ec;
}
void rootCheck(const Json& j){
    if(!j.is_object()||j.value("type","")!="MasterLab"||j.value("version",0)!=2||
        !j.contains("master")||!j["master"].is_object()||!j["master"].contains("id")||
        !j["master"]["id"].is_number_unsigned()||!j["master"]["id"].get<Id>()||
        !j.contains("tracks")||!j["tracks"].is_array()||j["tracks"].size()>maxTracks)invalid();
}
uint64_t checksum(string_view s){
    // Accidental-edit detection for an owned rolling slot, never authentication.
    uint64_t value=14695981039346656037ull;
    for(unsigned char c:s)value=(value^c)*1099511628211ull;
    return value;
}
int count(const Json& j,const char* key){
    auto it=j.find(key);
    return it==j.end()||!it->is_array()?0:int(it->size());
}
Stats stats(const Json& j){
    Stats s;s.rate=j.value("rate",0);s.bpm=j.value("bpm",0.);
    s.markers=count(j,"markers");s.tracks=count(j,"tracks");
    s.devices=count(j.at("master"),"chain");
    for(auto key:{"returns","groups"})if(j.contains(key))for(auto& bus:j.at(key))s.devices+=count(bus,"chain");
    for(auto& t:j.at("tracks")){
        Channel c;
        c.name=flat(t.value("name",""),88);c.color=t.value("color",0)&7;
        c.devices=count(t,"chain");c.clips=count(t,"clips");
        c.volume=t.value("volume",0.f);c.mute=t.value("mute",false);
        if(t.contains("clips"))for(auto& clip:t.at("clips")){
            s.notes+=count(clip,"notes");
            if(!clip.value("sessionOnly",false))c.duration=std::max(c.duration,clip.value("start",0.)+clip.value("length",0.));
        }
        s.duration=std::max(s.duration,c.duration);
        s.devices+=c.devices;s.clips+=c.clips;
        s.channels.push_back(std::move(c));
    }
    return s;
}
string header(const Entry& e,uint64_t sum){
    const auto& s=e.stats;
    Json j={{"v",1},{"id",e.token},{"project",e.project},{"slot",e.slot},{"stamp",e.stamp},
        {"name",e.name},{"title",e.title},{"source",e.source},{"sum",sum},
        {"rate",s.rate},{"devices",s.devices},{"markers",s.markers},{"notes",s.notes},{"bpm",s.bpm},
        {"channels",Json::array()}};
    for(auto& c:s.channels)j["channels"].push_back({c.name,c.color,c.clips,c.devices,c.duration,c.volume,c.mute});
    auto text=string(tag)+j.dump()+",\n";
    if(text.size()>metaLimit)invalid();
    return text;
}
struct Record{Entry entry;uint64_t sum{};};
Record readRecord(const Path& file){
    if(!regular(file))invalid();
    auto size=fs::file_size(file);
    if(size<40||size>limit)invalid();
    std::ifstream in(file,std::ios::binary);
    string line;char ch{};
    while(line.size()<metaLimit&&in.get(ch)&&ch!='\n')line+=ch;
    if(!in||!line.starts_with(tag)||line.back()!=','||ch!='\n')invalid();
    auto j=Json::parse(line.begin()+tag.size(),line.end()-1);
    if(!j.is_object()||j.value("v",0)!=1||!j.contains("channels")||!j["channels"].is_array()||j["channels"].size()>maxTracks)invalid();
    Entry e;e.file=file;e.bytes=size;e.token=j.at("id").get<Id>();e.project=j.at("project").get<Id>();
    e.slot=j.at("slot").get<int>();e.stamp=j.at("stamp").get<int64_t>();
    e.name=flat(j.at("name").get<string>());e.title=flat(j.at("title").get<string>());e.source=flat(j.at("source").get<string>());
    if(!e.token||!e.project||e.slot<0||e.slot>20||e.project!=numeric(file.parent_path())||file.filename()!=path(name(e)))invalid();
    auto& s=e.stats;
    s.bpm=j.at("bpm").get<double>();s.rate=j.at("rate").get<int>();s.markers=j.at("markers").get<int>();
    s.devices=j.at("devices").get<int>();s.notes=j.at("notes").get<int>();
    if(s.rate<8000||s.rate>384000||s.bpm<1||s.bpm>999||s.devices<0||s.notes<0||s.markers<0||e.stamp<=0)invalid();
    for(auto& v:j["channels"]){
        if(!v.is_array()||v.size()!=7)invalid();
        Channel c{flat(v.at(0).get<string>(),88),v.at(1).get<int>()&7,v.at(2).get<int>(),v.at(3).get<int>(),
            v.at(4).get<double>(),v.at(5).get<float>(),v.at(6).get<bool>()};
        if(c.duration<0||c.duration>172800||c.clips<0||c.clips>1000000||c.devices<0||!std::isfinite(c.volume))invalid();
        s.duration=std::max(c.duration,s.duration);s.clips+=c.clips;s.channels.push_back(std::move(c));
    }
    s.tracks=int(s.channels.size());
    return {std::move(e),j.at("sum").get<uint64_t>()};
}
string payload(const Entry& e){
    auto r=readRecord(e.file);
    if(e.token!=r.entry.token||e.project!=r.entry.project)invalid();
    auto text=readText(e.file,limit);
    auto pos=text.find('\n');
    if(pos==string::npos||pos>metaLimit)invalid();
    text.erase(0,pos+1);
    if(checksum(text)!=r.sum)invalid();
    return text;
}
void rebase(Json& d,const Path& base,int depth=0){
    // These are the fields written as local media references by storage.cpp.
    // Avoid iterating over large note, automation and waveform data arrays.
    if(depth>32)invalid();
    if(d.is_array()){for(auto& v:d)if(v.is_object())rebase(v,base,depth+1);return;}
    if(!d.is_object())return;
    for(auto& [key,v]:d.items()){
        if(key=="plugin"||key=="notes"||key=="automation"||key=="controllers"||key=="values"||key=="scenes")continue;
        if(v.is_string()&&(key=="file"||key=="source"||key=="input"||key=="artwork"||
                           key=="reference"||key=="sampler"||key=="frozen")){
            auto s=v.get<string>();
            if(!s.empty()&&!path(s).is_absolute())v=utf8((base/path(s)).lexically_normal());
        }else if(v.is_structured())rebase(v,base,depth+1);
    }
}
Path prepare(const Paths& paths,Id id){
    auto dir=folder(paths,id);
    fs::create_directories(paths.data);
    for(auto& p:{dir.parent_path(),dir}){
        if(!directory(p)&&!fs::create_directory(p)&&!directory(p))invalid();
    }
    return dir;
}
Entry write(const Paths& paths,Entry e,string body,int slots){
    auto dir=prepare(paths,e.project);
    auto sum=checksum(body);
    e.token=newId();
    e.stamp=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    e.slot=0;
    if(slots){
        int empty{};
        Record oldest;Record newest;
        for(int i=1;i<=clamp(slots,1,20);++i){
            e.slot=i;
            auto p=dir/name(e);
            auto st=fs::symlink_status(p);
            if(!fs::exists(st)){if(!empty)empty=i;continue;}
            if(!fs::is_regular_file(st))continue;
            try{
                auto row=readRecord(p);
                auto stamp=row.entry.stamp;
                if(!oldest.entry.token||stamp<oldest.entry.stamp||
                    (stamp==oldest.entry.stamp&&row.entry.token<oldest.entry.token))oldest=row;
                if(!newest.entry.token||stamp>newest.entry.stamp||
                    (stamp==newest.entry.stamp&&row.entry.token>newest.entry.token))newest=std::move(row);
            }catch(const std::exception&){continue;}
        }
        if(newest.entry.token&&newest.sum==sum&&payload(newest.entry)==body)return newest.entry;
        if(!empty){
            if(!oldest.entry.token)invalid();
            payload(oldest.entry); // Refuse to overwrite an externally modified slot.
        }
        e.slot=empty?empty:oldest.entry.slot;
    }
    e.file=dir/name(e);
    if(!e.slot&&fs::exists(fs::symlink_status(e.file)))invalid();
    auto prefix=header(e,sum);
    e.bytes=prefix.size()+body.size();
    if(e.bytes>limit)throw Error(tr("Версия больше 128 МБ","Version exceeds 128 MB"));
    body.insert(0,prefix);
    saveText(e.file,body);
    return e;
}
Entry capture(const Paths& paths,string json,const Path& origin,int slots,string name){
    auto j=Json::parse(json);json.clear();json.shrink_to_fit();
    rootCheck(j);j.erase("masterlabHistory");
    if(!origin.empty())rebase(j,fs::absolute(origin).parent_path());
    Entry e;e.project=j.at("master").at("id").get<Id>();e.title=flat(j.value("title",""));
    e.name=flat(std::move(name));e.source=flat(utf8(origin.filename()));e.stats=stats(j);
    auto body=j.dump();body.erase(0,1);
    return write(paths,std::move(e),std::move(body),slots);
}
}
Path folder(const Paths& paths,Id id){
    auto base=paths.data/"History";
    return id?base/std::to_string(id):base;
}
bool managed(const Paths& paths,const Path& f){
    if(f.empty()||paths.data.empty())return false;
    auto parent=fs::absolute(f).lexically_normal().parent_path();
    if(!numeric(parent))return false;
    std::error_code ec;
    return parent.parent_path()==fs::absolute(folder(paths,0)).lexically_normal()||
        fs::equivalent(parent.parent_path(),folder(paths,0),ec);
}
Stats describe(const Project& p){
    Stats s;s.rate=p.rate;s.bpm=p.bpm;s.tracks=int(p.tracks.size());s.markers=int(p.markers.size());
    s.devices=int(p.master.fx.size());
    for(auto& g:p.groups)s.devices+=int(g.fx.size());
    for(auto& r:p.returns)s.devices+=int(r.fx.size());
    for(auto& t:p.tracks){
        Channel row{t.name,t.color&7,int(t.clips.size()),int(t.fx.size()),0,t.volume,t.mute};
        for(auto& c:t.clips){
            if(!c.sessionOnly)row.duration=std::max(row.duration,c.end());
            s.notes+=int(c.notes.size());
        }
        s.duration=std::max(s.duration,row.duration);s.devices+=row.devices;s.clips+=row.clips;
        s.channels.push_back(std::move(row));
    }
    return s;
}
Index list(const Paths& paths,Id project,const Progress& cb){
    Index out;
    auto root=folder(paths,0);
    if(!directory(root))return out;
    auto scan=[&](const Path& dir){
        if(!directory(dir)||!numeric(dir))return;
        for(auto& f:fs::directory_iterator(dir,fs::directory_options::skip_permission_denied)){
            auto file=utf8(f.path().filename());
            if(!file.ends_with(".mlab")||(!file.starts_with("Keep-")&&!file.starts_with("Auto-")))continue;
            progress(cb,.15f);
            try{
                auto rec=readRecord(f.path());
                out.bytes+=rec.entry.bytes;out.items.push_back(std::move(rec.entry));
            }catch(const std::exception&){++out.rejected;}
        }
    };
    if(project)scan(folder(paths,project));
    else for(auto& f:fs::directory_iterator(root,fs::directory_options::skip_permission_denied))scan(f.path());
    std::sort(out.items.begin(),out.items.end(),[](auto& a,auto& b){
        return a.stamp==b.stamp?a.token>b.token:a.stamp>b.stamp;
    });
    progress(cb,1);return out;
}
Entry preserve(const Paths& paths,const Path& previous,int slots){
    if(slots<=0||previous.empty()||!regular(previous)||managed(paths,previous))return {};
    return capture(paths,readText(previous,limit),previous,slots,{});
}
Entry pin(const Paths& paths,Project p,string name,Path source){
    if(name.empty())name=p.title;
    Path origin=source.empty()?folder(paths,p.master.id)/"Draft.mlab":source;
    return capture(paths,encodeProject(std::move(p),origin,true),origin,0,std::move(name));
}
Entry keep(const Paths& paths,const Entry& entry,string name){
    if(!managed(paths,entry.file))invalid();
    auto e=entry;e.name=flat(name.empty()?entry.title:std::move(name));
    return write(paths,std::move(e),payload(entry),0);
}
LoadResult restore(const Entry& entry,const Paths& paths,const Preferences& prefs,const Progress& cb){
    if(!managed(paths,entry.file))invalid();
    payload(entry);
    auto result=loadProject(entry.file,paths,prefs,cb);
    if(result.project.master.id!=entry.project)invalid();
    return result;
}
}
