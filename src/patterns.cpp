#include "model.hpp"

namespace ml {
void PatternStep::constrain(){
    velocity=clamp(velocity,1,127);chance=clamp(chance,0,100);gate=clamp(gate,1,800);
    shift=clamp(shift,-49,49);repeat=clamp(repeat,1,8);pitch=clamp(pitch,-48,48);
    release=clamp(release,0,127);deviation=clamp(deviation,-126,126);
}
void PatternRow::rotate(int length,int by){
    int n=clamp(span(length),1,128);
    by=(by%n+n)%n;
    std::rotate(steps.begin(),steps.begin()+n-by,steps.begin()+n);
}
void PatternRow::distribute(int length,int pulses,int offset){
    int n=clamp(span(length),1,128);
    pulses=clamp(pulses,0,n);offset=(offset%n+n)%n;
    for(int i=0;i<n;++i)steps[(i+offset)%n].active=(i*pulses)%n<pulses;
}
bool Pattern::solo()const{
    return std::any_of(rows.begin(),rows.end(),[](auto& r){return r.solo;});
}
vector<Id> Pattern::destinations()const{
    vector<Id> result;
    for(auto& row:rows)
        if(row.track&&std::find(result.begin(),result.end(),row.track)==result.end())result.push_back(row.track);
    return result;
}
void Pattern::constrain(){
    if(!id)id=newId();
    if(rows.size()>patterns::maxRows)throw Error(tr("В паттерне может быть до 64 рядов","Pattern row limit is 64"));
    steps=clamp(steps,1,128);grid=clamp(grid,1,16);swing=clamp(swing,-49,49);color=clamp(color,0,7);
    for(auto& row:rows.edit()){
        row.key=clamp(row.key,0,127);row.cycle=clamp(row.cycle,0,128);
        for(auto& s:row.steps)s.constrain();
    }
}

namespace patterns {
Pattern* find(Project& p,Id id){
    if(id)for(auto& x:p.patterns)if(x.id==id)return &x;
    return nullptr;
}
const Pattern* find(const Project& p,Id id){return find(const_cast<Project&>(p),id);}
Id linked(const Timebase& p,Id track,const Clip& c){
    // A copy-on-write note edit, a split, a new timeline clip or a move
    // between instruments breaks the link. Undo restores the original storage.
    auto* a=c.origin.get();
    return a&&a->track==track&&a->clip==c.id&&c.midi&&c.notes.shares(a->notes)
        &&std::abs(p.spanBeats(c.start,c.duration)-a->beats)<1.e-6?a->pattern:0;
}
int linkedCount(const Project& p,Id id){
    int n=0;
    if(id)for(auto& t:p.tracks)for(auto& c:t.clips)if(linked(p,t.id,c)==id)++n;
    return n;
}
void attach(Id pattern,Id track,Clip& c,double beats,Id group,int ordinal){
    c.origin=make_shared<PatternLink>(PatternLink{pattern,track,c.id,group?group:c.id,ordinal,beats,c.notes});
}
void kit(Pattern& x,Id track){
    constexpr int keys[]={36,38,39,42,46,45,47,51};
    if(x.rows.size()>maxRows-8)throw Error(tr("Освободите восемь рядов","Make room for eight rows"));
    for(auto key:keys)x.rows.push_back({track,key});
}
Pattern extract(const Timebase& p,Id track,const Clip& c,int grid){
    if(!c.midi)throw Error(tr("Выберите клип MIDI","Select a MIDI clip"));
    Pattern x;x.name=c.name;x.grid=clamp(grid,1,16);
    double total=p.spanBeats(c.start,c.duration)*x.grid;
    if(total>maxSteps+.0001)throw Error(tr("Больше 128 шагов. Выберите более крупную сетку или короткий клип",
        "More than 128 steps. Choose a coarser grid or a shorter clip"));
    x.steps=clamp(int(std::ceil(total-1.e-7)),1,maxSteps);
    auto& rows=x.rows.edit();
    for(auto& n:c.notes){
        if(n.muted||n.beat<0||n.beat>=total/x.grid)continue;
        int cell=clamp(int(std::lround(n.beat*x.grid)),0,x.steps-1);
        auto it=std::find_if(rows.begin(),rows.end(),[&](auto& r){return r.key==n.key&&!r.steps[cell].active;});
        if(it==rows.end()){
            if(rows.size()>=maxRows)throw Error(tr("В клипе больше 64 партий","This clip needs more than 64 rows"));
            rows.push_back({track,n.key});it=rows.end()-1;
        }
        auto& step=it->steps[cell];step.active=true;step.velocity=n.velocity;
        step.chance=int(std::lround(n.chance*100));step.gate=int(std::lround(clamp(n.length*x.grid,0.,8.)*100));
        step.shift=int(std::lround((n.beat*x.grid-cell)*100));step.release=n.release;step.deviation=n.deviation;
    }
    std::stable_sort(rows.begin(),rows.end(),[](auto& a,auto& b){return a.key>b.key;});
    x.constrain();return x;
}
Series<Note> notes(const Pattern& x,Id track,Id clip){
    bool solo=x.solo();
    vector<Note> result;
    // Stable per-clip identities preserve deterministic chance and timing
    // when an unrelated step changes. Repeated copies get distinct seeds.
    Id seed=(clip*0x9e3779b97f4a7c15ull)&~Id(65535);
    if(!seed)seed=65536;
    for(int row=0;row<int(x.rows.size());++row){
        auto& channel=x.rows[row];
        if(channel.track!=track||channel.mute||(solo&&!channel.solo))continue;
        int span=channel.span(x.steps);
        for(int i=0;i<x.steps;++i){
            auto& step=channel.steps[i%span];if(!step.active)continue;
            double offset=clamp(step.shift+(i%2?x.swing:0),-49,49)*.01;
            double start=std::max(0.,i+offset),stride=std::min(1.,x.steps-start)/step.repeat;
            for(int k=0;k<step.repeat;++k){
                double beat=(start+k*stride)/x.grid;
                double length=std::min(x.beats()-beat,std::max(.0001,stride*step.gate*.01/x.grid));
                if(length<.0000999)continue;
                Note n{beat,length,clamp(channel.key+step.pitch,0,127),step.velocity,step.chance*.01f};
                n.id=seed|Id(row*1024+i*8+k);n.release=uint8_t(step.release);n.deviation=int8_t(step.deviation);
                result.push_back(n);
            }
        }
    }
    std::stable_sort(result.begin(),result.end(),[](auto& a,auto& b){return a.beat<b.beat;});
    return result;
}
namespace {
void density(size_t n){
    if(n>262144)throw Error(tr("Слишком много нот. Уменьшите число повторов","Too many notes. Reduce the repeat count"));
}
void checkTrack(const Track* t){
    if(!t)throw Error(tr("Назначьте инструмент каждому ряду","Assign a track to each row"));
    if(t->frozen)throw Error(tr("Сначала разморозьте дорожку","Unfreeze the track first"));
}
void checkPlace(double at,double end){
    if(!std::isfinite(at)||!std::isfinite(end)||at<0||end>86400.+.000001)
        throw Error(tr("Паттерн выходит за границы проекта","Pattern is outside the project time range"));
}
}

void store(Project& p,Pattern x){
    x.constrain();
    Pattern* old=find(p,x.id);
    if(x.name.empty())x.name=fmt(tr("Паттерн %02d","Pattern %02d"),int(p.patterns.size())+int(!old));
    if(!old){
        if(p.patterns.size()>=maxPatterns)throw Error(tr("В проекте может быть до 64 паттернов","Project pattern limit is 64"));
        p.patterns.push_back(std::move(x));return;
    }
    struct Change {Clip* target;Clip value;};
    vector<Change> pending;
    size_t events=0;
    for(auto& t:p.tracks){
        std::map<Id,double> anchors;
        for(auto& c:t.clips)if(linked(p,t.id,c)==x.id&&c.origin->ordinal==0)anchors[c.origin->group]=c.start;
        for(auto& c:t.clips)if(linked(p,t.id,c)==x.id){
            checkTrack(&t);
            auto& a=*c.origin;
            Clip v=c;
            if(auto it=anchors.find(a.group);it!=anchors.end()&&a.ordinal>0){
                // Only ripple repeats still in their original chain. A moved
                // copy keeps its manually chosen start even after resizing.
                if(std::abs(p.between(it->second,c.start)-a.beats*a.ordinal)<.000001)
                    v.start=p.advance(it->second,x.beats()*a.ordinal);
            }
            v.duration=p.spanTime(v.start,x.beats());checkPlace(v.start,v.end());
            if(c.name==old->name)v.name=x.name;
            v.notes=notes(x,t.id,c.id);events+=v.notes.size();density(events);
            attach(x.id,t.id,v,x.beats(),a.group,a.ordinal);
            v.constrain();pending.push_back({&c,std::move(v)});
        }
    }
    bool sort=x.beats()!=old->beats();
    *old=std::move(x);
    for(auto& a:pending)*a.target=std::move(a.value);
    if(sort&&!pending.empty())for(auto& t:p.tracks)t.sort();
}
void remove(Project& p,Id id){
    if(!find(p,id))return;
    for(auto& t:p.tracks)for(auto& c:t.clips)if(c.origin&&c.origin->pattern==id)c.origin.reset();
    std::erase_if(p.patterns,[&](auto& x){return x.id==id;});
}
int freeScene(const Project& p,const Pattern& x){
    auto ids=x.destinations();
    for(int scene=0;scene<64;++scene){
        bool occupied=false;
        for(auto id:ids)if(auto* t=p.track(id);t&&t->sceneAt(scene)){occupied=true;break;}
        if(!occupied)return scene;
    }
    return -1;
}
Placement place(Project& p,const Pattern& x,double start,int repeats,bool link,int scene){
    if(x.rows.empty())throw Error(tr("Добавьте ряд с инструментом","Add an instrument row"));
    for(auto& r:x.rows)checkTrack(p.track(r.track));
    if(link&&!find(p,x.id))throw Error(tr("Сохраните паттерн перед вставкой","Save the pattern before inserting it"));
    if(repeats<1||repeats>maxCopies||scene< -1||scene>=64||(scene>=0&&repeats!=1))
        throw Error(tr("Проверьте число повторов или номер сцены","Check the repeat count or scene"));
    checkPlace(start,p.advance(start,repeats*x.beats()));
    auto ids=x.destinations();Id group=newId();
    Placement result{{},start,p.advance(start,repeats*x.beats()),scene};
    size_t events=0;
    vector<std::pair<Track*,Clip>> pending;
    for(auto id:ids){
        auto& t=*p.track(id);
        if(scene>=0&&t.sceneAt(scene))throw Error(tr("Сцена занята. Выберите свободную","Scene is occupied. Choose an empty one"));
        for(int i=0;i<repeats;++i){
            double at=p.advance(start,x.beats()*i);
            if(scene<0&&link&&std::any_of(t.clips.begin(),t.clips.end(),[&](auto& c){
                return !c.sessionOnly&&std::abs(c.start-at)<1.e-7&&linked(p,id,c)==x.id;
            }))continue;
            auto c=Clip::pattern(at,x.beats(),p);
            c.scene=scene;c.sessionOnly=scene>=0;c.name=x.name;c.notes=notes(x,id,c.id);
            events+=c.notes.size();density(events);
            if(link)attach(x.id,id,c,x.beats(),group,i);
            result.clips.push_back(c.id);
            pending.emplace_back(&t,std::move(c));
        }
    }
    if(pending.empty())throw Error(tr("В этой позиции уже есть паттерн","This pattern is already here"));
    for(auto& [t,c]:pending)t->clips.push_back(std::move(c));
    for(auto id:ids)p.track(id)->sort();
    return result;
}
Id makeUnique(Project& p,Id clip){
    auto [t,c]=p.find(clip);
    auto* x=c?find(p,linked(p,t->id,*c)):nullptr;
    if(!x)throw Error(tr("Выберите связанный клип","Select a linked clip"));
    Pattern v=*x;v.id=newId();v.color=(x->color+1)%8;v.name+=" · 2";
    Id source=x->id,group=c->origin->group;
    int ordinal=c->origin->ordinal;
    store(p,v);
    for(auto& row:p.tracks)for(auto& a:row.clips)
        if(linked(p,row.id,a)==source&&a.origin->group==group&&a.origin->ordinal==ordinal){
            attach(v.id,row.id,a,v.beats(),clip);a.name=v.name;
        }
    return v.id;
}
Project audition(const Project& p,const Pattern& x,double start){
    Project v=p;
    auto ids=x.destinations();
    std::erase_if(v.tracks,[&](auto& t){return std::find(ids.begin(),ids.end(),t.id)==ids.end();});
    for(auto& t:v.tracks){t.clips.clear();t.takes.clear();t.midiOut={};t.solo=false;t.mute=false;}
    for(auto& g:v.groups)g.solo=false;
    for(auto& r:v.returns)r.solo=false;
    auto placed=place(v,x,start,1,false);
    v.loop=true;v.loopStart=start;v.loopEnd=placed.end;
    return v;
}
}
}
