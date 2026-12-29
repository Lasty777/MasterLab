#include "session.hpp"
#include "audio/album.hpp"

namespace ml::ctl {
namespace {
string field(const J& j,const char* key,const string& initial,size_t size=240){
    if(j.contains(key)&&j.at(key).is_null())return {};
    return word(j,key,initial,size);
}
}
J Script::albumCommand(const J& j,const string& op){
    if(op=="reference.edit"){
        int index=whole(j,"index",0,referenceCount-1);
        auto& r=p.references[index];ensure(bool(r.src),"Reference unavailable");
        r.gain=float(number(j,"gain",-48,24,r.gain));r.offset=number(j,"offset",-86400,86400,r.offset);
        r.weight=float(number(j,"weight",0,1,r.weight));
        if(j.contains("from")||j.contains("to")){
            r.start=number(j,"from",0,r.src->duration(),r.start);
            r.end=number(j,"to",r.start,r.src->duration(),r.region()?r.end:r.src->duration());
            ensure(r.region()||(!r.start&&!r.end),"Empty reference interval");
            r.analysis=make_shared<Analysis>(scanSource(*r.src,progress,r.start,r.end));
        }
        return {{"index",index},{"length",r.length()},{"gain",r.gain},{"offset",r.offset},{"weight",r.weight}};
    }
    if(op=="marker.set"){
        auto index=whole(j,"index",0,int(p.markers.size())-1);
        auto m=p.markers[index];
        m.title=word(j,"title",m.title);m.artist=field(j,"artist",m.artist);
        if(j.contains("isrc"))m.isrc=isrcCode(field(j,"isrc",m.isrc,32));
        auto time=number(j,"time",0,86400,m.time);
        if(m.time!=time){
            m.time=time;
            p.markers.erase(p.markers.begin()+index);
            auto it=std::upper_bound(p.markers.begin(),p.markers.end(),time,[](double t,const Marker& other){return t<other.time;});
            index=int(it-p.markers.begin());p.markers.insert(it,m);
        }else p.markers[index]=m;
        return {{"index",index},{"title",m.title},{"time",m.time},{"artist",m.artist},{"isrc",m.isrc}};
    }
    auto& a=p.album;
    if(op=="album.set"){
        a.title=field(j,"title",a.title);a.artist=field(j,"artist",a.artist);
        a.date=field(j,"date",a.date,64);a.genre=field(j,"genre",a.genre,128);
        if(j.contains("barcode"))a.barcode=albumCode(field(j,"barcode",a.barcode,32));
        return {{"title",a.title},{"artist",a.artist},{"genre",a.genre},{"date",a.date},{"barcode",a.barcode}};
    }
    if(op=="album.artwork"){
        if(j.contains("file")&&j.at("file").is_null()){
            a.artFile.clear();a.artwork.reset();return {{"artwork",false}};
        }
        auto file=sourcePath(j,true);
        a.artwork=readArtwork(file);a.artFile=file;
        return {{"artwork",true},{"source",utf8(file.filename())},{"width",a.artwork->width},{"height",a.artwork->height}};
    }
    ensure(op=="album.append","Unknown album operation");
    vector<Path> files;
    for(const auto& item:rows(j,"files",1,99)){
        auto file=sourcePath({{"file",item}});
        ensure(supported(file),"Only audio or video files can be used in an album");
        files.push_back(file);
    }
    auto first=p.tracks.size();
    appendAlbum(p,files,env.paths,float(number(j,"gap",-15,30,0)),flag(j,"match",false),progress);
    J tracks=J::array();
    for(auto i=first;i<p.tracks.size();++i)tracks.push_back(clipInfo(p.tracks[i].clips[0],p.tracks[i].id));
    return {{"clips",std::move(tracks)},{"length",p.duration()},{"markers",p.markers.size()}};
}
}
