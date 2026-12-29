#include "linked.hpp"
namespace ml::linked {
namespace {
[[noreturn]] void fail(const char* ru,const char* en){
    throw Error(tr(ru,en));
}
void check(const Track* t){
    if(!t)fail("Дорожка не найдена","Track not found");
    if(t->frozen)throw Error(string(tr("Разморозьте дорожку «","Unfreeze “"))+t->name+tr("» перед монтажом","” before editing"));
}
void checkLength(const Project& p,Id track,int n){
    for(auto id:tracks(p,track,Scope::Takes)){
        auto* t=p.track(id);check(t);
        if(int(t->takes.size())!=n)
            fail("Число дублей на связанных дорожках различается. Отключите связь дублей или выровняйте списки.",
                 "Linked tracks have different take counts. Disable linked takes or align the lists.");
    }
}
vector<Track*> takes(Project& p,Id track,int pass,bool requireSource=true){
    auto* t=p.track(track);check(t);
    if(pass<0||pass>=int(t->takes.size()))fail("Нет такого дубля","Take not found");
    checkLength(p,track,int(t->takes.size()));
    const auto& original=t->takes[pass];
    vector<Track*> batch;
    for(auto id:tracks(p,track,Scope::Takes)){
        auto* other=p.track(id);
        const auto& item=other->takes[pass];
        if(!matched(original,item,p.rate)||(requireSource&&!item.midi&&!item.src))
            fail("Нужны доступные дубли с одинаковыми границами на всех связанных дорожках.",
                 "All linked tracks must have available takes with matching boundaries.");
        batch.push_back(other);
    }
    return batch;
}
}
void release(Project& p,int index){
    std::erase_if(p.editGroups,[&](auto& g){return g.index==index;});
}
int assign(Project& p,EditGroup item){
    std::set<Id> unique;
    for(auto id:item.tracks){
        if(!p.track(id)||!unique.insert(id).second)fail("Проверьте выбор дорожек","Invalid or duplicate track");
    }
    if(item.tracks.size()<2)fail("Выберите хотя бы две дорожки","Select at least two tracks");
    if(item.index<0||item.index>maxTracks/2)fail("Недопустимый номер связи","Invalid edit group number");
    auto groups=p.editGroups;
    for(auto& g:groups)std::erase_if(g.tracks,[&](Id id){return item.contains(id);});
    std::erase_if(groups,[&](auto& g){return item.index==g.index||g.tracks.size()<2;});
    if(!item.index){
        item.index=1;
        while(std::any_of(groups.begin(),groups.end(),[&](auto& g){return g.index==item.index;}))++item.index;
    }
    auto index=item.index;
    if(item.name.empty())item.name=fmt(tr("Связка %02d","Edit group %02d"),index);
    groups.push_back(std::move(item));
    std::sort(groups.begin(),groups.end(),[](auto& a,auto& b){return a.index<b.index;});
    p.editGroups=std::move(groups);
    return index;
}
const EditGroup* group(const Project& p,Id id,Scope kind){
    auto* g=p.linkFor(id);
    if(!g||!g->enabled)return nullptr;
    if(kind==Scope::Edges&&!g->edges)return nullptr;
    if(kind==Scope::Levels&&!g->levels)return nullptr;
    if(kind==Scope::Takes&&!g->takes)return nullptr;
    return g;
}
vector<Id> tracks(const Project& p,Id id,Scope kind){
    if(auto* g=group(p,id,kind))return g->tracks;
    return {id};
}
bool matched(const Clip& a,const Clip& b,int rate){
    const auto delta=1.00001/std::max(1,rate);
    return a.midi==b.midi&&std::abs(a.start-b.start)<=delta&&std::abs(a.end()-b.end())<=delta;
}
const Clip& matching(const Track& t,const Clip& c,int rate){
    const Clip* found=nullptr;
    auto lo=std::lower_bound(t.clips.begin(),t.clips.end(),c.start-1.00001/rate,[](const Clip& c,double at){return c.start<at;});
    for(;lo!=t.clips.end()&&lo->start<=c.start+1.00001/rate;++lo){
        if(lo->sessionOnly||!matched(c,*lo,rate))continue;
        if(found)throw Error(t.name+tr(" · Несколько клипов с одинаковыми границами. Выделите время.",
                                       " · Ambiguous clips. Select a time range instead."));
        found=&*lo;
    }
    if(!found)throw Error(t.name+tr(" · Нет клипа с теми же границами. Выделите время или приостановите связь.",
                                    " · No clip with matching edges. Select a time range or pause linked editing."));
    return *found;
}
Edit expand(const Project& p,const Edit& input,Scope scope){
    auto out=input;
    if(input.range()||!input.clip||p.editGroups.empty())return out;
    for(const auto& t:p.tracks){
        const auto* g=group(p,t.id,scope);if(!g)continue;
        for(auto& c:t.clips){
            if(c.sessionOnly||!input.selected(c.id))continue;
            out.clips.insert(c.id);
            for(auto id:g->tracks)if(id!=t.id){
                auto* member=p.track(id);if(!member)continue;
                out.clips.insert(matching(*member,c,p.rate).id);
            }
        }
    }
    if(!out.clips.empty())out.clips.insert(input.clip);
    return out;
}
Family family(const Project& p,Id owner,const Clip& c,Scope kind){
    check(p.track(owner));
    Family result{{owner,c}};
    if(c.sessionOnly)return result;
    if(const auto* g=group(p,owner,kind)){
        for(auto id:g->tracks)if(id!=owner){
            auto* t=p.track(id);check(t);
            result.push_back({id,matching(*t,c,p.rate)});
        }
    }
    return result;
}
Scope scopeFor(Drag op){
    if(op==Drag::Gain)return Scope::Levels;
    if(op==Drag::BendIn||op==Drag::BendOut||op==Drag::FadeIn||op==Drag::FadeOut)return Scope::Edges;
    return Scope::Clips;
}
void adjust(Project& p,const Family& set,Drag op,double delta,bool finish){
    if(set.empty())return;
    const bool left=op==Drag::Left,right=op==Drag::Right;
    const bool first=op==Drag::FadeIn||op==Drag::BendIn;
    const double min=std::max(minSpan,1./p.rate);
    vector<Clip*> dest;
    // Intersect all available source handles before changing a single clip.
    double lo=-86400,hi=86400;
    for(auto& entry:set){
        auto* t=p.track(entry.track);check(t);
        auto& c=entry.original;
        auto* target=t->find(c.id);
        if(!target)fail("Клип был удалён","Clip was removed");
        dest.push_back(target);
        double head=86400,tail=86400;
        if((left||right||op==Drag::Slip)&&!c.midi){
            if(!c.src)fail("Укажите источник звука","Relink missing audio");
            head=c.offset/c.speed;
            tail=std::max(0.,(c.src->duration()-c.offset)/c.speed-c.duration);
            if(c.reverse)std::swap(head,tail);
        }
        if(left){lo=std::max({lo,-c.start,-head});hi=std::min(hi,c.duration-min);}
        else if(right){lo=std::max(lo,min-c.duration);hi=std::min({hi,tail,86400-c.end()});}
        else if(op==Drag::Slip){
            if(c.midi)fail("Нужен аудиоклип","Slip requires audio");
            lo=std::max(lo,-tail);hi=std::min(hi,head);
        }else if(op==Drag::Gain){
            lo=std::max(lo,-96.-c.gain);hi=std::min(hi,36.-c.gain);
        }
    }
    if(lo>hi)fail("Нет общего диапазона","No shared trim interval");
    delta=clamp(delta,lo,hi);
    for(size_t i=0;i<set.size();++i){
        auto& old=set[i].original;
        auto& c=*dest[i];
        if(left||right){
            double from=old.start+(left?delta:0),to=old.end()+(right?delta:0);
            if(old.midi){
                if(from>old.start||to<old.end()){c=old.section(from,to,p);c.id=old.id;}
                else{
                    c=old;c.start=from;c.duration=to-from;
                    c.trimEnvelopes(p.between(old.start,from),p.spanBeats(old.start,old.duration));
                    if(from!=old.start){
                        for(auto& note:c.notes.edit())note.beat+=p.between(from,old.start);
                        for(auto& [key,pts]:c.controllers)for(auto& pt:pts.edit())pt.beat+=p.between(from,old.start);
                    }
                }
            }else{
                c=old;c.start=from;c.duration=to-from;
                c.trimEnvelopes(p.between(old.start,from),p.spanBeats(old.start,old.duration));
                c.offset=old.offset+(old.reverse?old.end()-to:from-old.start)*old.speed;
                c.constrain();
            }
        }else if(op==Drag::Slip)c.offset=std::max(0.,old.offset+delta*old.speed*(old.reverse?1:-1));
        else if(op==Drag::Gain)c.gain=float(old.gain+delta);
        else if(op==Drag::BendIn||op==Drag::BendOut)
            (first?c.inShape:c.outShape).bend=float(clamp(delta,-.98,.98));
        else{
            (first?c.inShape:c.outShape).resetRange();
            (first?c.fadeIn:c.fadeOut)=float(clamp(delta,0.,c.duration));
        }
    }
    if(finish&&(left||right))for(auto& entry:set)p.track(entry.track)->sort();
}
void commitFade(Project& p,Id track,const Clip& original,const Clip& next,const fade::Options& opt,bool firstOnly){
    using Pair=std::pair<Track*,fade::Preview>;
    vector<Pair> ready;
    const auto set=firstOnly?Family{{track,original}}:family(p,track,original,Scope::Edges);
    for(const auto& item:set){
        auto* t=p.track(item.track);check(t);
        const auto& b=opt.mode==fade::Mode::Join&&t->id!=track?matching(*t,next,p.rate):next;
        const auto& a=item.original;
        auto pair=fade::prepare(a,b,opt,p,p.rate);
        if(!pair.valid||(!ready.empty()&&(std::abs(ready[0].second.from-pair.from)>1.01/p.rate||
            std::abs(ready[0].second.to-pair.to)>1.01/p.rate)))
            throw Error(t->name+tr(" · Не хватает материала для общего перехода"," · Insufficient material for the shared crossfade"));
        ready.emplace_back(t,std::move(pair));
    }
    for(auto& [t,item]:ready)fade::commit(*t,item,opt.mode);
}
void storeTake(Project& p,Id track,Id clip){
    auto* t=p.track(track);check(t);
    auto* c=t->find(clip);
    if(!c||c->sessionOnly)fail("Выберите клип на шкале времени","Select an arrangement clip");
    checkLength(p,track,int(t->takes.size()));
    if(t->takes.size()>=takeLimit)fail("Достигнут предел дублей","Take limit reached");
    const auto batch=family(p,t->id,*c,Scope::Takes);
    for(auto& item:batch)addTake(*p.track(item.track),item.original);
}
void discardTake(Project& p,Id track,int pass){
    for(auto* t:takes(p,track,pass,false))t->takes.erase(t->takes.begin()+pass);
}
Id promote(Project& p,Id track,int pass,double from,double to,double overlap){
    auto batch=takes(p,track,pass);
    for(auto* t:batch){
        auto& take=t->takes[pass];
        from=std::max(from,take.start);to=std::min(to,take.end());
    }
    if(to-from<=minSpan)fail("Выберите фрагмент дубля","Select a take region");
    Id selected{};
    // Only the arrangement changes here. Keep the Source and the take lists alive.
    vector<vector<Clip>> out;
    for(auto* t:batch){
        Track working;working.clips=t->clips;
        auto result=promoteTake(working,t->takes[pass],from,to,p,overlap);
        if(!result)fail("Не удалось собрать общий фрагмент","Could not assemble the linked section");
        out.emplace_back(std::move(working.clips));
        if(t->id==track)selected=result;
    }
    for(size_t i=0;i<batch.size();++i)batch[i]->clips=std::move(out[i]);
    return selected;
}
void audition(Project& p,Id id,int pass,bool mix){
    const auto members=tracks(p,id,Scope::Takes);
    if(pass>=0)for(auto* leader:takes(p,id,pass)){
        leader->clips={leader->takes[pass]};
        leader->clips[0].muted=leader->clips[0].sessionOnly=false;
    }
    if(!mix)std::erase_if(p.tracks,[&](auto& t){return std::find(members.begin(),members.end(),t.id)==members.end();});
    for(auto member:members)if(auto* track=p.track(member))track->solo=track->mute=false;
}
}
