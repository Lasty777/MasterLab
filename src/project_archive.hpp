#pragma once
#include "storage.hpp"
namespace ml::archive {
struct Channel {
    string name;
    int color{},clips{},devices{};
    double duration{};
    float volume{};
    bool mute{};
};
struct Stats {
    int tracks{},clips{},markers{},devices{},rate{},notes{};
    double duration{},bpm{};
    vector<Channel> channels;
};
struct Entry {
    Id project{},token{};
    Path file;
    string name,title,source;
    int slot{};
    int64_t stamp{};
    uint64_t bytes{};
    Stats stats;
    bool pinned()const{return slot==0;}
};
struct Index {
    vector<Entry> items;
    uint64_t bytes{};
    int rejected{};
};
// Automatic entries are replaced only within the numbered slots reserved
// by this project. A named checkpoint is always a new, ordinary .mlab file.
Path folder(const Paths&,Id);
bool managed(const Paths&,const Path&);
Stats describe(const Project&);
Index list(const Paths&,Id project=0,const Progress& cb={});
Entry preserve(const Paths&,const Path& previous,int slots);
Entry pin(const Paths&,Project,string name,Path source={});
Entry keep(const Paths&,const Entry&,string name);
LoadResult restore(const Entry&,const Paths&,const Preferences&,const Progress& cb={});
}
