#pragma once
#include "model.hpp"

namespace ml::media {
struct Key {
    Path file;
    int stream{};
    bool cover{};
    bool operator==(const Key&)const=default;
    bool operator<(const Key& k)const{
        if(file!=k.file)return file<k.file;
        return stream!=k.stream?stream<k.stream:cover<k.cover;
    }
    string id()const;
};
struct Stamp {
    uint64_t code{},bytes{};
    int64_t count{};
    int rate{},channels{};
    bool matches(const Stamp& b)const{return code&&code==b.code&&rate==b.rate&&count==b.count;}
    double duration()const{return rate?double(count)/rate:0.;}
};
struct Index {
    std::map<Key,Stamp> saved;
};
enum class Role {Clip,Take,Warp,Tune,Sample,Pad,Layer,Reference,Convolution,Artwork,Freeze,Count};
const char* title(Role);
const char* tag(Role);
Stamp identify(const Source&);
Stamp identify(const Artwork&);
struct Item {
    Key key;
    Stamp stamp;
    uint32_t roles{};
    int uses{};
    bool missing{},changed{};
    double required{};
    string owner;
    shared_ptr<Source> src;
    bool has(Role r)const{return (roles&(1u<<int(r)))!=0;}
    string description()const;
};
vector<Item> inventory(const Project&);
struct Choice {
    Key to;
    Stamp stamp;
    shared_ptr<Source> src;
    shared_ptr<const Artwork> art;
    bool verified{};
};
using Plan=std::map<Key,Choice>;
Choice preview(const Item&,const Path&,const Paths&,int stream=-1,const Progress& cb={});
// Only full content matches enter the plan. Unverified names are suggestions, never automatic.
struct Scan {
    Plan verified;
    std::map<Key,vector<Path>> possible;
    int examined{},read{},errors{},duplicates{};
    bool truncated{};
};
Scan locate(const vector<Item>& items,const Path& dir,const Paths&,bool recursive,const Progress& cb={},
            const std::function<bool(const Path&)>& allowed={});
Project linked(Project, const Plan&);
}
