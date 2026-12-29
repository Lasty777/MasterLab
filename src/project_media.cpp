#include "project_media.hpp"
#include "audio/artwork.hpp"
#include "audio/tuning.hpp"
#include <SDL3/SDL.h>
#include <set>

namespace ml::media {
namespace {
uint64_t digest(string_view s){
    uint64_t value=14695981039346656037ull;
    for(unsigned char c:s)value=(value^c)*1099511628211ull;
    return value?value:1;
}
void check(const Item& item,const Choice& c){
    if(c.to.file.empty()||c.to.cover!=item.key.cover||c.to.stream<0||c.to.stream>127||
        (c.to.cover?!c.art:(!c.src||c.src->rate<8000)))
        throw Error(tr("Неверная замена файла","Invalid replacement"));
    if(c.src&&c.src->duration()+1.e-7<item.required)
        throw Error(fmt(tr("Слишком короткий файл. Нужно %.4f с, в нём %.4f с",
                           "File too short. Need %.4f s, got %.4f s"),item.required,c.src->duration()));
    if(c.to.stream&&(item.has(Role::Reference)||item.has(Role::Convolution)||item.has(Role::Freeze)))
        throw Error(tr("Для референсов, импульсов и замороженных дорожек нужен первый поток",
                       "References, impulse responses and frozen tracks require the first stream"));
}
struct LessName {
    bool operator()(const string& a,const string& b)const{return SDL_strcasecmp(a.c_str(),b.c_str())<0;}
};
}
string Key::id()const{
    return fmt("%c%016llx-%d",cover?'i':'s',static_cast<unsigned long long>(digest(utf8(file))),stream);
}
const char* title(Role r){
    static constexpr Text names[]={{"Клипы","Clips"},{"Дубли","Takes"},{"Warp","Warp"},{"Коррекция высоты","Pitch edits"},
        {"Сэмплер","Sampler"},{"Пэды","Pads"},{"Зоны","Layers"},{"Референсы","References"},
        {"Импульсы","Impulse responses"},{"Обложка","Artwork"},{"Заморозка","Freeze"}};
    return names[int(r)].get();
}
const char* tag(Role r){
    static constexpr const char* names[]={"clip","take","warp","tune","sampler","pad","layer","reference","impulse","cover","freeze"};
    return names[int(r)];
}
string Item::description()const{
    string out;
    for(int i=0;i<int(Role::Count);++i)if(has(Role(i))){
        if(!out.empty())out+=" · ";
        out+=title(Role(i));
    }
    return out;
}
Stamp identify(const Source& s){return {s.fingerprint,s.fileBytes,s.count,s.rate,s.channels};}
Stamp identify(const Artwork& a){return {digest(a.encoded),a.encoded.size()};}
vector<Item> inventory(const Project& p){
    vector<Item> items;
    std::map<Key,size_t> byKey;
    auto add=[&](Role role,string_view where,const Path& file,const shared_ptr<Source>& s,
                 int stream=0,double required=0.){
        if(file.empty())return;
        Key k{file,stream,role==Role::Artwork};
        auto [it,first]=byKey.try_emplace(k,items.size());
        if(first){
            auto& m=items.emplace_back();
            m.key=k;m.owner=where;
            if(p.mediaIndex){
                auto a=p.mediaIndex->saved.find(k);
                if(a!=p.mediaIndex->saved.end())m.stamp=a->second;
            }
        }
        auto& m=items[it->second];
        m.roles|=1u<<int(role);m.required=std::max(m.required,required);
        ++m.uses;
        if(k.cover?!p.album.artwork:!s){m.missing=true;return;}
        if(!first&&m.src==s)return;
        auto stamp=k.cover?identify(*p.album.artwork):identify(*s);
        m.changed|=m.stamp.code&&!m.stamp.matches(stamp);
        m.stamp=stamp;m.src=s;
    };
    for(auto& t:p.tracks){
        for(auto* list:{&t.clips,&t.takes})for(auto& c:*list)if(!c.midi){
            add(list==&t.clips?Role::Clip:Role::Take,t.name,c.file,c.src,c.stream,c.offset+c.duration*c.speed);
            if(c.warp){
                auto& w=*c.warp;add(Role::Warp,t.name,w.file,w.src,w.stream,w.offset+w.duration);
            }
            if(c.tuning&&(!c.src||c.tuning->fits(c))){
                auto& w=*c.tuning;add(Role::Tune,t.name,w.file,w.src,w.stream,w.offset+w.duration*w.speed);
            }
        }
        add(Role::Sample,t.name,t.sampleFile,t.sampler,t.sample.stream);
        for(auto& [key,v]:t.pads)add(Role::Pad,t.name,v.file,v.src,v.zone.stream);
        for(auto& v:t.layers)add(Role::Layer,t.name,v.file,v.src,v.zone.stream);
        add(Role::Freeze,t.name,t.frozenFile,t.frozen,0,t.frozen?t.frozen->duration():0.);
    }
    for(auto& r:p.references)add(Role::Reference,tr("Референс","Reference"),r.file,r.src,0,r.end);
    auto ir=[&](const Bus& b){
        for(auto& slot:b.fx)if(slot.impulse&&slot.impulse->preset<0){
            auto& x=*slot.impulse;
            add(Role::Convolution,b.name,x.file,x.src,0,std::max(x.end,x.start));
        }
    };
    for(auto& t:p.tracks)ir(t);
    for(auto& g:p.groups)ir(g);
    for(auto& r:p.returns)ir(r);
    ir(p.master);
    for(auto& v:p.versions)if(v)for(auto& b:v->mix)ir(b);
    add(Role::Artwork,tr("Альбом","Album"),p.album.artFile,{});
    std::stable_sort(items.begin(),items.end(),[](auto& a,auto& b){
        return a.missing!=b.missing?a.missing:a.changed>b.changed;
    });
    return items;
}
Choice preview(const Item& item,const Path& file,const Paths& paths,int stream,const Progress& cb){
    Choice c;
    c.to={fs::absolute(file).lexically_normal(),stream<0?item.key.stream:stream,item.key.cover};
    if(c.to.cover){
        c.art=readArtwork(c.to.file);
        c.stamp=identify(*c.art);
    }else{
        c.src=importMedia(c.to.file,paths,cb,c.to.stream);
        c.stamp=identify(*c.src);
    }
    check(item,c);
    c.verified=item.stamp.matches(c.stamp);
    return c;
}
Project linked(Project p,const Plan& plan){
    if(plan.empty())return p;
    size_t count=0;
    std::map<Key,Stamp> targets;
    for(auto& v:inventory(p)){
        auto it=plan.find(v.key);
        if(it!=plan.end()){
            check(v,it->second);
            ++count;
        }
        auto k=it!=plan.end()?it->second.to:v.key;
        auto stamp=it!=plan.end()?it->second.stamp:v.stamp;
        auto [prev,first]=targets.emplace(k,stamp);
        if(!first&&!stamp.matches(prev->second))throw Error(tr("Один путь указывает на разные записи. Выберите отдельную копию",
                                                               "One path identifies two different recordings. Choose a separate copy"));
    }
    if(count!=plan.size())throw Error(tr("Список файлов изменился. Откройте его заново","File list has changed. Reopen it"));
    auto get=[&](const Path& file,int stream=0,bool cover=false)->const Choice*{
        if(file.empty())return nullptr;
        auto it=plan.find({file,stream,cover});
        return it==plan.end()?nullptr:&it->second;
    };
    for(auto& t:p.tracks){
        for(auto* list:{&t.clips,&t.takes})for(auto& c:*list)if(!c.midi){
            if(auto* f=get(c.file,c.stream)){c.src=f->src;c.stream=f->to.stream;c.file=f->to.file;}
            if(c.warp)if(auto* f=get(c.warp->file,c.warp->stream)){
                auto w=make_shared<WarpMap>(*c.warp);
                w->src=f->src;w->stream=f->to.stream;w->file=f->to.file;
                if(!w->valid())throw Error(tr("Метки Warp не подходят к записи","Warp markers do not fit the recording"));
                c.warp=std::move(w);
            }
            if(c.tuning)if(auto* f=get(c.tuning->file,c.tuning->stream)){
                auto m=make_shared<TuneMap>(*c.tuning);
                m->src=f->src;m->stream=f->to.stream;m->file=f->to.file;
                if(!m->valid())throw Error(tr("Карта высоты не подходит к записи","Pitch map does not fit the recording"));
                c.tuning=std::move(m);
            }
        }
        if(auto* f=get(t.sampleFile,t.sample.stream)){
            t.sampleFile=f->to.file;t.sampler=f->src;t.sample.stream=f->to.stream;
        }
        if(auto* f=get(t.frozenFile)){t.frozenFile=f->to.file;t.frozen=f->src;}
        for(auto& [k,pad]:t.pads)if(auto* f=get(pad.file,pad.zone.stream)){
            pad.file=f->to.file;pad.src=f->src;pad.zone.stream=f->to.stream;
        }
        for(size_t i=0;i<t.layers.size();++i)if(auto* f=get(t.layers[i].file,t.layers[i].zone.stream)){
            auto& a=t.layers.edit()[i];a.file=f->to.file;a.src=f->src;a.zone.stream=f->to.stream;a.token=newId();
        }
    }
    for(auto& r:p.references)if(auto* f=get(r.file)){
        r.file=f->to.file;r.src=f->src;r.analysis.reset();r.constrain();
    }
    auto ir=[&](Bus& bus){
        for(auto& slot:bus.fx)if(slot.impulse&&slot.impulse->preset<0)if(auto* f=get(slot.impulse->file)){
            auto copy=make_shared<Impulse>(*slot.impulse);
            copy->src=f->src;copy->file=f->to.file;slot.impulse=std::move(copy);
        }
    };
    p.eachBus(ir);
    for(auto& v:p.versions)if(v){
        auto copy=make_shared<MixVersion>(*v);
        for(auto& b:copy->mix)ir(b);
        v=std::move(copy);
    }
    if(auto* f=get(p.album.artFile,0,true)){p.album.artFile=f->to.file;p.album.artwork=f->art;}
    auto index=make_shared<Index>();
    index->saved=std::move(targets);
    p.mediaIndex=std::move(index);
    return p;
}
Scan locate(const vector<Item>& items,const Path& dir,const Paths& paths,bool recursive,const Progress& cb,
            const std::function<bool(const Path&)>& allowed){
    Scan out;
    using Group=std::pair<int,bool>;
    using Bins=std::map<Group,std::map<uint64_t,vector<const Item*>>>;
    std::map<string,vector<const Item*>,LessName> names;
    std::map<uint64_t,std::set<Group>> sizes;
    Bins bins;
    int missing=0;
    for(auto& asset:items)if(asset.missing){
        ++missing;
        names[utf8(asset.key.file.filename())].push_back(&asset);
        if(asset.stamp.code){
            Group g{asset.key.stream,asset.key.cover};
            bins[g][asset.stamp.code].push_back(&asset);
            if(asset.stamp.bytes)sizes[asset.stamp.bytes].insert(g);
        }
    }
    if(!missing)return out;
    if(!fs::is_directory(dir))throw Error(tr("Папка не найдена","Folder not found"));
    auto root=fs::canonical(dir);
    struct Candidate{Path file;Group group;bool sameName;};
    vector<Candidate> pending;
    int limit=clamp(256+missing*3,256,8192);
    std::error_code ec;
    fs::recursive_directory_iterator it(root,fs::directory_options::skip_permission_denied,ec),end;
    if(ec)throw Error(tr("Нет доступа к папке","Cannot read this folder"));
    for(;it!=end;it.increment(ec)){
        if(ec){++out.errors;ec.clear();continue;}
        if(++out.examined>50000){out.truncated=true;break;}
        if((out.examined&31)==1)progress(cb,.2f*float(out.examined)/float(out.examined+700));
        const auto& file=it->path();
        auto type=it->symlink_status(ec);
        if(ec||fs::is_symlink(type)){it.disable_recursion_pending();ec.clear();continue;}
        if(fs::is_directory(type)){
            if(!recursive||it.depth()>=24){it.disable_recursion_pending();if(recursive)out.truncated=true;continue;}
            auto real=fs::canonical(file,ec);
            if(ec||real!=file){it.disable_recursion_pending();ec.clear();}
            continue;
        }
        if(!fs::is_regular_file(type))continue;
        bool cover=ext(file)==".jpg"||ext(file)==".jpeg"||ext(file)==".png";
        if((!cover&&!supported(file))||(allowed&&!allowed(file)))continue;
        std::set<Group> groups;
        auto found=names.find(utf8(file.filename()));
        if(found!=names.end())for(auto* a:found->second)if(cover==a->key.cover){
            auto& suggested=out.possible[a->key];
            if(suggested.size()<16)suggested.push_back(file);
            if(a->stamp.code)groups.insert({a->key.stream,cover});
        }
        auto bytes=it->file_size(ec);
        if(!ec)if(auto match=sizes.find(bytes);match!=sizes.end())
            for(auto& g:match->second)if(g.second==cover)groups.insert(g);
        ec.clear();
        for(auto g:groups){
            if(pending.size()>=65536){out.truncated=true;break;}
            pending.push_back({file,g,found!=names.end()});
        }
        if(pending.size()>=65536)break;
    }
    std::sort(pending.begin(),pending.end(),[](auto& a,auto& b){
        return a.sameName!=b.sameName?a.sameName:a.file<b.file;
    });
    if(int(pending.size())>limit){pending.resize(limit);out.truncated=true;}
    for(auto& candidate:pending){
        auto& [file,g,sameName]=candidate;
        auto tick=[&](float f){progress(cb,.2f+.8f*(out.read+f)/pending.size());};
        tick(0);
        auto& byCode=bins.at(g);
        auto& sample=*byCode.begin()->second.front();
        Item probe;probe.key=sample.key;
        try{
            Choice c=preview(probe,file,paths,g.first,tick);
            if(auto m=byCode.find(c.stamp.code);m!=byCode.end())for(auto* asset:m->second){
                if(!asset->stamp.matches(c.stamp))continue;
                check(*asset,c);
                c.verified=true;
                auto [it,newMatch]=out.verified.emplace(asset->key,c);
                if(!newMatch){
                    ++out.duplicates;
                    // Identical audio. Prefer the original filename over a renamed copy.
                    if(!SDL_strcasecmp(utf8(asset->key.file.filename()).c_str(),utf8(file.filename()).c_str())&&
                        SDL_strcasecmp(utf8(asset->key.file.filename()).c_str(),utf8(it->second.to.file.filename()).c_str()))it->second=c;
                }
            }
        }catch(const Cancelled&){throw;}
        catch(const std::runtime_error&){++out.errors;}
        ++out.read;
    }
    progress(cb,1.f);
    return out;
}
}
