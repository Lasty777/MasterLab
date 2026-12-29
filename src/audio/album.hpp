#pragma once
#include "render.hpp"
#include "artwork.hpp"

namespace ml {
struct AlbumOptions {
    bool normalize{},split{true},depth24{true};
    int format{4};
};
inline constexpr std::array<int,11> albumFormats={0,1,3,4,5,6,7,8,9,13,18};
string isrcCode(string s);
string albumCode(string s);
void appendAlbum(Project&,const vector<Path>&,const Paths&,float gap,bool match,const Progress& cb={});
struct AlbumResult {Path folder;Analysis master;int sections{},splitPasses{};float splitTrim{};};
AlbumResult exportAlbum(Project,const Paths&,const Path& folder,AlbumOptions,const Progress& cb={});
}
