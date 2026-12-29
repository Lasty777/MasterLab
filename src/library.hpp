#pragma once
#include "audio/automix.hpp"

namespace ml {
enum class MediaKind:int { Folder,Audio,Video,Midi,Project,Rack,Device,Plugin,Patch,Unknown };
struct LibraryItem {
    Path file;
    string name;
    MediaKind kind{MediaKind::Unknown};
    int index{-1};
    string detail;
    bool playable()const{return kind==MediaKind::Audio||kind==MediaKind::Video;}
    bool device()const{return kind==MediaKind::Device||kind==MediaKind::Plugin||kind==MediaKind::Patch;}
    string key()const;
};
struct Bookmark {
    int color{1};
    string tags;
};
struct LibraryPrefs {
    bool autoplay{},repeat{};
    float volume{-12};
    std::map<string,Bookmark> labels;
    std::array<string,8> names{};
    string colorName(int color)const;
    void assign(const string& key,int color,string tags={});
    const Bookmark* find(const string& key)const;
};
struct Catalog {
    vector<LibraryItem> files;
    string error;
    bool limited{};
};
struct MediaInfo {
    Path file;
    shared_ptr<Source> src;
    string error,key;
    float bpm{},confidence{},loudness{-160};
    bool measured{};
};
MediaKind mediaKind(const Path&);
Catalog listMedia(const Path& folder,bool deep,const Progress& cb={});
Catalog listedFiles(const LibraryPrefs& prefs,const Progress& cb={});
vector<int> searchMedia(const vector<LibraryItem>& items,const LibraryPrefs&,string query,int kind,int color);
MediaInfo inspectMedia(shared_ptr<Source>,const Progress& cb={});

// One background operation per queue. A superseded request cannot publish
// results into the current view, even when a decoder takes time to cancel.
class LibraryReader {
    struct Impl;
    std::unique_ptr<Impl> p;
public:
    LibraryReader();
    ~LibraryReader();
    void scan(const Path&,bool recursive);
    void favorites(const LibraryPrefs&);
    void preview(const Paths&,const Path&);
    void cancelPreview();
    void cancelScan();
    bool listing()const;
    bool loading()const;
    float progress()const;
    std::optional<Catalog> catalog();
    std::optional<MediaInfo> media();
};
}
