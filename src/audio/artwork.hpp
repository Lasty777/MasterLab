#pragma once
#include "converter.hpp"

namespace ml {
struct Artwork {
    bool jpeg{};
    int width{},height{},bits{};
    string encoded;
    int previewW{},previewH{};
    vector<uint32_t> preview;
    const char* mime()const{return jpeg?"image/jpeg":"image/png";}
    const char* suffix()const{return jpeg?".jpg":".png";}
};
shared_ptr<const Artwork> readArtwork(const Path& file);
// Attached pictures for stream copying by the bundled audio converter.
// The two temporary metadata sources are shared by all cuts on an album.
class CoverTags {
    shared_ptr<const Artwork> art;
    TemporaryFile image,comment;
public:
    CoverTags(const Paths&,shared_ptr<const Artwork>,int format);
    vector<string> inputs(string_view suffix)const;
    void finishWave(const Path& freshlyTaggedFile)const;
};
}
