#pragma once
#include "protocol.hpp"
namespace ml::ctl {
// Only reached through explicit command-line options, never through an MCP request.
struct OfflineSelection {
    string track,clip,device;
    bool empty()const{return track.empty()&&clip.empty()&&device.empty();}
};
J offline(const string& project,const string& exchangeFolder,J query,const OfflineSelection& selection={});
}
