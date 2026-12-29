#include "model.hpp"
#include "audio/expression.hpp"

namespace ml {
const char* crossName(CrossLaw law){
    constexpr Text titles[]={
        {"Равная мощность","Equal power"},{"Линейная","Linear"},{"Полный центр","Full centre"},
        {"Плавная S","Smooth S"},{"Перекрытие","Overlap"},{"Мягкий спад","Gentle dip"},{"Резкая смена","Quick cut"}
    };
    static_assert(int(std::size(titles))==int(CrossLaw::Count));
    return titles[clamp(int(law),0,int(CrossLaw::Count)-1)].get();
}
float crossGain(int group,float position,CrossLaw law){
    if(!group)return 1;
    float t=.5f+.5f*(group>0?position:-position);
    if(t<=0)return 0;
    if(t>=1)return 1;
    switch(law){
    case CrossLaw::Power:return std::sin(t*float(.5*pi));
    case CrossLaw::Linear:return t;
    case CrossLaw::Full:return std::min(t*2,1.f);
    case CrossLaw::Soft:return std::sin(t*t*(3-2*t)*float(.5*pi));
    case CrossLaw::Overlap:return t<.24f?std::sin(t*float(.5*pi/.24)):1.f;
    case CrossLaw::Dip:return t*std::sqrt(t);
    case CrossLaw::Cut:return std::min(t*50,1.f);
    default:return 1;
    }
}
const char* fadeName(Curve law){
    constexpr Text titles[]={{"Линейная","Linear"},{"Квадратичная","Quadratic"},{"Плавная S","Smooth S"},
        {"Равная мощность","Equal power"},{"S по мощности","Equal power S"},{"Корень","Square root"}};
    static_assert(int(std::size(titles))==fadeCurves);
    return titles[clamp(int(law),0,fadeCurves-1)].get();
}
float fadeLevel(Curve law,float x,float bend){
    if(x<=0)return 0;
    if(x>=1)return 1;
    if(bend!=0)x=x*(1+bend)/(1+bend*(2*x-1));
    float smooth=x*x*(3-2*x);
    switch(law){
        case Curve::Power:return x*x;
        case Curve::Smooth:return smooth;
        case Curve::EqualPower:return std::sin(x*float(pi*.5));
        case Curve::EqualSmooth:return std::sin(smooth*float(pi*.5));
        case Curve::Root:return std::sqrt(x);
        default:return x;
    }
}
void Clip::fade(bool start,float seconds,Curve law,float bend){
    const float length=clamp(finite(seconds),0.f,float(duration));
    if(start)fadeIn=length;
    else fadeOut=length;
    FadeShape& shape=start?inShape:outShape;
    shape.law=law;
    shape.bend=clamp(finite(bend),-.98f,.98f);
    shape.resetRange();
}
float Clip::envelope(double t)const {
    auto level=[&](bool start,double time,float length,const FadeShape& shape){
        if(length<=0||time>length)return 1.f;
        auto phase=std::lerp(shape.from,shape.to,clamp(time/length,0.,1.));
        return fadeLevel(edgeCurve(start),float(phase),shape.bend);
    };
    return std::min(level(true,t,fadeIn,inShape),level(false,duration-t,fadeOut,outShape));
}
double Clip::sourceAt(double t)const{
    return offset+speed*(reverse?duration-t:t)-(reverse&&src?1./src->rate:0.);
}
void Clip::moveTo(double at,const Timebase& clock){
    at=std::max(0.,at);
    if(midi&&clock.tempoMap&&at!=start)duration=clock.spanTime(at,clock.spanBeats(start,duration));
    start=at;
}
Clip Clip::section(double a,double b,const Timebase& clock)const {
    Clip c=*this;
    a=clamp(a,start,end());b=clamp(b,a,end());
    c.id=newId();c.start=a;c.duration=b-a;
    if(envelopes&&(a>start+1.e-9||b<end()-1.e-9))c.trimEnvelopes(clock.between(start,a),clock.spanBeats(start,duration));
    if(midi){
        double first=clock.between(start,a),last=clock.between(start,b);
        c.notes.clear();c.controllers.clear();
        for(const auto& [id,points]:controllers){
            auto begin=std::lower_bound(points.begin(),points.end(),first,[](auto x,double t){return x.beat<t;});
            if(begin!=points.begin()&&(begin==points.end()||begin->beat>first+.000001))
                c.controllers[id].push_back({0,(begin-1)->value});
            for(auto it=begin;it!=points.end()&&it->beat<last;++it)
                c.controllers[id].push_back({it->beat-first,it->value});
        }
        for(auto note:notes){
            double lo=std::max(note.beat,first),hi=std::min(note.beat+note.length,last);
            if(hi-lo<.0001)continue;
            if(note.gesture)mpe::crop(note,(lo-note.beat)/note.length,(hi-note.beat)/note.length);
            note.id=newId();note.beat=lo-first;note.length=hi-lo;c.notes.push_back(note);
        }
    }else c.offset+=speed*(reverse?end()-b:a-start);
    // A cut inside a curved ramp must retain its old phase on both halves.
    auto sliceFade=[&](float& length,FadeShape& shape,double removed){
        if(length<=0)return;
        removed=std::max(0.,removed);
        double kept=std::min(c.duration,length-removed);
        if(kept<=1.e-10){length=0;shape.resetRange();return;}
        if(removed==0&&kept>=length)return;
        double first=shape.from,last=shape.to;
        shape.from=std::lerp(first,last,removed/length);
        shape.to=std::lerp(first,last,std::min(1.,(removed+kept)/length));
        length=float(kept);
    };
    sliceFade(c.fadeIn,c.inShape,a-start);
    sliceFade(c.fadeOut,c.outShape,end()-b);
    c.constrain();
    return c;
}
void Clip::constrain(){
    start=std::max(0.,finite(start));speed=clamp(finite(speed),.0625,16.);
    offset=std::max(0.,finite(offset));duration=std::max(0.,finite(duration));
    if(src&&!midi){
        offset=std::min(offset,src->duration());
        duration=std::min(duration,(src->duration()-offset)/speed);
    }
    gain=clamp(finite(gain),-96.f,36.f);
    fadeIn=clamp(finite(fadeIn),0.f,float(duration));fadeOut=clamp(finite(fadeOut),0.f,float(duration));
}
Clip Clip::audio(shared_ptr<Source> s,double start) {
    Clip c;c.start=start;c.src=std::move(s);c.file=c.src->file;
    c.name=utf8(c.file.stem());c.duration=c.src->duration();return c;
}
Clip Clip::pattern(double start,double beats,const Timebase& clock) {
    Clip c;c.midi=true;c.start=start;c.duration=clock.spanTime(start,beats);c.name=tr("Партия MIDI","MIDI clip");return c;
}
Lane* Bus::lane(Target target,Id slot,int arg,bool create){
    for(auto& l:lanes)if(l.target==target&&l.slot==slot&&l.param==arg)return &l;
    if(!create)return nullptr;
    auto& l=lanes.emplace_back();l.target=target;l.slot=slot;l.param=arg;return &l;
}
const Lane* Bus::lane(Target t,Id s,int i)const{return const_cast<Bus*>(this)->lane(t,s,i,false);}
double Track::end()const{
    double result=0;
    for(const auto& c:clips)if(!c.sessionOnly)result=std::max(c.end(),result);
    if(frozen)result=std::max(result,frozen->duration());
    return result;
}
Clip* Track::find(Id id){
    for(auto& c:clips)if(c.id==id)return &c;
    return nullptr;
}
const Clip* Track::find(Id id)const{return const_cast<Track*>(this)->find(id);}
void Track::sort(){
    std::stable_sort(clips.begin(),clips.end(),[](auto& a,auto& b){return a.start<b.start;});
}
int Track::freeScene()const{
    std::array<bool,64> used{};
    for(auto& c:clips)if(c.scene>=0&&c.scene<int(used.size()))used[c.scene]=true;
    for(int i=0;i<int(used.size());++i)if(!used[i])return i;
    return -1;
}
Clip* Track::sceneAt(int n){
    if(n>=0)for(auto& c:clips)if(c.scene==n)return &c;
    return nullptr;
}
const Clip* Track::sceneAt(int n)const{return const_cast<Track*>(this)->sceneAt(n);}
void putOnScene(Track& track,Clip& clip,int n) {
    if(n<0||n>=64||clip.scene==n)return;
    if(auto* other=track.sceneAt(n)){
        int scene=clip.scene>=0?clip.scene:track.freeScene();
        if(scene<0&&other->sessionOnly)throw Error(tr("Сначала освободите ячейку сцены","Free a scene slot first"));
        other->scene=scene;
    }
    clip.scene=n;
}
void Track::split(Id id,double t,const Timebase& bpm){
    auto* c=find(id);
    if(!c||t<=c->start+minSpan||t>=c->end()-minSpan)return;
    auto left=c->section(c->start,t,bpm),right=c->section(t,c->end(),bpm);
    left.id=id;right.scene=freeScene();*c=std::move(left);
    clips.push_back(std::move(right));sort();
}
vector<Clip> Track::portion(double from,double to,const Timebase& bpm)const {
    vector<Clip> out;
    for(const auto& c:clips){
        if(c.sessionOnly||c.end()<=from||c.start>=to)continue;
        auto segment=c.section(from,to,bpm);
        if(segment.duration>minSpan){segment.moveTo(segment.start-from,bpm);segment.scene=-1;out.push_back(std::move(segment));}
    }
    return out;
}
void Track::remove(double from,double to,const Timebase& bpm,bool ripple,bool trimAutomation) {
    if(to<=from)return;
    vector<Clip> result;
    for(auto& c:clips){
        if(c.sessionOnly||c.end()<=from)result.push_back(c);
        else if(c.start>=to){
            result.push_back(c);
            if(ripple)result.back().moveTo(result.back().start-(to-from),bpm);
        }else{
            bool left=c.start<from-minSpan;
            if(left){
                result.push_back(c.section(c.start,from,bpm));
                result.back().id=c.id;
            }
            if(c.end()>to+minSpan){
                auto r=c.section(to,c.end(),bpm);
                if(ripple)r.moveTo(from,bpm);
                if(left)r.scene=-1;else r.id=c.id;
                result.push_back(std::move(r));
            }
        }
    }
    if(ripple&&!takes.empty()){
        Track stack;stack.clips=std::move(takes);stack.remove(from,to,bpm,true,false);
        takes=std::move(stack.clips);
    }
    if(trimAutomation)for(auto& l:lanes)l.trim(from,to,ripple);
    clips=std::move(result);sort();
}
void Track::insert(double where,double width,const Timebase& bpm){
    if(width<=0)return;
    vector<Id> crossings;
    for(auto& c:clips)if(!c.sessionOnly&&where>c.start+minSpan&&where<c.end()-minSpan)crossings.push_back(c.id);
    for(auto id:crossings)split(id,where,bpm);
    for(auto& c:clips)if(!c.sessionOnly&&c.start>=where-1.e-8)c.moveTo(c.start+width,bpm);
    for(auto& l:lanes)l.insert(where,width);
    if(!takes.empty()){
        Track stack;stack.clips=std::move(takes);stack.insert(where,width,bpm);
        takes=std::move(stack.clips);
        for(auto& c:takes)c.scene=-1;
    }
}
Project::Project(){
    title=tr("Новый проект","Untitled");
    master.name="Master";master.fx=masterPreset(0);
    returns[0].name="A · Room";returns[0].fx={Fx::Room};returns[0].fx[0].mix=1;
    returns[1].name="B · Delay";returns[1].fx={Fx::Delay};returns[1].fx[0].mix=1;
}
double Project::duration()const{
    double t=0;
    for(auto& tr:tracks){
        double end=tr.end();
        if(end>0)t=std::max(t,end+std::max(0.,tr.trackDelay)*.001);
    }
    return t;
}
Track* Project::track(Id id){
    for(auto& t:tracks)if(t.id==id)return &t;
    return nullptr;
}
const Track* Project::track(Id id)const{return const_cast<Project*>(this)->track(id);}
std::pair<Track*,Clip*> Project::find(Id id){
    for(auto& t:tracks)if(auto* c=t.find(id))return {&t,c};
    return {};
}
Bus* Project::bus(Id id) {
    if(master.id==id||!id)return &master;
    for(auto& r:returns)if(r.id==id)return &r;
    if(auto* g=group(id))return g;
    return track(id);
}
const Bus* Project::bus(Id id)const{return const_cast<Project*>(this)->bus(id);}
Track& Project::addTrack(string n){
    if(tracks.size()>=maxTracks)throw Error(tr("Достигнут предел дорожек","Track limit reached"));
    auto& t=tracks.emplace_back();
    auto i=int(tracks.size())-1;
    t.name=n.empty()?fmt(tr("Дорожка %02d","Track %02d"),i+1):std::move(n);t.color=i%8;
    return t;
}
Bus* Project::group(Id id){
    if(id)for(auto& b:groups)if(b.id==id)return &b;
    return nullptr;
}
const Bus* Project::group(Id id)const{return const_cast<Project*>(this)->group(id);}
int Project::returnIndex(Id id)const{
    for(int k=0;k<int(returns.size());++k)if(returns[k].id==id)return k;
    return -1;
}
Bus& Project::addReturn(string name,Fx type){
    if(returns.size()>=maxReturns)throw Error(tr("В проекте уже 12 возвратов","All 12 returns are in use"));
    if(type==Fx::Plugin||type==Fx::Arp||type==Fx::Poly)
        throw Error(tr("Выберите аудиоэффект","Choose an audio effect"));
    auto letter=char('A'+returns.size());
    auto& b=returns.emplace_back();
    if(type!=Fx::Count)b.fx.emplace_back(type).mix=1;
    b.name=name.empty()?fmt("%c · %s",letter,b.fx.empty()?tr("Возврат","Return"):b.fx.front().name().c_str()):std::move(name);
    return b;
}
void Project::removeReturn(Id id){
    int n=returnIndex(id);
    if(n<2)throw Error(tr("Можно удалить возвраты с C по L","Only returns C through L can be removed"));
    auto shift=[&](Bus& b){
        for(int i=n;i<maxReturns-1;++i)b.sends[i]=b.sends[i+1];
        b.sends.back()={};
        auto target=sendTarget(n);
        std::erase_if(b.lanes,[&](const Lane& l){return l.target==target;});
        for(auto& l:b.lanes)if(isSend(l.target)&&l.target>target)l.target=Target(int(l.target)-1);
        for(auto& d:b.macros.modulators){
            std::erase_if(d.links,[&](const MotionLink& l){return l.target==int(target);});
            for(auto& l:d.links)if(l.target>int(target)&&l.target<firstMacroTarget)--l.target;
        }
    };
    returns.erase(returns.begin()+n);
    for(int k=n;k<int(returns.size());++k){
        auto& label=returns[k].name;
        if(label.starts_with(fmt("%c · ",'B'+k)))label.front()=char('A'+k);
    }
    eachBus(shift);
    // Mix versions are immutable and may still belong to an undo checkpoint.
    for(auto& saved:versions)if(saved){
        auto copy=make_shared<MixVersion>(*saved);
        std::erase_if(copy->mix,[&](const Bus& b){return b.id==id;});
        for(auto& b:copy->mix)shift(b);
        saved=std::move(copy);
    }
}
Bus& Project::addGroup(string name,Id parent){
    if(groups.size()>=maxGroups)throw Error(tr("Достигнут предел групп","Group limit reached"));
    if(parent&&!group(parent))throw Error(tr("Группа недоступна","Group unavailable"));
    auto& out=groups.emplace_back();
    out.name=name.empty()?fmt(tr("Группа %02d","Group %02d"),int(groups.size())):std::move(name);
    out.output=parent;
    return out;
}
void Project::ungroup(Id id){
    auto* g=group(id);
    if(!g)return;
    const Id parent=g->output;
    for(auto& t:tracks)if(t.output==id)t.output=parent;
    for(auto& b:groups)if(b.output==id)b.output=parent;
    std::erase_if(groups,[&](const Bus& b){return b.id==id;});
}
bool Project::canRoute(Id id,Id target)const{
    if(!track(id)&&!group(id))return false;
    for(size_t n=0;target;++n){
        if(target==id||n>=groups.size())return false;
        auto* g=group(target);
        if(!g)return false;
        target=g->output;
    }
    return true;
}
bool Project::memberOf(Id id,Id target)const{
    auto* b=bus(id);
    for(size_t n=0;b&&n<=groups.size();++n){
        if(b->output==target)return true;
        b=group(b->output);
    }
    return false;
}
int Project::groupDepth(Id id)const{
    int depth=0;
    for(auto* g=group(id);g;g=group(g->output)){
        if(++depth>int(groups.size()))throw Error(tr("Зацикленная маршрутизация","Group routing cycle"));
    }
    return depth;
}
void Project::validateRouting(bool repair){
    if(returns.size()>maxReturns)throw Error(tr("Слишком много возвратов","Too many return channels"));
    eachBus([&](Bus& b){
        if(!b.output||canRoute(b.id,b.output))return;
        if(!repair)throw Error(tr("Ошибочная маршрутизация группы","Invalid group routing"));
        b.output=0;
    });
}
void Project::changeTempo(double v) {
    changeTimebase(rebased(clamp(v,30.,320.),signature));
}
void Project::changeTimebase(const Timebase& next,bool follow){
    if(sameTiming(next))return;
    if(follow){
        for(auto& t:tracks) {
            for(auto* items:{&t.clips,&t.takes})for(auto& c:*items)if(c.midi){
                double end=convert(c.end(),next);
                c.start=convert(c.start,next);c.duration=end-c.start;
                c.constrain();
            }
            t.sort();
        }
    }
    static_cast<Timebase&>(*this)=next;
}
void Project::eachBus(const std::function<void(Bus&)>& f){
    for(auto& t:tracks)f(t);
    for(auto& g:groups)f(g);
    for(auto& r:returns)f(r);
    f(master);
}
void Project::capturePlugins(bool strict){
    eachBus([&](Bus& b){
        for(auto& m:b.fx)if(m.type==Fx::Plugin&&m.plugin&&m.plugin->healthy()){
            try {m.state=make_shared<vector<uint8_t>>(m.plugin->save());}
            catch(...){if(strict)throw;}
        }
    });
}
int Project::missingPlugins()const{
    int n=0;
    auto count=[&](const Bus& b){for(auto& fx:b.fx)if(fx.missing())++n;};
    count(master);for(auto& t:tracks)count(t);for(auto& g:groups)count(g);for(auto& b:returns)count(b);
    return n;
}
int MixVersion::devices()const{
    int n=0;
    for(const auto& b:mix)n+=int(b.fx.size());
    return n;
}
bool MixVersion::external()const{
    for(const auto& b:mix)for(const auto& m:b.fx)if(m.type==Fx::Plugin)return true;
    return false;
}
shared_ptr<const MixVersion> Project::captureMix(string label)const{
    auto result=make_shared<MixVersion>();
    result->name=std::move(label);
    result->target=target;result->ceiling=ceiling;
    result->mix.reserve(tracks.size()+groups.size()+returns.size()+1);
    auto append=[&](const Bus& source){
        Bus& copy=result->mix.emplace_back(source);
        for(auto& m:copy.fx)if(m.plugin){
            if(m.plugin->healthy())m.state=make_shared<vector<uint8_t>>(m.plugin->save());
            m.plugin.reset();
        }
    };
    append(master);for(auto& b:returns)append(b);for(auto& t:tracks)append(t);for(auto& g:groups)append(g);
    return result;
}
size_t Project::recallMix(const MixVersion& mix,bool masterOnly){
    size_t n=0;
    target=mix.target;ceiling=mix.ceiling;
    for(const auto& from:mix.mix){
        if(!from.id||(masterOnly&&from.id!=master.id))continue;
        if(auto* to=bus(from.id)){
            auto name=std::move(to->name);
            *to=from;
            to->name=std::move(name);
            if(auto* t=track(from.id))t->syncInstrument();
            for(auto& m:to->fx)if(m.sidechain&&!track(m.sidechain))m.sidechain=0;
            ++n;
        }
    }
    validateRouting(true);
    return n;
}
void History::detach(Snapshot& snap){
    snap.project.eachBus([&](Bus& b){
        for(auto& slot:b.fx)if(slot.plugin){
            auto it=std::find_if(running.begin(),running.end(),[&](const auto& x){return x->instance==slot.plugin;});
            if(it==running.end()){
                running.push_back(make_shared<Checkpoint>(Checkpoint{slot.plugin,slot.state}));
                it=running.end()-1;
            }
            snap.plugins.emplace_back(slot.id,*it);
            slot.plugin.reset();
        }
    });
}
void History::push(const Project& project,const Edit& edit,string action) {
    future.clear();
    past.push_back({project,edit,std::move(action)});
    detach(past.back());
    if(past.size()>80)past.erase(past.begin());
}
void History::parameter(Id slot,uint32_t id,int index,float previous){
    if(past.empty()||index<0||!std::isfinite(previous))return;
    auto& edits=past.back().parameters;
    if(std::none_of(edits.begin(),edits.end(),[&](auto& e){return e.slot==slot&&e.id==id;}))
        edits.push_back({slot,id,index,clamp(previous,0.f,1.f)});
}
std::function<int()> History::unloadRemoved(Project& doc){
    if(running.empty())return {};
    vector<const plug::Bridge*> used;
    doc.eachBus([&](Bus& b){for(auto& m:b.fx)if(m.plugin)used.push_back(m.plugin.get());});
    vector<shared_ptr<Checkpoint>> retired;
    std::erase_if(running,[&](auto& checkpoint){
        if(std::find(used.begin(),used.end(),checkpoint->instance.get())!=used.end())return false;
        retired.push_back(checkpoint);return true;
    });
    if(retired.empty())return {};
    return [items=std::move(retired)]{
        int lost=0;
        for(auto& cp:items){
            if(cp.use_count()>1&&cp->instance&&cp->instance->healthy()){
                try {cp->state=make_shared<vector<uint8_t>>(cp->instance->save());}
                catch(...){++lost;}
            }
            cp->instance.reset();
        }
        return lost;
    };
}
bool History::needsReload(bool redo)const{
    const auto& from=redo?future:past;
    if(!from.empty())for(auto& item:from.back().plugins)if(!item.second->instance)return true;
    return false;
}
string History::transfer(vector<Snapshot>& from,vector<Snapshot>& to,Project& p,Edit& e,const Loader& loader){
    if(from.empty())return {};
    auto item=std::move(from.back());from.pop_back();
    to.push_back({std::move(p),e,item.action});
    detach(to.back());
    p=std::move(item.project);e=item.edit;
    if(!item.plugins.empty())p.eachBus([&](Bus& bus){
        for(auto& slot:bus.fx)if(slot.type==Fx::Plugin){
            for(auto& [id,cp]:item.plugins)if(slot.id==id){
                if(!cp->instance){
                    slot.state=cp->state;
                    if(loader)loader(slot);
                    if(slot.plugin){
                        cp->instance=slot.plugin;
                        running.push_back(cp);
                    }
                }
                slot.plugin=cp->instance;
                if(slot.plugin&&slot.plugin->healthy())for(auto& changed:item.parameters)if(changed.slot==id){
                    auto values=slot.plugin->parameters(changed.index);
                    auto it=std::find_if(values.begin(),values.end(),[&](auto& value){
                        return value.index==changed.index&&value.id==changed.id&&!(value.flags&1);
                    });
                    if(it!=values.end()&&slot.plugin->set(changed.index,changed.value))
                        to.back().parameters.push_back({id,it->id,it->index,it->value});
                }
                break;
            }
        }
    });
    return item.action;
}
string History::undo(Project& p,Edit& e,const Loader& loader){return transfer(past,future,p,e,loader);}
string History::redo(Project& p,Edit& e,const Loader& loader){return transfer(future,past,p,e,loader);}
string noteName(int key){
    constexpr const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    key=clamp(key,0,127);
    return string(names[key%12])+std::to_string(key/12-1);
}
void quantize(Clip& clip,double step,float strength,float swing){
    if(step<=0)return;
    for(auto& n:clip.notes.edit()){
        auto grid=std::llround(n.beat/step);
        double beat=step*(grid+((grid&1)?.5*swing:0.));
        n.beat=std::max(0.,std::lerp(n.beat,beat,double(strength)));
    }
}
void humanize(Clip& clip,float amount){
    uint32_t seed=uint32_t(newId());
    auto rnd=[&](){seed=seed*1664525u+1013904223u;return (float(seed>>8)/8388608-1)*amount;};
    for(auto& n:clip.notes.edit()){
        n.beat=std::max(0.,n.beat+rnd()*.035);
        n.velocity=clamp(n.velocity+int(std::round(rnd()*14)),1,127);
    }
}
}
