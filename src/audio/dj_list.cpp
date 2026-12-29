#include "automix.hpp"
#include <nlohmann/json.hpp>
#include <sstream>

namespace ml {
void DJSet::move(int from,int to){
    int n=int(decks.size());
    if(from<0||from>=n||to>=n||to==from)return;
    syncLinks();
    vector<int> order;
    for(int i=0;i<n;++i)if(i!=from)order.push_back(i);
    if(to>=0)order.insert(order.begin()+to,from);
    vector<DJLink> changed;
    for(int i=0;i+1<int(order.size());++i){
        auto left=order[i],right=order[i+1];
        // Keep the outgoing setup with its track. An incoming cue belongs
        // to the new right track, even after moving another pair around it.
        DJLink link=left<int(links.size())?links[left]:DJLink{};
        link.in=right>0?links[right-1].in:-1;
        changed.push_back(link);
    }
    vector<DJDeck> next;next.reserve(order.size());
    for(int i:order)next.push_back(std::move(decks[i]));
    decks.swap(next);links.swap(changed);
}
vector<double> DJSet::timeline()const{
    vector<double> starts(decks.size()+1);
    double at=0;
    for(int i=0;i<int(decks.size());++i){
        const auto& d=decks[i];
        double first=i?plan(i-1).b:(skip?std::max(0.,d.start-.12):0.);
        double finish=i+1<int(decks.size())?plan(i).a:(skip?std::min(d.clip.duration,d.stop+.12):d.clip.duration);
        starts[i]=at;
        at+=finish-first;
        if(i){
            auto p=plan(i-1);
            if(p.locked&&std::abs(p.bpmA-p.bpmB)>.0001)at+=p.duration-p.lenB;
        }
    }
    starts.back()=at;
    return starts;
}
namespace {
using Json=nlohmann::json;
string local(const Path& base,const Path& f){
    if(f.empty())throw Error(tr("У трека нет исходного файла","A track has no source file"));
    auto absolute=fs::absolute(f).lexically_normal();
    auto relative=absolute.lexically_relative(base);
    if(!relative.empty()&&*relative.begin()!="..")return utf8(relative);
    return utf8(absolute);
}
string safeLine(string s){
    for(char& c:s)if(c=='\r'||c=='\n')c=' ';
    return s;
}
Path resolve(const Path& base,string name,bool allowVideo){
    if(name.empty()||name.size()>32768||name.find_first_of("\r\n")!=string::npos||name.find('\0')!=string::npos
       ||name.find("://")!=string::npos||name.starts_with("//")||name.starts_with("\\\\"))
        throw Error(tr("Плейлист должен содержать пути к локальным файлам","Only local files can be used in a playlist"));
#ifndef _WIN32
    if(name.find('/')==string::npos)std::replace(name.begin(),name.end(),'\\','/');
#endif
    Path p=path(name);
    if(!p.is_absolute())p=base/p;
    if(!supported(p)||(isVideo(p)&&!allowVideo))
        throw Error(utf8(p.filename())+tr(" — проверьте формат и настройки видео"," — check format and video settings"));
    std::error_code ec;
    if(!fs::is_regular_file(p,ec))throw Error(tr("Не найден файл — ","File not found — ")+utf8(p));
    return p.lexically_normal();
}
Json playlist(const string& content){
    auto rows=Json::array();
    std::istringstream input(content);
    string line;
    while(std::getline(input,line)){
        if(line.starts_with("\xef\xbb\xbf"))line.erase(0,3);
        if(!line.empty()&&line.back()=='\r')line.pop_back();
        if(line.empty()||line[0]=='#')continue;
        rows.push_back({{"file",line}});
        if(rows.size()>maxDecks)break;
    }
    return {{"tracks",std::move(rows)}};
}
template<class T>T number(const Json& j,const char* key,T initial,T lo,T hi){
    double v=j.value(key,double(initial));
    return std::isfinite(v)?T(clamp(v,double(lo),double(hi))):initial;
}
}
bool isDJList(const Path& p){
    auto s=ext(p);
    return s==".mldj"||s==".m3u8"||s==".m3u";
}
void saveDJList(const DJSet& set,const Path& file){
    bool simple=ext(file)==".m3u8";
    if(!simple&&ext(file)!=".mldj")throw Error(tr("Выберите формат MLDJ или M3U8","Choose MLDJ or M3U8"));
    if(set.decks.empty()||set.decks.size()>maxDecks||set.links.size()+1!=set.decks.size())
        throw Error(tr("Проверьте число треков и переходов","Check the tracks and transitions"));
    const auto base=fs::absolute(file).parent_path();
    Json root={{"type","MasterLab AutoMix"},{"version",1},{"match",set.match},{"level",set.level},{"skip",set.skip},
               {"mute",set.mute},{"markers",set.markers},{"tracks",Json::array()},{"links",Json::array()}};
    string lines="#EXTM3U\n";
    for(auto& d:set.decks){
        auto& c=d.clip;
        auto name=local(base,c.file);
        if(simple){
            if(name!=safeLine(name))throw Error(tr("Имя файла содержит перевод строки","Line break in playlist filename"));
            if(name.starts_with('#'))name="./"+name;
            lines+="#EXTINF:"+std::to_string(c.src?int(c.src->duration()):-1)+","+safeLine(c.name)+"\n"+name+"\n";
        }else root["tracks"].push_back({{"file",name},{"name",c.name},{"stream",c.stream},{"duration",c.duration},
            {"offset",c.offset},{"speed",c.speed},{"gain",c.gain},{"reverse",c.reverse},{"bpm",d.bpm},{"clip",c.id},
            {"fadeIn",c.fadeIn},{"fadeOut",c.fadeOut},{"curve",int(c.curve)},
            {"inLaw",int(c.inShape.law)},{"outLaw",int(c.outShape.law)},{"inBend",c.inShape.bend},{"outBend",c.outShape.bend},
            {"inFirst",c.inShape.from},{"outFirst",c.outShape.from},{"inLast",c.inShape.to},{"outLast",c.outShape.to}});
    }
    if(!simple)for(auto& x:set.links){
        root["links"].push_back({{"speed",int(x.speed)},{"style",int(x.style)},{"bars",x.bars},{"meter",x.meter},
            {"seconds",x.seconds},{"cross",x.cross},{"frequency",x.frequency},{"out",x.out},{"in",x.in}});
    }
    saveText(file,simple?lines:root.dump(1,' ',false,Json::error_handler_t::replace));
}
DJSet readDJList(const Path& file,const Paths& paths,bool allowVideo,const Progress& cb){
    const bool native=ext(file)==".mldj";
    auto content=readText(file,4*1024*1024);
    Json root=native?Json::parse(content):playlist(content);
    if(native&&(root.value("type","")!="MasterLab AutoMix"||root.value("version",0)!=1))
        throw Error(tr("Неизвестный формат сета","Unknown set format"));
    auto& rows=root.at("tracks");
    if(!rows.is_array()||rows.empty()||rows.size()>maxDecks)
        throw Error(tr("Нужно от 1 до 64 треков","A set needs 1 to 64 tracks"));
    DJSet out;
    out.match=root.value("match",true);out.skip=root.value("skip",true);
    out.mute=root.value("mute",true);out.markers=root.value("markers",true);
    out.level=number(root,"level",-16.f,-30.f,-6.f);
    const auto base=fs::absolute(file).parent_path();
    std::map<std::pair<Path,int>,shared_ptr<Source>> cache;
    for(auto& item:rows){
        size_t index=out.decks.size();
        progress(cb,float(index)/rows.size());
        auto file=resolve(base,item.at("file").get<string>(),allowVideo);
        int stream=number(item,"stream",0,0,127);
        auto& source=cache[{file,stream}];
        if(!source)source=importMedia(file,paths,[&](float x){progress(cb,(index+.46f*x)/rows.size());},stream);
        Clip c=Clip::audio(source);
        c.stream=stream;c.file=file;
        if(native){
            c.id=item.value("clip",c.id);
            c.name=item.value("name",c.name).substr(0,4096);c.reverse=item.value("reverse",false);
            c.offset=number(item,"offset",0.,0.,source->duration());
            c.duration=number(item,"duration",c.duration,0.,86400.);
            c.speed=number(item,"speed",1.,.0625,16.);
            c.gain=number(item,"gain",0.f,-96.f,36.f);
            c.fadeIn=number(item,"fadeIn",0.f,0.f,86400.f);c.fadeOut=number(item,"fadeOut",0.f,0.f,86400.f);
            c.curve=Curve(number(item,"curve",0,0,fadeCurves-1));
            c.inShape.law=Curve(number(item,"inLaw",-1,-1,fadeCurves-1));c.outShape.law=Curve(number(item,"outLaw",-1,-1,fadeCurves-1));
            c.inShape.bend=number(item,"inBend",0.f,-.98f,.98f);c.outShape.bend=number(item,"outBend",0.f,-.98f,.98f);
            c.inShape.from=number(item,"inFirst",0.,0.,1.);c.outShape.from=number(item,"outFirst",0.,0.,1.);
            c.inShape.to=number(item,"inLast",1.,c.inShape.from,1.);c.outShape.to=number(item,"outLast",1.,c.outShape.from,1.);
            c.constrain();
        }
        auto d=scanDeck(std::move(c),[&](float x){progress(cb,(index+.46f+.54f*x)/rows.size());});
        float bpm=number(item,"bpm",0.f,0.f,320.f);if(bpm>=30)d.bpm=bpm;
        out.decks.push_back(std::move(d));
    }
    out.syncLinks();
    if(native){
        auto& links=root.at("links");
        if(!links.is_array()||links.size()!=out.links.size())
            throw Error(tr("Число переходов не совпадает с сетом","Transition count does not match the set"));
        for(size_t i=0;i<links.size();++i){
            auto& j=links[i];auto& l=out.links[i];
            l.style=DJStyle(number(j,"style",0,0,int(DJStyle::Cut)));
            l.speed=DJSpeed(number(j,"speed",0,0,int(DJSpeed::Free)));
            l.bars=number(j,"bars",8,1,64);l.meter=number(j,"meter",4,2,7);
            l.seconds=number(j,"seconds",8.f,.1f,120.f);l.cross=number(j,"cross",50.f,10.f,90.f);
            l.frequency=number(j,"frequency",150.f,60.f,400.f);
            l.out=number(j,"out",-1.,-1.,out.decks[i].clip.duration);
            l.in=number(j,"in",-1.,-1.,out.decks[i+1].clip.duration);
        }
    }
    progress(cb,1.f);
    return out;
}
}
