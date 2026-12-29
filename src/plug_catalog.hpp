#pragma once
#include "host/protocol.hpp"
#include <map>
#include <set>

namespace ml::plug {
struct ProbeRecord {
    int64_t bytes{-1},modified{};
    Path binary;
    string error;
    bool pinned{},ignored{};
};
struct Catalog {
    std::map<Path,ProbeRecord> records;
    std::set<string> favorites;
    int timeout{15};
    bool favorite(const Info&)const;
    void star(const Info&);
    bool disabled(const Path&)const;
    void ignore(vector<Info>&,const Path&,bool);
};
enum class Refresh {Changed,Full,Selected,Retry};
struct ScanResult {
    Catalog cache;
    vector<Info> found;
    int launched{},reused{},ignored{},failed{};
};
ScanResult discover(const Path& program,std::span<const Path> roots,const Catalog&,const vector<Info>&,Refresh,const Progress& cb={});
string flipClassId(string uid);
string standardId(const Info&);
bool compatible(const Info&,const Info&);
std::optional<Info> resolvePlugin(const Info&,const vector<Info>&,bool allowMoved);
}
