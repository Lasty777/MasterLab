#include "plug_catalog.hpp"
namespace ml::plug {
namespace {
string favoriteKey(const Info& x){
    return x.label()+"/"+(x.uid.empty()?x.vendor+"/"+x.name:standardId(x));
}
bool sameLocation(const Path& a,const Path& b){
#ifdef _WIN32
    return lower(utf8(a.lexically_normal()))==lower(utf8(b.lexically_normal()));
#else
    return a.lexically_normal()==b.lexically_normal();
#endif
}
bool readable(const Path& p){
    try{
        std::error_code ec;
        return isPlugin(p)&&fs::is_regular_file(binaryIn(p),ec);
    }catch(const std::exception&){return false;}
}
}
bool Catalog::favorite(const Info& x)const{return favorites.contains(favoriteKey(x));}
void Catalog::star(const Info& x){
    auto key=favoriteKey(x);if(!favorites.erase(key))favorites.insert(std::move(key));
}
bool Catalog::disabled(const Path& p)const{
    auto item=records.find(p);return item!=records.end()&&item->second.ignored;
}
void Catalog::ignore(vector<Info>& listed,const Path& source,bool value){
    auto file=source;
    auto& r=records[file];r.ignored=value;
    if(value)std::erase_if(listed,[&](auto& i){return sameLocation(i.file,file);});
    else{r.bytes=-1;r.modified=0;r.error.clear();}
}
string flipClassId(string id){
    // Windows uses GUID layout for the first 32,16,16 bits of a VST3 TUID.
    if(id.size()==32)for(size_t i=0;i<2;++i){
        std::swap(id[i],id[i+6]);std::swap(id[i+2],id[i+4]);
        std::swap(id[i+8],id[i+10]);std::swap(id[i+12],id[i+14]);
    }
    return id;
}
string standardId(const Info& x){
#ifdef _WIN32
    if(x.kind==Kind::Vst3)return lower(flipClassId(x.uid));
#endif
    return lower(x.uid);
}
bool compatible(const Info& a,const Info& b){
    if(a.kind!=b.kind)return false;
    bool name=!a.name.empty()&&a.name==b.name;
    bool vendor=!a.vendor.empty()&&a.vendor==b.vendor;
    if(a.uid.empty()||b.uid.empty())return name&&a.vendor==b.vendor;
    auto x=lower(a.uid),y=lower(b.uid);
    if(x!=y&&(a.kind!=Kind::Vst3||x.size()!=32||flipClassId(x)!=y))return false;
    // Some legacy VST2s expose a zero, generic, or reused identifier.
    if(a.kind==Kind::Vst2&&(x=="00000000"||x=="ffffffff"))return name&&a.vendor==b.vendor;
    return vendor||name;
}
std::optional<Info> resolvePlugin(const Info& desired,const vector<Info>& catalogue,bool allowMoved){
    int best=-1;
    const Info* winner=nullptr;
    for(auto& d:catalogue){
        if(!compatible(desired,d))continue;
        bool here=sameLocation(desired.file,d.file);
        if(!here&&!allowMoved)continue;
        int rank=128*here+32*(lower(desired.uid)==lower(d.uid))+16*(desired.name==d.name)+8*(desired.vendor==d.vendor)+
            4*(desired.instrument==d.instrument)+2*(desired.bits==d.bits)+(d.bits==int(sizeof(void*)*8));
        if(rank>best&&readable(d.file)){winner=&d;best=rank;}
    }
    return winner?std::optional<Info>(*winner):std::nullopt;
}

ScanResult discover(const Path& program,std::span<const Path> roots,const Catalog& previous,
                    const vector<Info>& known,Refresh mode,const Progress& cb){
    ScanResult out;
    out.cache.timeout=clamp(previous.timeout,3,120);
    out.cache.favorites=previous.favorites;
    bool single=mode==Refresh::Selected||mode==Refresh::Retry;
    if(single)out.cache.records=previous.records;
    std::set<Path> files;
    auto add=[&](const Path& p){
        if(!p.empty()&&isPlugin(p))files.insert(fs::absolute(p).lexically_normal());
    };
    if(mode==Refresh::Retry){
        for(auto& [name,rec]:previous.records)if(!rec.ignored&&!rec.error.empty())add(name);
    }else{
        auto paths=candidates(vector<Path>(roots.begin(),roots.end()));
        for(auto& file:paths)add(file);
        if(!single)for(auto& [name,rec]:previous.records){
            if(rec.ignored)out.cache.records[name]=rec;
            if(rec.pinned)add(name);
        }
    }
    std::map<Path,vector<const Info*>> existing;
    for(auto& v:known){
        if(single&&!files.contains(v.file)){if(!previous.disabled(v.file))out.found.push_back(v);}
        else existing[v.file].push_back(&v);
    }
    int index=0;
    for(auto& file:files){
        progress(cb,float(index++)/files.size());
        auto where=previous.records.find(file);
        auto* last=where!=previous.records.end()?&where->second:nullptr;
        auto& next=out.cache.records[file];next={};
        next.pinned=mode==Refresh::Selected||(last&&last->pinned);
        if(last&&last->ignored){
            next=*last;++out.ignored;continue;
        }
        try{
            auto bin=binaryIn(file);
            next.binary=bin.lexically_relative(file.parent_path());
            std::error_code ec;
            if(!fs::is_regular_file(bin,ec))throw Error(tr("Файл не найден","File not found"));
            next.bytes=int64_t(fs::file_size(bin));
            next.modified=fs::last_write_time(bin).time_since_epoch().count();
            if(mode==Refresh::Changed&&last&&last->binary==next.binary&&last->bytes==next.bytes&&last->modified==next.modified){
                if(!last->error.empty()){next.error=last->error;++out.failed;++out.reused;continue;}
                auto old=existing.find(file);
                if(old!=existing.end()){
                    for(auto* item:old->second)out.found.push_back(*item);
                    ++out.reused;continue;
                }
            }
            ++out.launched;
            auto entries=Bridge::inspect(program,file,out.cache.timeout*1000);
            for(auto& e:entries)out.found.push_back(std::move(e));
        }catch(const std::exception& e){next.error=e.what();++out.failed;}
    }
    progress(cb,1.f);
    std::sort(out.found.begin(),out.found.end(),[](auto& a,auto& b){
        if(a.name!=b.name)return lower(a.name)<lower(b.name);
        if(a.kind!=b.kind)return a.kind==Kind::Vst3;
        if(a.bits!=b.bits)return a.bits>b.bits;
        return a.file<b.file;
    });
    return out;
}
}
