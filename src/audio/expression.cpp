#include "expression.hpp"
namespace ml::mpe {
int encode(int axis,float value){
    value=clamp(finite(value),low(axis),high(axis));
    return axis==Pitch?8192+int(std::lround((value/span)*(value<0?8192:8191))):int(std::lround(value));
}
float decode(int axis,int value){
    return axis==Pitch?(clamp(value,0,16383)-8192)*span/(value<8192?8192.f:8191.f):float(clamp(value,0,127));
}
const char* title(int axis){
    switch(axis){
        case Pitch:return tr("Высота","Pitch");
        case Slide:return tr("Тембр","Slide");
        case Pressure:return tr("Нажим","Pressure");
    }
    return "";
}
namespace {
void limit(Point& p,int axis){
    p.value=clamp(finite(p.value),low(axis),high(axis));
    p.phase=clamp(finite(p.phase),0.,1.);p.bend=clamp(finite(p.bend),-.98f,.98f);
}
float interpolate(const Point& a,const Point& b,double phase){
    double t=(phase-a.phase)/(b.phase-a.phase);
    t=t*(1.+a.bend)/(1.+a.bend*(2.*t-1.));
    return float(a.value+(b.value-a.value)*t);
}
}
float Gesture::at(int axis,double phase)const{
    const auto& line=lines[axis];
    if(line.empty())return centre(axis);
    if(phase<=line.front().phase)return line.front().value;
    if(phase>=line.back().phase)return line.back().value;
    auto it=std::upper_bound(line.begin(),line.end(),phase,[](double v,const Point& p){return v<p.phase;});
    return interpolate(*(it-1),*it,phase);
}
void Gesture::normalize(){
    for(int k=0;k<Count;++k){
        auto& line=lines[k];
        if(line.size()>maxPoints)throw Error(tr("Слишком много точек у ноты","Too many points in a note expression lane"));
        for(auto& p:line)limit(p,k);
        std::stable_sort(line.begin(),line.end(),[](auto& a,auto& b){return a.phase<b.phase;});
        size_t used=0;
        for(auto p:line){
            if(used&&p.phase<=line[used-1].phase+1.e-10)line[used-1]=p;
            else line[used++]=p;
        }
        line.resize(used);
    }
}
int Gesture::set(int axis,Point point,double tolerance){
    limit(point,axis);
    auto& line=lines[axis];
    auto it=std::lower_bound(line.begin(),line.end(),point.phase,[](auto& p,double v){return p.phase<v;});
    if(it!=line.begin()&&(it==line.end()||point.phase-(it-1)->phase<it->phase-point.phase)&&point.phase-(it-1)->phase<=tolerance)--it;
    if(it!=line.end()&&std::abs(it->phase-point.phase)<=tolerance)*it=point;
    else if(line.size()<maxPoints)it=line.insert(it,point);
    else return -1;
    return int(it-line.begin());
}
void replace(Note& n,Gesture g){
    g.normalize();
    if(g.empty())n.gesture.reset();
    else if(!n.gesture||*n.gesture!=g)n.gesture=make_shared<const Gesture>(std::move(g));
}
void crop(Note& note,double from,double to){
    if(!note.gesture)return;
    from=clamp(from,0.,1.);to=clamp(to,from,1.);
    if(from==0&&to==1)return;
    if(to<=from){note.gesture.reset();return;}
    Gesture out;
    for(int k=0;k<Count;++k){
        const auto& input=note.gesture->lines[k];
        if(input.empty())continue;
        auto& lane=out.lines[k];
        auto add=[&](double phase,double target){
            lane.push_back({target,note.gesture->at(k,phase),0});
        };
        add(from,0);
        for(auto& p:input)if(p.phase>from&&p.phase<to)lane.push_back({(p.phase-from)/(to-from),p.value,0});
        add(to,1);
        // Restrict each fractional-linear segment to [a,b]. Reusing its
        // original bend for the shortened interval would change its shape.
        auto right=input.begin();
        for(size_t i=1;i<lane.size();++i){
            const auto x=from+lane[i-1].phase*(to-from),y=from+lane[i].phase*(to-from);
            while(right!=input.end()&&right->phase<=x+1.e-12)++right;
            if(right==input.end()||right==input.begin())continue;
            const auto& left=*(right-1);
            const auto d=right->phase-left.phase;
            const auto a=(x-left.phase)/d,b=(y-left.phase)/d;
            lane[i-1].bend=float(left.bend*(b-a)/(1.+left.bend*(a+b-1.)));
        }
        if(lane.size()>maxPoints){
            // Boundaries outside the original support hold a constant level.
            if(input.front().phase>=from)lane.erase(lane.begin());
            if(lane.size()>maxPoints&&input.back().phase<=to)lane.pop_back();
        }
    }
    replace(note,std::move(out));
}
void simplify(Lane& points,float tolerance){
    if(points.size()<3||tolerance<0)return;
    // Keep corners and plateaux. Only collapse linear samples close to the
    // segment between their neighbours, with no recursive stack growth.
    vector<uint8_t> keep(points.size());
    keep.front()=keep.back()=1;
    vector<std::pair<size_t,size_t>> pending{{0,points.size()-1}};
    while(!pending.empty()){
        auto [a,b]=pending.back();pending.pop_back();
        if(b<=a+1)continue;
        size_t pivot=0;float worst=tolerance;
        if(b-a>2048)pivot=a+(b-a)/2;
        else for(size_t k=a+1;k<b;++k){
            float d=std::abs(points[k].value-interpolate(points[a],points[b],points[k].phase));
            if(d>worst){worst=d;pivot=k;}
        }
        if(pivot){keep[pivot]=1;pending.emplace_back(a,pivot);pending.emplace_back(pivot,b);}
    }
    size_t n=0;
    for(size_t i=0;i<points.size();++i)if(keep[i])points[n++]=points[i];
    points.resize(n);
}
void fromMidi(Note& note,const Controllers& controls,double first,double last,int range){
    if(last<=first)return;
    Gesture g;
    for(int k=0;k<Count;++k){
        auto at=controls.find(control(k));
        if(at==controls.end()||at->second.empty())continue;
        const auto& src=at->second;
        auto it=std::lower_bound(src.begin(),src.end(),first,[](auto& p,double q){return p.beat<q;});
        int current=it==src.begin()?encode(k,centre(k)):(it-1)->value;
        auto value=[&](int v){return decode(k,v)*(k==Pitch?range/span:1.f);};
        auto& line=g.lines[k];
        if(it==src.end()||it->beat>first)line.push_back({0,value(current)});
        for(;it!=src.end()&&it->beat<last;++it)
            line.push_back({(it->beat-first)/(last-first),value(it->value)});
        if(std::all_of(line.begin(),line.end(),[&](auto& p){return p.value==centre(k);})){line.clear();continue;}
        simplify(line,k==Pitch?.004f:.5f);
        if(line.size()>maxPoints){
            for(int j=1;j<maxPoints;++j)line[j]=line[(line.size()-1)*j/(maxPoints-1)];
            line.resize(maxPoints);
        }
    }
    replace(note,std::move(g));
}
void Plan::build(const Track& t,const Timebase& clock,bool force){
    member.clear();overflow=0;active=force||t.mpeMode||t.midiOut.mpe;
    if(!active)for(auto& c:t.clips)if(c.midi&&std::any_of(c.notes.begin(),c.notes.end(),[](auto& n){return bool(n.gesture);})){
        active=true;break;
    }
    if(!active)return;
    struct Span {double start,end;Id id;bool expression;};
    vector<Span> timeline,solo;
    auto collect=[&](const Clip& c,vector<Span>& list){
        double start=clock.quarter(c.start),end=clock.quarter(c.end());
        for(auto& n:c.notes)if(!n.muted&&n.chance>0&&n.beat+start<end){
            list.push_back({start+n.beat,std::min(end,start+n.beat+n.length),n.id,bool(n.gesture)});
        }
    };
    auto assign=[&](vector<Span>& list){
        std::stable_sort(list.begin(),list.end(),[](auto& a,auto& b){
            return a.start==b.start?a.expression>b.expression:a.start<b.start;
        });
        std::array<double,channels> until{};
        int next=0;
        for(auto& note:list){
            int ch=0;
            for(int i=0;i<channels;++i){
                auto slot=(next+i)%channels;
                if(until[slot]<=note.start+1.e-10){
                    until[slot]=note.end;next=(slot+1)%channels;ch=slot+1;break;
                }
            }
            if(!ch)++overflow;
            member[note.id]=uint8_t(ch);
        }
    };
    for(auto& c:t.clips)if(c.midi&&!c.muted){
        if(c.sessionOnly){solo.clear();collect(c,solo);assign(solo);}
        else collect(c,timeline);
    }
    assign(timeline);
}
void emit(MidiBuffer& out,const Note& note,int channel,int velocity,int64_t on,int64_t off,int64_t head,
          int count,int rate,const Timebase& clock,bool seek){
    auto first=std::max(head,on),last=std::min(head+count,off);
    if(off<=on||off<head||on>=head+count)return;
    const auto member=uint8_t(channel?MidiEvent::Member:0);
    if(first<last&&(on>=head||seek))
        out.add(int(first-head),uint8_t(144|channel),uint8_t(note.key),uint8_t(velocity),member);
    if(off>=head&&off<head+count)
        out.add(int(off-head),uint8_t(128|channel),uint8_t(note.key),note.release,member);
    if(!channel||first>=last)return;
    const bool start=first==on||seek;
    const auto* g=note.gesture.get();
    if(!start&&!g)return;
    auto send=[&](int axis,int value,int64_t sample,bool initial){
        if(!initial&&out.count>=maxEvents-64)return;
        auto e=controllerEvent(control(axis),value,int(sample-head),channel);
        out.add(e.sample,e.status,e.key,e.value,uint8_t(member|(initial?MidiEvent::Initial:0)));
    };
    const int64_t tick=std::max(128,rate/300);
    const double beat=clock.tempoMap?clock.quarter(double(on)/rate):0;
    auto phase=[&](int64_t sample){
        if(sample<=on)return 0.;
        auto length=clock.tempoMap?clock.quarter(double(sample)/rate)-beat:(sample-on)*clock.bpm/(60.*rate);
        return clamp(length/std::max(note.length,1.e-8),0.,1.);
    };
    const double initialPhase=start?phase(first):0.;
    std::array<int,Count> prev{};
    bool changed=false;
    for(int k=0;k<Count;++k){
        prev[k]=-1;
        if(start){
            prev[k]=encode(k,g?g->at(k,initialPhase):centre(k));
            send(k,prev[k],first,true);
        }
        changed|=g&&g->lines[k].size()>1;
    }
    if(!changed)return;
    auto update=[&](int64_t sample){
        auto x=phase(sample);
        for(int k=0;k<Count;++k)if(g->lines[k].size()>1){
            auto v=encode(k,g->at(k,x));
            if(v!=prev[k]){send(k,v,sample,false);prev[k]=v;}
        }
    };
    int64_t next=on+(first-on+tick-1)/tick*tick;
    if(start&&next==first)next+=tick;
    for(;next<last;next+=tick)update(next);
    if(last==off&&off-1>=first&&(!start||first<off-1))update(off-1);
}
}
