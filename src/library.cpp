#include "library.hpp"
#include <condition_variable>
#include <SDL3/SDL.h>
#include <sstream>
#ifdef _WIN32
#include <windows.h>
#endif

namespace ml {
string LibraryItem::key()const{
    if(kind==MediaKind::Device)return "fx/"+std::to_string(storedDevice(Fx(index)));
    if(kind==MediaKind::Patch)return "patch/"+std::to_string(index);
    if(kind==MediaKind::Plugin)return "plugin/"+utf8(file)+"/"+name;
    return "file/"+utf8(file.lexically_normal());
}
const Bookmark* LibraryPrefs::find(const string& key)const{
    auto it=labels.find(key);
    return it==labels.end()?nullptr:&it->second;
}
string LibraryPrefs::colorName(int color)const{
    if(color<=0||color>8)return tr("Все цвета","All colors");
    if(!names[color-1].empty())return names[color-1];
    constexpr Text colors[]={{"Мята","Mint"},{"Лаванда","Lavender"},{"Синий","Blue"},{"Персик","Peach"},
                             {"Розовый","Pink"},{"Зелёный","Green"},{"Жёлтый","Yellow"},{"Голубой","Sky"}};
    return colors[color-1].get();
}
void LibraryPrefs::assign(const string& key,int color,string tags){
    if(key.empty())return;
    if(color<1){labels.erase(key);return;}
    if(!labels.contains(key)&&labels.size()>=2048)throw Error(tr("В избранном уже 2048 объектов","The 2048 favorite limit has been reached"));
    labels[key]={std::min(color,8),std::move(tags)};
}
MediaKind mediaKind(const Path& path){
    auto type=ext(path);
    if(type==".mlab")return MediaKind::Project;
    if(type==".mlp")return MediaKind::Rack;
    if(type==".mid"||type==".midi")return MediaKind::Midi;
    if(!supported(path))return MediaKind::Unknown;
    return isVideo(path)?MediaKind::Video:MediaKind::Audio;
}
namespace {
void order(Catalog& index){
    std::sort(index.files.begin(),index.files.end(),[](auto& a,auto& b){
        if((a.kind==MediaKind::Folder)!=(b.kind==MediaKind::Folder))return a.kind==MediaKind::Folder;
        int n=SDL_strcasecmp(a.name.c_str(),b.name.c_str());
        return n?n<0:a.file<b.file;
    });
}
}
Catalog listMedia(const Path& folder,bool deep,const Progress& cb){
    Catalog result;
    std::error_code ec;
    if(!fs::is_directory(folder,ec)){
        result.error=tr("Папка недоступна","Folder unavailable");return result;
    }
    vector<Path> dirs{folder};
    size_t visited=0;
    while(!dirs.empty()){
        auto directory=std::move(dirs.back());dirs.pop_back();
        std::error_code error;
        for(fs::directory_iterator it(directory,fs::directory_options::skip_permission_denied,error),end;it!=end&&!error;it.increment(error)){
            if((visited++&63)==0)progress(cb,0);
            if(result.files.size()>=150000||visited>400000||dirs.size()>50000){result.limited=true;break;}
            auto& f=it->path();
            string name=utf8(f.filename());
            if(name.empty()||name[0]=='.')continue;
            bool folderItem=it->is_directory(ec);
            if(ec)continue;
            auto kind=folderItem?MediaKind::Folder:mediaKind(f);
            if(kind==MediaKind::Unknown)continue;
            if(folderItem&&deep&&!it->is_symlink(ec)&&!ec){
                // Avoid descending through links or junctions, which can revisit
                // the same hierarchy or leave the selected tree.
#ifdef _WIN32
                const auto attr=GetFileAttributesW(f.c_str());
                if(attr!=INVALID_FILE_ATTRIBUTES&&!(attr&FILE_ATTRIBUTE_REPARSE_POINT))dirs.push_back(f);
#else
                dirs.push_back(f);
#endif
            }
            if(!folderItem&&!it->is_regular_file(ec))continue;
            if(folderItem&&directory!=folder)continue;
            result.files.push_back({f,std::move(name),kind,-1,directory==folder?string{}:utf8(directory.lexically_relative(folder))});
        }
        if(error&&directory==folder)result.error=error.message();
        if(result.limited)break;
    }
    progress(cb,.92f);order(result);progress(cb,1);
    return result;
}
Catalog listedFiles(const LibraryPrefs& prefs,const Progress& cb){
    Catalog result;int i=0;
    for(const auto& [key,mark]:prefs.labels){
        if(!key.starts_with("file/"))continue;
        progress(cb,float(i++)/prefs.labels.size());
        Path file=path(key.substr(5));std::error_code ec;
        auto kind=fs::is_directory(file,ec)?MediaKind::Folder:mediaKind(file);
        auto detail=fs::exists(file,ec)?utf8(file.parent_path()):tr("Не найден","Missing");
        result.files.push_back({file,utf8(file.filename()),kind,-1,std::move(detail)});
    }
    order(result);return result;
}
vector<int> searchMedia(const vector<LibraryItem>& items,const LibraryPrefs& prefs,string query,int kind,int color){
    std::istringstream input(std::move(query));
    vector<string> tokens;
    for(string word;input>>word;)tokens.push_back(word);
    vector<int> out;out.reserve(items.size());
    for(size_t i=0;i<items.size();++i){
        auto& item=items[i];
        if(kind>0&&item.kind!=MediaKind(kind))continue;
        auto* mark=(!color&&tokens.empty())||prefs.labels.empty()?nullptr:prefs.find(item.key());
        if(color&&(!mark||mark->color!=color))continue;
        bool match=true;
        for(auto& word:tokens){
            auto* s=word.c_str();
            if(SDL_strcasestr(item.name.c_str(),s)||SDL_strcasestr(item.detail.c_str(),s)||
                (mark&&SDL_strcasestr(mark->tags.c_str(),s)))continue;
            match=false;break;
        }
        if(match)out.push_back(int(i));
    }
    return out;
}
MediaInfo inspectMedia(shared_ptr<Source> src,const Progress& cb){
    if(!src)throw Error(tr("Файл не загружен","Missing source file"));
    MediaInfo result{src->file,src};result.measured=true;
    if(src->duration()<.5||src->peak<.0002f)return result;
    auto c=Clip::audio(src);
    c.duration=std::min(32.,c.duration);
    try{
        auto deck=scanDeck(c,cb);
        result.bpm=deck.detected;result.confidence=deck.confidence;result.loudness=deck.lufs;
        if(deck.key>=0&&deck.keyScore>.08f)result.key=deck.keyName();
    }catch(const Cancelled&){throw;}catch(const Error&){}
    return result;
}
namespace {
template<class T> class Latest {
    using Publish=std::function<void(T)>;
    using Work=std::function<void(const Progress&,const Publish&)>;
    std::atomic<uint64_t> serial{};
    std::mutex guard;
    std::condition_variable signal;
    Work job;
    std::optional<T> result;
    bool stop{};
    std::thread thread;
    void run(){
        SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
        for(;;){
            uint64_t stamp;
            Work task;
            {
                std::unique_lock lock(guard);
                signal.wait(lock,[&]{return stop||bool(job);});
                if(stop)return;
                stamp=serial.load();task=std::exchange(job,{});
            }
            auto check=[&](float v){if(stamp!=serial.load())throw Cancelled();fraction=v;};
            auto done=[&](T v){
                std::lock_guard lock(guard);
                if(stamp==serial.load())result.emplace(std::move(v));
            };
            try{task(check,done);}
            catch(const Cancelled&){}
            catch(const std::exception& e){T failed;failed.error=e.what();done(std::move(failed));}
            std::lock_guard lock(guard);
            if(stamp==serial.load())busy=false;
        }
    }
public:
    std::atomic<float> fraction{};
    std::atomic<bool> busy{};
    void request(Work work){
        std::lock_guard lock(guard);
        if(!thread.joinable()&&work)thread=std::thread([this]{run();});
        ++serial;fraction=0;busy=bool(work);
        result.reset();job=std::move(work);signal.notify_one();
    }
    std::optional<T> fetch(){
        std::lock_guard lock(guard);
        return std::exchange(result,{});
    }
    ~Latest(){
        {std::lock_guard lock(guard);stop=true;++serial;signal.notify_all();}
        if(thread.joinable())thread.join();
    }
};
}
struct LibraryReader::Impl {
    Latest<Catalog> catalog;
    Latest<MediaInfo> media;
};
LibraryReader::LibraryReader():p(std::make_unique<Impl>()){}
LibraryReader::~LibraryReader()=default;
void LibraryReader::scan(const Path& folder,bool deep){
    p->catalog.request([folder,deep](auto& cb,auto& done){done(listMedia(folder,deep,cb));});
}
void LibraryReader::favorites(const LibraryPrefs& prefs){
    p->catalog.request([prefs](auto& cb,auto& done){done(listedFiles(prefs,cb));});
}
void LibraryReader::preview(const Paths& paths,const Path& file){
    p->media.request([paths,file](auto& cb,auto& done){
        auto src=importMedia(file,paths,[&](float v){cb(.85f*v);});
        cb(.85f);
        done(MediaInfo{file,src});
        auto result=inspectMedia(src,[&](float v){cb(.85f+.15f*v);});
        result.file=file;
        done(std::move(result));
    });
}
void LibraryReader::cancelScan(){p->catalog.request({});}
void LibraryReader::cancelPreview(){p->media.request({});}
bool LibraryReader::listing()const{return p->catalog.busy.load();}
bool LibraryReader::loading()const{return p->media.busy.load();}
float LibraryReader::progress()const{return p->media.fraction.load();}
std::optional<Catalog> LibraryReader::catalog(){return p->catalog.fetch();}
std::optional<MediaInfo> LibraryReader::media(){return p->media.fetch();}
}
