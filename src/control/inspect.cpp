#include "session.hpp"
#include "audio/expression.hpp"
#include "audio/converter.hpp"
#include "audio/album.hpp"
#include <numeric>

namespace ml::ctl {
J Page::finish(string_view view){
    J result={{"view",view},{"items",std::move(values)},{"total",total},{"offset",offset}};
    if(offset+limit<total)result["next"]=offset+limit;
    return result;
}
J overview(const Project& p){
    size_t clips=0,notes=0;
    for(auto& t:p.tracks){clips+=t.clips.size();for(auto& c:t.clips)notes+=c.notes.size();}
    J data={{"title",p.title},{"rate",p.rate},{"bpm",p.bpm},{"meter",p.signature.text()},
        {"tempo_points",p.tempoMap?p.tempoMap->marks.size():1},{"quarters",p.quarter(p.duration())},
        {"length",p.duration()},{"loop",p.loop},{"loop_start",p.loopStart},{"loop_end",p.loopEnd},
        {"target",p.target},{"ceiling",p.ceiling},{"tracks",p.tracks.size()},{"groups",p.groups.size()},
        {"master",uid(p.master.id)},{"returns",p.returns.size()},{"patterns",p.patterns.size()},
        {"clips",clips},{"notes",notes},{"markers",p.markers.size()},{"missing_plugins",p.missingPlugins()},
        {"key",p.key.name()},{"root",p.key.root},{"scale",p.key.scale}};
    for(int k=0;k<int(p.returns.size());++k)data[fmt("return_%c",'a'+k)]=uid(p.returns[k].id);
    return data;
}
J busInfo(const Bus& b,string_view type){
    return {{"id",uid(b.id)},{"type",type},{"name",b.name},{"volume",b.volume},{"trim",b.trim},{"mute",b.mute},
        {"solo",b.solo},{"pan",b.pan},{"width",b.width},{"invert",b.invert},{"mono",b.mono},{"bypass",b.bypass},
        {"send_a",b.sends[0].amount},{"send_b",b.sends[1].amount},{"pre_a",b.sends[0].pre},{"pre_b",b.sends[1].pre},{"delay_ms",b.trackDelay},
        {"cross_group",b.crossGroup},{"crossfade",b.crossfade},{"cross_law",optionAt(int(b.crossLaw),crossLaws)},{"output",b.output?uid(b.output):type=="master"?"monitor":"master"},
        {"devices",b.fx.size()},{"lanes",b.lanes.size()},{"modulators",b.macros.modulators.size()}};
}
J clipInfo(const Clip& c,Id track){
    J j={{"id",uid(c.id)},{"track",uid(track)},{"name",c.name},{"type",c.midi?"midi":"audio"},
        {"start",c.start},{"duration",c.duration},{"end",c.end()},{"offset",c.offset},{"gain",c.gain},
        {"fade_in",c.fadeIn},{"fade_out",c.fadeOut},{"curve",optionAt(int(c.curve),curveNames)},
        {"speed",c.speed},{"reverse",c.reverse},{"mute",c.muted},{"scene",c.scene},{"session_only",c.sessionOnly}};
    j["curve_in"]=optionAt(int(c.edgeCurve(true)),curveNames);j["curve_out"]=optionAt(int(c.edgeCurve(false)),curveNames);
    j["bend_in"]=c.inShape.bend;j["bend_out"]=c.outShape.bend;
    if(c.inShape.partial())j["phase_in"]={c.inShape.from,c.inShape.to};
    if(c.outShape.partial())j["phase_out"]={c.outShape.from,c.outShape.to};
    j["follow"]=describeFollow(c.follow);
    j["envelopes"]=c.envelopes?c.envelopes->count():0;
    if(c.midi){j["notes"]=c.notes.size();j["controllers"]=c.controllers.size();}
    else{
        j["source"]=utf8(c.file.filename());j["online"]=bool(c.src);j["stream"]=c.stream;
        if(c.src){j["source_duration"]=c.src->duration();j["rate"]=c.src->rate;j["channels"]=c.src->channels;}
        j["warp"]=bool(c.warp);j["tuning"]=bool(c.tuning);
    }
    return j;
}
J slotInfo(const Slot& m){
    J v={{"id",uid(m.id)},{"kind",optionAt(int(m.type),effects)},{"name",m.name()},{"enabled",m.enabled},
        {"mix",m.mix},{"phase",m.phase},{"oversampling",m.oversampling},{"sidechain",uid(m.sidechain)},
        {"assisted",m.assisted},{"generator",m.generator()}};
    if(m.type==Fx::Plugin){
        v["online"]=!m.missing();v["vendor"]=m.info.vendor;v["format"]=m.info.label();
        if(m.plugin)v["parameters"]=m.plugin->parameterCount();
    }else v["parameters"]=device(m.type).args.size();
    if(m.type==Fx::Spectral)v["fft"]=m.resolution;
    if(m.parent){v["parent"]=uid(m.parent);v["branch"]=string(1,'A'+m.branch);}
    if(m.split){
        v["mode"]=optionAt(int(m.split->mode),modes);v["count"]=m.split->size();v["power"]=m.split->power;
        v["names"]=J::array();
        for(int i=0;i<m.split->size();++i)v["names"].push_back(m.split->name(i));
        if(m.split->mode>=SplitMode::Bands2)for(int i=0;i<m.split->size()-1;++i)v["cuts"].push_back(m.split->cuts[i]);
    }
    return v;
}
J Script::inspectDevices()const{
    const auto& j=request;
    auto view=word(j,"view");
    Page page(j);
    if(view=="devices"){
        auto& b=bus(j);
        int n=0;
        for(auto& m:b.fx){
            if(page.next()){auto v=slotInfo(m);v["index"]=n;page.values.push_back(std::move(v));}
            ++n;
        }
    }else if(view=="params"){
        Bus* target=nullptr;
        Slot* slot=nullptr;
        std::optional<Slot> defaults;
        if(j.contains("kind")){
            auto type=Fx(choice(j,"kind",effects));
            ensure(type!=Fx::Plugin,"Use an existing VST device ID");
            defaults.emplace(type);slot=&*defaults;
        }else{
            auto [b,m]=deviceById(j);target=&b;slot=&m;
        }
        auto& m=*slot;
        if(m.type==Fx::Plugin){
            ensure(!m.missing(),"This plug-in is offline");
            page.total=m.plugin->parameterCount();
            page.limit=std::min(page.limit,plug::pageSize);
            if(page.offset<page.total){
                auto data=m.plugin->parameters(page.offset);
                ensure(!data.empty(),"Plug-in did not return its parameter list");
                for(auto& a:data){
                    if(int(page.values.size())>=page.limit)break;
                    page.values.push_back({{"index",a.index},{"id",std::to_string(a.id)},{"name",a.name},
                        {"min",0},{"max",1},{"value",a.value},{"display",a.text},{"flags",a.flags},
                        {"automation",target->directLane(m.id,a.index)},{"mapped",bool(target->macros.find(m.id,a.index))}});
                }
            }
        }else{
            int i=0;
            for(auto& a:device(m.type).args){
                if(page.next()){
                    auto v=J{{"index",i},{"name",a.title.en},{"name_ru",a.title.ru},{"min",a.min},{"max",a.max},
                        {"step",a.step},{"default",a.initial},{"value",m.p[i]},{"display",a.value(m.p[i])},{"unit",optionAt(int(a.unit),units)}};
                    if(m.type==Fx::Eq)v["band"]=i/eqStride;
                    if(target){
                        v["automation"]=target->directLane(m.id,i);
                        if(auto* map=target->macros.find(m.id,i))v["macro"]=map->macro;
                    }
                    page.values.push_back(std::move(v));
                }
                ++i;
            }
        }
    }else if(view=="catalog"){
        for(int i=0;i<int(Fx::Plugin);++i)if(page.next()){
            auto& d=device(Fx(i));
            page.values.push_back({{"kind",optionAt(i,effects)},{"name",d.name.en},{"name_ru",d.name.ru},{"description",d.summary.en},{"parameters",d.args.size()}});
        }
    }else if(view=="plugins"){
        int index=0;
        for(auto& info:env.plugins){
            if(page.next())page.values.push_back({{"index",index},{"name",info.name},{"vendor",info.vendor},
                {"format",info.label()},{"instrument",info.instrument},{"bits",info.bits},{"uid",info.uid}});
            ++index;
        }
    }else if(view=="modulators"){
        auto& b=bus(j);int i=-1;
        for(auto& d:b.macros.modulators){
            ++i;if(!page.next())continue;
            auto info=describeMotion(d);info["position"]=i;page.values.push_back(std::move(info));
        }
    }else if(view=="macros"){
        auto& b=bus(j);
        for(int i=0;i<macroCount;++i)if(page.next()){
            auto& d=b.macros.dials[i];J mappings=J::array();
            for(auto& link:b.macros.mappings)if(link.macro==i)
                mappings.push_back({{"device",uid(link.slot)},{"param",link.arg},{"low",link.low},{"high",link.high},
                    {"curve",link.curve},{"start",link.start},{"end",link.end},{"active",link.on}});
            page.values.push_back({{"index",i},{"name",b.macros.name(i)},{"value",d.value},{"protect",d.protect},{"links",std::move(mappings)}});
        }
    }else if(view=="lanes"){
        auto& b=bus(j);
        for(auto& l:b.lanes)if(page.next())page.values.push_back({{"target",optionAt(int(l.target),laneNames)},
            {"device",uid(l.slot)},{"param",l.param},{"points",l.points.size()},{"enabled",l.enabled},{"midi_cc",l.midiCC}});
    }else{
        auto& b=bus(j);LaneRef ref(*this,b,j);
        auto* l=b.lane(ref.type,ref.slot,ref.param);
        ensure(l,"No matching automation lane");
        page.total=int(l->points.size());
        for(int i=page.offset;i<std::min(page.total,page.offset+page.limit);++i){
            auto& point=l->points[i];page.values.push_back({{"time",point.t},{"value",point.value},{"bend",point.bend},{"hold",point.hold}});
        }
    }
    return page.finish(view);
}
J Script::read()const{
    auto& j=request;
    auto view=word(j,"view",string("overview"));
    indexOf(view,viewNames);
    if(view=="patterns"||view=="pattern_rows"||view=="pattern_steps")return patternView();
    ensure(!j.contains("pattern")&&!j.contains("row"),"Use a pattern view");
    if(view=="session")return sessionView();
    if(view=="tempo")return tempoView();
    ensure(!j.contains("note")||view=="expression","Note ID only applies to expression");
    ensure(!j.contains("time")&&!j.contains("beat")&&!j.contains("bar"),"Position units are for the tempo view");
    if(view=="transforms"||view=="variations"||view=="album"||view=="scales")return arrangeView();
    if(view=="samples"||view=="layers"||view=="warp"||view=="tuning")return readAudio();
    if(view=="clip_envelopes")return clipCurves();
    if(view=="media")return mediaView();
    if(view=="overview")return {{"project",overview(p)}};
    Page page(j);
    if(view=="links"){
        for(auto& g:p.editGroups)if(page.next()){
            J peers=J::array();
            for(auto id:g.tracks)peers.push_back(uid(id));
            page.values.push_back({{"index",g.index},{"name",g.name},{"tracks",std::move(peers)},
                {"enabled",g.enabled},{"edges",g.edges},{"levels",g.levels},{"takes",g.takes}});
        }
    }else if(view=="takes"){
        auto& t=track(j,"bus");
        int pass=0;
        for(auto& c:t.takes){
            if(page.next()){auto v=clipInfo(c,t.id);v["pass"]=pass;page.values.push_back(std::move(v));}
            ++pass;
        }
    }else if(view=="returns"){
        for(int k=0;k<int(p.returns.size());++k)if(page.next()){
            auto item=busInfo(p.returns[k],"return");
            item["shortcut"]=fmt("return_%c",'a'+k);item["target"]=fmt("send_%c",'a'+k);
            page.values.push_back(std::move(item));
        }
    }else if(view=="sends"){
        auto add=[&](const Bus& b){
            for(int k=0;k<int(p.returns.size());++k)if(page.next()){
                auto& s=b.sends[k];
                auto target=sendTarget(k);
                auto* lane=b.lane(target);
                page.values.push_back({{"bus",uid(b.id)},{"source",b.name},{"destination",uid(p.returns[k].id)},{"name",p.returns[k].name},
                    {"target",fmt("send_%c",'a'+k)},{"amount",s.amount},{"pan",s.pan},{"mute",s.mute},{"pre",s.pre},
                    {"automated",lane&&lane->enabled&&!lane->points.empty()},{"modulated",b.macros.drives(int(target))}});
            }
        };
        if(j.contains("bus")){
            auto& b=bus(j);ensure(p.track(b.id)||p.group(b.id),"Only tracks and groups have sends");add(b);
        }else{for(auto& t:p.tracks)add(t);for(auto& g:p.groups)add(g);}
    }else if(view=="tracks"){
        int index=0;
        for(auto& t:p.tracks){
            if(page.next()){
                auto v=busInfo(t,"track");
                if(auto* group=p.linkFor(t.id))v["link"]=group->index;else v["link"]=nullptr;
                v.update(J{{"index",index},{"clips",t.clips.size()},{"takes",t.takes.size()},{"length",t.end()},
                    {"instrument",optionAt(int(t.instrument),instruments)},{"frozen",bool(t.frozen)},{"color",t.color}});
                page.values.push_back(std::move(v));
            }
            ++index;
        }
        for(auto& b:p.groups)if(page.next())page.values.push_back(busInfo(b,"group"));
        for(auto& b:p.returns)if(page.next())page.values.push_back(busInfo(b,"return"));
        if(page.next())page.values.push_back(busInfo(p.master,"master"));
    }else if(view=="clips"){
        auto selected=j.contains("bus")?track(j,"bus").id:Id{};
        for(auto& t:p.tracks)if(!selected||selected==t.id){
            int i=std::max(0,page.offset-page.total);
            int last=std::min(int(t.clips.size()),page.offset+page.limit-page.total);
            for(;i<last;++i){
                auto item=clipInfo(t.clips[i],t.id);
                if(auto link=patterns::linked(p,t.id,t.clips[i]))item["pattern"]=uid(link);
                page.values.push_back(std::move(item));
            }
            page.total+=int(t.clips.size());
        }
    }else if(view=="expression"){
        auto [t,c]=clip(j);ensure(c.midi,"Select a MIDI clip");
        auto noteId=id(j,"note");auto* note=static_cast<const Note*>(nullptr);
        for(auto& n:c.notes)if(n.id==noteId){note=&n;break;}
        ensure(note,"Note does not belong to this clip");
        int selected=j.contains("target")?choice(j,"target","pitch slide pressure"):-1;
        if(note->gesture)for(int k=0;k<mpe::Count;++k)if(selected<0||selected==k){
            const auto& line=note->gesture->lines[k];
            for(auto& pt:line)if(page.next())page.values.push_back({{"target",optionAt(k,"pitch slide pressure")},
                {"phase",pt.phase},{"beat",note->beat+note->length*pt.phase},{"value",pt.value},{"bend",pt.bend}});
        }
    }else if(view=="notes"||view=="cc"){
        auto [t,c]=clip(j);
        ensure(c.midi,"Select a MIDI clip");
        if(view=="notes"){
            page.total=int(c.notes.size());
            for(int i=page.offset;i<std::min(page.total,page.offset+page.limit);++i){
                auto& n=c.notes[i];page.values.push_back({{"id",uid(n.id)},{"beat",n.beat},{"length",n.length},
                    {"key",n.key},{"velocity",n.velocity},{"deviation",int(n.deviation)},{"release",int(n.release)},{"chance",n.chance},{"mute",n.muted},{"expression",bool(n.gesture)}});
            }
        }else for(auto& [key,pts]:c.controllers){
            int last=std::min(int(pts.size()),page.offset+page.limit-page.total);
            for(int i=std::max(0,page.offset-page.total);i<last;++i)
                page.values.push_back({{"controller",key},{"beat",pts[i].beat},{"value",pts[i].value}});
            page.total+=int(pts.size());
        }
    }else if(view=="markers"){
        for(auto& m:p.markers)if(page.next())page.values.push_back({{"index",page.total-1},{"time",m.time},{"title",m.title},{"artist",m.artist},{"isrc",m.isrc}});
    }else if(view=="scenes"){
        for(auto& scene:p.scenes)if(page.next()){
            J cells=J::array();int n=page.total-1;
            for(auto& t:p.tracks)if(auto* c=t.sceneAt(n))cells.push_back({{"track",uid(t.id)},{"clip",uid(c->id)}});
            page.values.push_back({{"index",n},{"name",scene.name},{"stop_empty",scene.stopEmpty},{"color",scene.color},{"follow",describeFollow(scene.follow)},{"clips",std::move(cells)}});
        }
    }else if(view=="versions"){
        for(auto& m:p.versions)if(page.next())page.values.push_back({{"index",page.total-1},{"name",m?m->name:""},{"devices",m?m->devices():0}});
    }else if(view=="references"){
        for(auto& r:p.references)if(page.next()){
            J data={{"index",page.total-1},{"name",utf8(r.file.filename())},{"active",p.referenceIndex==page.total-1},{"duration",r.length()},
                {"gain",r.gain},{"offset",r.offset},{"weight",r.weight},{"from",r.start},{"to",r.end},{"source_duration",r.src?r.src->duration():0}};
            if(r.analysis)data["levels"]=report(r.analysis->wet);
            page.values.push_back(std::move(data));
        }
    }else if(view=="formats"){
        for(auto& f:formats)if(page.next()){
            int i=page.total-1;
            bool album=std::find(albumFormats.begin(),albumFormats.end(),i)!=albumFormats.end();
            page.values.push_back({{"format",i},{"name",f.name},{"extension",f.suffix},{"fixed_rate",f.fixedRate},{"album",album}});
        }
    }else if(view=="files"){
        if(env.access<Access::Files)throw Fault("Exchange folder access is disabled","access");
        std::error_code ec;
        for(fs::directory_iterator it(exchange(),ec),end;it!=end&&!ec;it.increment(ec)){
            if(it->is_symlink(ec)||!it->is_regular_file(ec))continue;
            auto& file=it->path();
            if(supported(file)||ext(file)==".sfz"||ext(file)==".mid"||ext(file)==".midi"||ext(file)==".png"||ext(file)==".jpg"||ext(file)==".jpeg")
                if(page.next())page.values.push_back({{"file",utf8(file.filename())},{"bytes",it->file_size(ec)}});
            if(page.total>=10000)break;
        }
        ensure(!ec,"Cannot list exchange folder");
    }else if(view=="meters")reject("Live meters require a running studio");
    else return inspectDevices();
    return page.finish(view);
}
}
