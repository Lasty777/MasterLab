#include "session.hpp"
#include "audio/clip_envelopes.hpp"
namespace ml::ctl {
namespace {
constexpr string_view shapes="rise fall triangle sine square saw steps random";
string_view targets(const Clip& c){return c.midi?"velocity transpose chance gate deviation release":"gain pan width mid side offset";}
J describe(const Clip& c,int i,const ClipLane& l,double length){
    auto range=clipRange(c.midi,i);
    return {{"target",optionAt(i,targets(c))},{"min",range.min},{"max",range.max},{"default",range.initial},
        {"step",range.step},{"unit",!c.midi&&i==5?"quarters":optionAt(int(range.unit),units)},
        {"enabled",l.curve.enabled},{"points",l.curve.points.size()},{"period",l.period},{"duration",l.duration(length)},
        {"offset",l.offset},{"loop",l.loop},{"restart",l.restart}};
}
}
J Script::clipCurves()const{
    auto& j=request;
    auto& c=clip(j).second;
    auto length=p.spanBeats(c.start,c.duration);
    Page page(j);
    auto env=ClipEnvelopes::get(c);
    J out;
    if(j.contains("target")){
        int i=choice(j,"target",targets(c));
        auto& l=env.lanes[i];
        out["envelope"]=describe(c,i,l,length);
        double span=l.duration(length);
        page.total=int(l.curve.points.size());
        for(int k=page.offset;k<std::min(page.total,page.offset+page.limit);++k){
            auto& v=l.curve.points[k];
            page.values.push_back({{"phase",v.t},{"beat",v.t*span},{"value",v.value},{"bend",v.bend},{"hold",v.hold}});
        }
    }else{
        for(int i=0;i<clipTargets;++i)if(page.next())
            page.values.push_back(describe(c,i,env.lanes[i],length));
    }
    out.update(page.finish("clip_envelopes"));
    out["clip"]=uid(c.id);out["beats"]=length;
    return out;
}
J Script::clipAutomation(const J& j,const string& op){
    auto [t,c]=clip(j);
    editable(t.id);
    if(op=="envelope.print"){
        if(!c.midi&&env.access<Access::Files)throw Fault("Printing audio needs exchange folder access","access");
        c=printClipEnvelopes(c,p,p.rate,env.paths,c.midi?Path{}:destination(),progress);
        return clipInfo(c,t.id);
    }
    auto data=ClipEnvelopes::get(c);
    const auto length=p.spanBeats(c.start,c.duration);
    ensure(length>0,"Clip length must be positive");
    auto index=choice(j,"target",targets(c));
    auto& line=data.lanes[index];
    if(op=="envelope.remove"){
        ensure(!line.curve.points.empty(),"This envelope is empty");
        line={};
    }else if(op=="envelope.copy"){
        auto& from=clip(J{{"clip",word(j,"source",80)}}).second;
        ensure(from.midi==c.midi,"Envelope type mismatch");
        ensure(from.envelopes&&!from.envelopes->lanes[index].curve.points.empty(),"Source envelope is empty");
        line=from.envelopes->lanes[index];
    }else{
        line.period=number(j,"period",0,864000.,line.period);
        ensure(!line.period||line.period>=.0001,"Envelope period too short");
        line.offset=number(j,"offset",-864000.,864000.,line.offset);
        line.loop=flag(j,"loop",line.loop);line.restart=flag(j,"restart",line.restart);
        auto& curve=line.curve;
        curve.enabled=flag(j,"enabled",curve.enabled);
        auto range=clipRange(c.midi,index);
        if(j.contains("shape")){
            ensure(!j.contains("points"),"Use a shape or points");
            auto shape=LaneShape(choice(j,"shape",shapes));
            float low=float(number(j,"low",range.min,range.max)),high=float(number(j,"high",range.min,range.max));
            curve.points.clear();
            curve.fill(0,1,low,high,shape,whole(j,"repetitions",1,128,1),uint32_t(whole(j,"seed",0,2147483647,0)));
        }else{
            ensure(!j.contains("low")&&!j.contains("high")&&!j.contains("repetitions")&&!j.contains("seed"),"Shape parameters need a shape");
            if(j.contains("points")){
                auto span=line.duration(length);
                vector<Point> points;
                for(auto& row:rows(j,"points",1,65536)){
                    keys(row,"phase beat value bend hold");
                    ensure(row.contains("phase")!=row.contains("beat"),"Set the point position in either phase or beats");
                    double at=row.contains("phase")?number(row,"phase",0,1):number(row,"beat",0,span)/span;
                    ensure(points.empty()||points.back().t<at,"Positions must increase strictly");
                    points.push_back({at,float(number(row,"value",range.min,range.max)),
                        float(number(row,"bend",-.985,.985,0)),flag(row,"hold",false)});
                }
                curve.points.edit()=std::move(points);
            }
        }
        ensure(!curve.points.empty(),"Provide initial envelope points or a shape");
    }
    data.assign(c);
    auto out=describe(c,index,line,length);
    out["clip"]=uid(c.id);
    return out;
}
}
