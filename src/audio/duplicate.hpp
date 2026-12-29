#pragma once
#include "model.hpp"

namespace ml {
// A duplicated channel must not share live VSTs, hardware routes or persistent
// IDs with the original. Clip media and immutable state are safe to share.
inline Track duplicateTrack(const Track& source,const Paths& paths,int rate,bool material=true){
    auto copy=source;
    copy.id=newId();copy.midiOut={};copy.name+=tr(" · копия"," · copy");copy.color=(copy.color+1)%8;
    if(!material){
        copy.clips.clear();copy.takes.clear();copy.frozen.reset();copy.frozenFile.clear();
    }else{
        for(auto* items:{&copy.clips,&copy.takes})for(auto& c:*items){
            c.id=newId();
            for(auto& n:c.notes.edit())n.id=newId();
        }
    }
    for(auto& mod:copy.macros.modulators){mod.id=newId();if(mod.source==source.id)mod.source=copy.id;}
    for(auto& m:copy.fx){
        if(m.plugin&&m.plugin->healthy()){
            auto state=m.plugin->save();m.plugin=plug::Bridge::create(paths.binary,m.info,rate,state);
        }else if(m.plugin)m.plugin.reset();
        Id old=m.id;m.id=newId();
        if(m.type==Fx::Parallel)for(auto& child:copy.fx)if(child.parent==old)child.parent=m.id;
        for(auto& lane:copy.lanes)if(lane.slot==old)lane.slot=m.id;
        for(auto& map:copy.macros.mappings)if(map.slot==old)map.slot=m.id;
    }
    return copy;
}
}
