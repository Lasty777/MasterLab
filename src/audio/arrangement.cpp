#include "arrangement.hpp"
#include "linked.hpp"
namespace ml {
int rowOf(const Project& p,Id id){
    auto* t=p.track(id);
    return t?int(t-p.tracks.data()):-1;
}
TrackRange rowsFor(const Project& p,const Edit& e){
    int n=int(p.tracks.size());
    if(n==0)return {};
    if(e.range()&&e.allRows)return {0,n-1};
    int a=rowOf(p,e.track);
    if(a<0)return {};
    int b=e.range()?rowOf(p,e.through):-1;
    if(b<0)b=a;
    if(a>b)std::swap(a,b);
    if(!e.multi()&&p.editGroups.empty())return {a,b};
    std::bitset<maxTracks> chosen;
    for(int i=a;i<=b;++i)chosen.set(i);
    if(e.range()){
        for(int i=a;i<=b;++i)if(auto* link=linked::group(p,p.tracks[i].id))
            for(auto id:link->tracks)if(int row=rowOf(p,id);row>=0)chosen.set(row);
    }else if(e.multi()){
        for(int i=0;i<n;++i)for(auto& c:p.tracks[i].clips)if(e.selected(c.id)){chosen.set(i);break;}
    }
    TrackRange selection{a,b};
    for(int i=0;i<n;++i)if(chosen[i]){
        selection.first=std::min(selection.first,i);selection.last=std::max(selection.last,i);
    }
    for(int i=selection.first;i<=selection.last;++i)if(!chosen[i])selection.omitted.set(i);
    return selection;
}
namespace {
void requireEditable(const Project& p,TrackRange rows){
    if(rows.first<0||rows.last>=int(maxTracks))throw Error(tr("Недостаточно дорожек","Track limit reached"));
    for(int i=rows.first;i<=rows.last&&i<int(p.tracks.size());++i)if(rows.contains(i)&&p.tracks[i].frozen)
        throw Error(tr("Сначала разморозьте выбранные дорожки","Unfreeze selected tracks first"));
}
void appendSpan(vector<LanePart>& into,const Bus& bus,int row,double a,double b){
    for(auto& source:bus.lanes){
        if(source.points.empty())continue;
        Lane piece=source;
        piece.keep(a,b);
        into.push_back({row,bus.id,std::move(piece)});
    }
}
void putLane(Bus& b,const LanePart& part,double at,double duration){
    const auto& src=part.lane;
    // Device-specific lanes follow their persistent slot. Never overwrite an
    // unrelated device just because two racks have a control of the same name.
    if(src.slot&&(!findSlot(b.fx,src.slot)||part.track!=b.id))return;
    auto* dest=b.lane(src.target,src.slot,src.param);
    if(!dest){
        auto lane=src;lane.points.clear();lane.midiCC=-1;lane.midiChannel=0;
        b.lanes.push_back(std::move(lane));dest=&b.lanes.back();
    }
    dest->paste(at,duration,src.points);
}
void renew(Clip& clip){
    clip.id=newId();
    for(auto& n:clip.notes.edit())n.id=newId();
}
}
ArrangementCopy selectedMaterial(const Project& p,const Edit& selection,bool session){
    auto edit=session?selection:linked::expand(p,selection);
    ArrangementCopy copy;copy.timing=p;
    auto rows=rowsFor(p,edit);
    if(!rows.count())return copy;
    copy.first=rows.first;copy.rows=rows.span();
    if(linked::group(p,edit.track)&&!session&&!edit.allRows){
        copy.anchor=rowOf(p,edit.track)-rows.first;copy.anchoredTrack=edit.track;
    }
    if(edit.range()&&!session){
        copy.length=edit.b-edit.a;copy.origin=edit.a;
        for(int i=rows.first;i<=rows.last;++i){
            if(!rows.contains(i))continue;
            const auto& t=p.tracks[i];
            auto material=t.portion(edit.a,edit.b,p);
            for(auto& clip:material)copy.clips.push_back({i-rows.first,std::move(clip)});
            appendSpan(copy.lanes,t,i-rows.first,edit.a,edit.b);
        }
    }else{
        double lo=1e20,hi=0;
        for(int i=rows.first;i<=rows.last;++i){
            for(auto& clip:p.tracks[i].clips)if(edit.selected(clip.id)){
                lo=std::min(lo,clip.start);hi=std::max(hi,clip.end());
                copy.clips.push_back({i-rows.first,clip});
            }
        }
        if(!copy.clips.empty()){
            copy.origin=lo;copy.length=hi-lo;
            for(auto& entry:copy.clips)entry.clip.moveTo(entry.clip.start-lo,p);
        }
    }
    return copy;
}
void pasteMaterial(Project& p,Edit& edit,const ArrangementCopy& data,double at,int first,bool session){
    if(data.empty())return;
    first=std::max(0,first);
    TrackRange target{first,first+data.rows-1};
    if(target.last>=maxTracks)throw Error(tr("Недостаточно дорожек","Track limit reached"));
    for(int i=target.first;i<=target.last;++i)target.omitted.set(i);
    for(auto& c:data.clips)target.omitted.reset(first+c.row);
    for(auto& l:data.lanes)target.omitted.reset(first+l.row);
    requireEditable(p,target);
    if(session){
        vector<int> free(data.rows,64);
        for(int i=0;i<data.rows&&first+i<int(p.tracks.size());++i)
            for(auto& c:p.tracks[first+i].clips)if(c.scene>=0)--free[i];
        for(auto& item:data.clips)if(--free[item.row]<0)throw Error(tr("Недостаточно ячеек сцен","Not enough free scene slots"));
    }
    while(int(p.tracks.size())<first+data.rows)p.addTrack({});
    edit.clear();edit.track=p.tracks[first].id;edit.clip=0;
    for(const auto& item:data.clips){
        auto& t=p.tracks[first+item.row];
        auto copy=item.clip;renew(copy);
        if(copy.midi){
            auto beats=data.timing.spanBeats(copy.start,copy.duration);
            copy.duration=p.spanTime(copy.start+at,beats);
        }
        copy.start+=at;copy.scene=t.freeScene();copy.sessionOnly=session;
        if(!edit.clip){edit.track=t.id;edit.clip=copy.id;}
        edit.clips.insert(copy.id);
        t.clips.push_back(std::move(copy));
    }
    if(!session)for(auto& part:data.lanes)putLane(p.tracks[first+part.row],part,at,data.length);
    for(int i=0;i<data.rows;++i)if(target.contains(first+i))p.tracks[first+i].sort();
    if(edit.clips.size()<2)edit.clips.clear();
    edit.cursor=at+data.length;
}
void removeMaterial(Project& p,Edit& input,bool ripple){
    auto edit=linked::expand(p,input);
    auto rows=rowsFor(p,edit);
    if(rows.count()<=0)return;
    requireEditable(p,rows);
    if(edit.range()){
        for(int i=rows.first;i<=rows.last;++i)if(rows.contains(i))p.tracks[i].remove(edit.a,edit.b,p,ripple);
        edit.cursor=edit.a;
    }else{
        // Compute every interval before touching the timeline. If one mic has an
        // overlapping unselected clip, use the same intact gap on the whole group.
        using Gap=std::pair<double,double>;
        std::array<int,maxTracks> plan{};
        std::array<vector<Gap>,maxTracks> collapse;
        std::bitset<maxTracks> visited;
        if(ripple)for(int i=rows.first;i<=rows.last;++i){
            if(!rows.contains(i)||visited.test(i))continue;
            vector<Gap> selected,occupied;
            auto* g=linked::group(p,p.tracks[i].id);
            for(int j=i;j<=rows.last;++j){
                if(!rows.contains(j)||(j!=i&&(!g||!g->contains(p.tracks[j].id))))continue;
                visited.set(j);plan[j]=i;
                for(auto& c:p.tracks[j].clips)if(!c.sessionOnly)
                    (edit.selected(c.id)?selected:occupied).emplace_back(c.start,c.end());
            }
            std::sort(selected.begin(),selected.end());
            std::sort(occupied.begin(),occupied.end());
            auto& gaps=collapse[i];
            for(auto gap:selected){
                if(!gaps.empty()&&gap.first<=gaps.back().second)gaps.back().second=std::max(gap.second,gaps.back().second);
                else gaps.push_back(gap);
            }
            auto at=occupied.begin();
            std::erase_if(gaps,[&](auto gap){
                while(at!=occupied.end()&&at->second<=gap.first)++at;
                return at!=occupied.end()&&at->first<gap.second;
            });
        }
        for(int i=rows.first;i<=rows.last;++i){
            if(!rows.contains(i))continue;
            auto& t=p.tracks[i];
            std::erase_if(t.clips,[&](auto& c){return edit.selected(c.id);});
            if(!ripple)continue;
            const auto& gaps=collapse[plan[i]];
            for(auto it=gaps.rbegin();it!=gaps.rend();++it)t.remove(it->first,it->second,p,true);
        }
    }
    edit.clip=0;edit.clear();input=std::move(edit);
}
void editTime(Project& p,Edit& e,TimeEdit op,const ArrangementCopy* clipboard){
    const bool paste=op==TimeEdit::Paste,repeat=op==TimeEdit::Repeat,remove=op==TimeEdit::Erase;
    if(paste?(!clipboard||clipboard->empty()):!e.range())return;
    int first=paste?std::max(0,rowOf(p,e.track)):0;
    if(paste&&first+clipboard->rows>int(maxTracks))throw Error(tr("Недостаточно дорожек","Track limit reached"));
    requireEditable(p,{0,int(p.tracks.size())-1});
    double a=paste?e.cursor:repeat?e.b:e.a,duration=paste?clipboard->length:e.b-e.a;
    if(duration<=0)return;
    ArrangementCopy data;
    vector<LanePart> aux;
    vector<Marker> markers;
    if(repeat){
        auto full=e;full.allRows=true;full.clips.clear();
        data=selectedMaterial(p,full);
        for(auto marker:p.markers)if(marker.time>=e.a&&marker.time<e.b){
            marker.time+=duration;markers.push_back(marker);
        }
    }
    auto auxBus=[&](Bus& bus){
        if(repeat)appendSpan(aux,bus,0,e.a,e.b);
        for(auto& l:bus.lanes)if(remove)l.trim(a,a+duration,true);else l.insert(a,duration);
    };
    auxBus(p.master);
    for(auto& b:p.returns)auxBus(b);
    for(auto& b:p.groups)auxBus(b);
    for(auto& t:p.tracks){
        if(remove)t.remove(a,a+duration,p,true);
        else t.insert(a,duration,p);
    }
    auto map=[=](double time){
        if(time<a)return time;
        return remove?std::max(a,time-duration):time+duration;
    };
    if(remove)std::erase_if(p.markers,[&](const auto& m){return m.time>=a&&m.time<a+duration;});
    for(auto& m:p.markers)m.time=map(m.time);
    p.markers.insert(p.markers.end(),markers.begin(),markers.end());
    std::stable_sort(p.markers.begin(),p.markers.end(),[](auto& x,auto& y){return x.time<y.time;});
    if(p.loopEnd>p.loopStart){
        p.loopStart=map(p.loopStart);
        if(remove||p.loopEnd>a)p.loopEnd=map(p.loopEnd);
        if(p.loopEnd<=p.loopStart)p.loop=false;
    }
    if(repeat||paste)pasteMaterial(p,e,repeat?data:*clipboard,a,first);
    if(repeat)for(auto& part:aux)if(auto* b=p.bus(part.track))putLane(*b,part,a,duration);
    e.clip=0;e.clear();e.cursor=a;
    if(!remove){e.a=a;e.b=a+duration;e.allRows=true;}
}
vector<MovedClip> beginMove(Project& p,Edit& e,bool duplicate){
    vector<MovedClip> result;
    auto expanded=linked::expand(p,e);
    auto span=rowsFor(p,expanded);
    requireEditable(p,span);
    e=std::move(expanded);
    Id current=0;std::set<Id> ids;
    for(int i=span.first;i<=span.last;++i){
        if(!span.contains(i))continue;
        auto& t=p.tracks[i];
        const size_t count=t.clips.size();
        for(size_t j=0;j<count;++j){
            if(!e.selected(t.clips[j].id)||t.clips[j].sessionOnly)continue;
            bool main=t.clips[j].id==e.clip;
            if(duplicate){
                auto copy=t.clips[j];renew(copy);copy.scene=t.freeScene();
                t.clips.push_back(std::move(copy));
            }
            auto& moved=duplicate?t.clips.back():t.clips[j];
            if(main)current=moved.id;
            result.push_back({i,moved.id,moved.start});ids.insert(moved.id);
        }
    }
    if(current)e.clip=current;
    if(ids.size()>1)e.clips=std::move(ids);else e.clips.clear();
    return result;
}
void moveGroup(Project& p,Edit& e,const vector<MovedClip>& moving,double shift,int rows,bool drop){
    if(moving.empty())return;
    for(auto& m:moving){
        shift=std::max(-m.start,shift);
        if(rows&&linked::group(p,p.tracks[m.row].id))rows=0;
        if(m.row+rows<0||m.row+rows>=int(p.tracks.size())||p.tracks[m.row+rows].frozen)rows=0;
    }
    for(auto& m:moving)if(auto* c=p.tracks[m.row].find(m.clip))c->moveTo(m.start+shift,p);
    if(!drop)return;
    std::set<int> changed;
    vector<PlacedClip> moved;
    for(auto& m:moving){
        changed.insert(m.row);
        if(!rows)continue;
        auto& t=p.tracks[m.row];
        if(auto* clip=t.find(m.clip)){
            moved.push_back({m.row+rows,std::move(*clip)});
            std::erase_if(t.clips,[&](auto& c){return c.id==m.clip;});
        }
    }
    for(auto& entry:moved){
        auto& t=p.tracks[entry.row];changed.insert(entry.row);
        if(entry.clip.id==e.clip)e.track=t.id;
        if(t.sceneAt(entry.clip.scene))entry.clip.scene=t.freeScene();
        t.clips.push_back(std::move(entry.clip));
    }
    for(auto i:changed)p.tracks[i].sort();
}
void consolidate(Project& p,Edit& e,const Paths& paths,const Progress& cb){
    e=linked::expand(p,e);
    auto rows=rowsFor(p,e);requireEditable(p,rows);
    auto material=selectedMaterial(p,e);
    if(material.clips.empty()||material.length<minSpan)throw Error(tr("Выберите фрагменты на шкале времени","Select material in the arrangement"));
    struct Result {int index;Clip clip;};
    vector<Result> results;
    const int64_t total=frames(material.length,p.rate);
    if(total<1)return;
    for(int i=0;i<material.rows;++i){
        auto& orig=p.tracks[material.first+i];
        Project clean;clean.rate=p.rate;static_cast<Timebase&>(clean)=p;
        clean.master.fx.clear();auto& input=clean.addTrack(orig.name);
        auto notes=Clip::pattern(material.origin,p.spanBeats(material.origin,material.length),p);
        bool hasMidi=false,any=false;
        for(auto& placed:material.clips)if(placed.row==i){
            auto& c=placed.clip;
            if(c.sessionOnly)throw Error(tr("Сначала перенесите клипы из сцен в аранжировку","Move Session clips into the arrangement first"));
            if(c.muted)continue;
            if(c.midi){
                hasMidi=true;
                for(auto& raw:c.notes){
                    auto n=c.envelopes?clipNote(c,raw,p.spanBeats(c.start,c.duration)):raw;
                    n.beat+=p.spanBeats(material.origin,c.start);
                    n.velocity=clamp(int(std::lround(n.velocity*toGain(c.gain))),1,127);
                    n.id=newId();notes.notes.push_back(n);
                }
                for(auto& [control,points]:c.controllers)for(auto pt:points)
                    setController(notes.controllers,control,pt.beat+p.spanBeats(material.origin,c.start),pt.value,1e-8);
            }else{
                if(!c.src)throw Error(tr("Найдите отсутствующие файлы до объединения","Locate missing media before consolidating"));
                any=true;
            }
        }
        if(hasMidi){
            auto& events=notes.notes.edit();
            std::stable_sort(events.begin(),events.end(),[](auto& a,auto& b){return a.beat<b.beat;});
            notes.name=orig.name+" · MIDI";results.push_back({i,std::move(notes)});
        }
        if(any){
            // Flatten only the clip layer. Processing the channel or master
            // here would apply them a second time during playback.
            // Render at absolute project positions from the unsplit events,
            // keeping partial fades and the resampler's original phase.
            const auto first=frames(material.origin,p.rate);
            for(auto& c:orig.clips)if(!c.midi&&!c.sessionOnly&&!c.muted&&
                (e.range()?c.end()>e.a&&c.start<e.b:e.selected(c.id)))input.clips.push_back(c);
            auto file=availableName(paths.data/"Processed",orig.name+" - "+tr("Склейка","Consolidated"),".wav");
            MixGraph g(clean,{},true);AudioBlock block;
            Writer writer(file,{Format::Float32,p.rate,false},uint64_t(total));
            int64_t last=-10000;
            for(int64_t at=0;at<total;){
                int n=int(std::min<int64_t>(blockMax,total-at));
                g.render(first+at,n,block);
                writer.write({block.master.data(),size_t(n)});at+=n;
                if(at-last>=8192){
                    progress(cb,float(i+.8*at/total)/material.rows);
                    last=at;
                }
            }
            writer.finish();
            auto src=Source::read(file,paths.cache,[&](float v){progress(cb,(i+.8f+.2f*v)/material.rows);});
            results.push_back({i,Clip::audio(src,material.origin)});
        }
        progress(cb,float(i+1)/material.rows);
    }
    if(results.empty())throw Error(tr("Нет активных клипов","No active clips"));
    vector<bool> touched(material.rows);
    for(auto& part:results)touched[part.index]=true;
    for(int i=0;i<material.rows;++i)if(touched[i]){
        auto& t=p.tracks[material.first+i];
        if(e.range())t.remove(e.a,e.b,p,false,false);
        else std::erase_if(t.clips,[&](auto& c){return e.selected(c.id);});
    }
    e.clear();e.clip=0;e.cursor=material.origin;
    for(auto& part:results){
        auto& t=p.tracks[material.first+part.index];
        auto& c=part.clip;
        c.scene=t.freeScene();
        if(!e.clip){e.clip=c.id;e.track=t.id;}
        e.clips.insert(c.id);
        t.clips.push_back(std::move(c));t.sort();
    }
    if(!e.multi())e.clips.clear();
}
}
