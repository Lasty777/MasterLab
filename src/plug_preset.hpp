#pragma once
#include "plug_catalog.hpp"

namespace ml::plug {
// A preset can only be used with an already selected plug-in. No file in this
// format names a binary to load.
using State=vector<uint8_t>;
string encodePreset(const Info&,std::span<const uint8_t> state,string_view suffix,string label={},int32_t version=0);
State decodePreset(const Info&,string_view data,string_view suffix);
void savePluginPreset(const Path&,const Info&,Bridge&);
shared_ptr<const State> loadPluginPreset(const Path&,const Info&);
}
