#include "session.hpp"
#include "audio/editing.hpp"

namespace ml::ctl {
double scriptPosition(const J& j,const Timebase& p,const char* key,double fallback){
    int sources=int(j.contains(key))+int(j.contains("beat"))+int(j.contains("bar"));
    ensure(sources<=1,"Use one position unit at a time (seconds, beat or bar)");
    double at=j.contains("beat")?p.seconds(number(j,"beat",0,500000)):
        j.contains("bar")?p.atBar(whole(j,"bar",1,4000000)-1):number(j,key,0,86400,fallback);
    ensure(at>=0&&at<=86400,"Provide a position within the first 24 hours");
    return at;
}
J Script::tempoView()const{
    Page page(request);
    int index=0;
    for(auto& m:p.tempoPoints()){
        if(page.next()){
            auto bar=p.barAt(m.beat);
            J point={{"index",index},{"beat",m.beat},{"bpm",m.bpm},{"ramp",m.ramp},
                {"time",p.seconds(m.beat)},{"meter",bar.meter.text()},{"bar",bar.bar+1},{"location",bar.text(m.beat)}};
            if(m.meter.valid()){
                point["numerator"]=m.meter.numerator;point["denominator"]=m.meter.denominator;
            }
            page.values.push_back(std::move(point));
        }
        ++index;
    }
    auto result=page.finish("tempo");
    auto at=scriptPosition(request,p,"time",0);
    auto q=p.quarter(at);
    auto bar=p.barAt(q);
    result["position"]={{"time",at},{"beat",q},{"bar",bar.bar+1},{"location",bar.text(q)},
        {"bpm",p.tempoAt(at)},{"meter",bar.meter.text()},{"bar_start",p.seconds(bar.start)},{"next_bar",p.seconds(bar.next)}};
    return result;
}
namespace {
Signature meter(const J& row,Signature fallback){
    bool explicitMeter=row.contains("numerator")||row.contains("denominator");
    if(flag(row,"inherit",false)){
        ensure(!explicitMeter,"Remove numerator and denominator when inheriting the meter");
        return {0,0};
    }
    if(!explicitMeter)return fallback;
    auto sig=Signature{whole(row,"numerator",1,32),whole(row,"denominator",1,32)};
    ensure(sig.valid(),"Use denominator 1, 2, 4, 8, 16 or 32");
    return sig;
}
}
void Script::conform(const Timebase& next,const J& j){
    TempoPolicy settings{flag(j,"move_audio",false),flag(j,"move_automation",false),
        flag(j,"move_markers",false),flag(j,"move_loop",true)};
    if(p.sameTiming(next))return;
    bool warp=hasTempoAudio(p);
    if(warp&&env.access<Access::Files)throw Fault("Changing tempo with warped clips requires files mode","access");
    conformTempo(p,next,settings,env.paths,warp?destination():Path{},progress);
    if(p.loop&&p.loopEnd-p.loopStart<.01)throw Fault("Adjusted loop would be shorter than 10 milliseconds");
}
J Script::timing(const J& j,const string& op){
    Timebase next=p;
    if(op=="tempo.leader"){
        auto [t,c]=clip(j);
        ensure(!c.midi&&c.src&&c.warp,"Please select a linked Warp clip");
        next=warpLeader(p,c);
    }else if(op=="tempo.clear"){
        next=Timebase(number(j,"bpm",30,320,p.bpm),meter(j,p.signature));
    }else{
        vector<TempoPoint> marks;
        if(op=="tempo.replace"){
            auto& points=rows(j,"points",1,Timebase::maxTempoPoints);
            for(auto& m:points){
                keys(m,"beat bpm numerator denominator ramp");
                marks.push_back({number(m,"beat",0,500000),number(m,"bpm",30,320),
                    meter(m,marks.empty()?p.signature:Signature{0,0}),flag(m,"ramp",false)});
            }
        }else{
            marks=p.tempoPoints();
            double q=number(j,"beat",0,500000);
            auto it=std::lower_bound(marks.begin(),marks.end(),q-1.e-7,[](auto& a,double b){return a.beat<b;});
            bool existing=it!=marks.end()&&std::abs(it->beat-q)<1.e-7;
            if(op=="tempo.remove"){
                ensure(existing&&it!=marks.begin(),"Choose a tempo marker after beat zero");
                marks.erase(it);
            }else{
                ensure(op=="tempo.set","Unknown tempo operation");
                if(!existing){
                    double at=p.seconds(q);
                    it=marks.insert(it,{q,p.tempoAt(at),{0,0},p.segment(at).slope!=0});
                }
                it->meter=meter(j,it->meter);
                ensure(it!=marks.begin()||it->meter.valid(),"The first point must define the meter");
                it->bpm=number(j,"bpm",30,320,it->bpm);it->ramp=flag(j,"ramp",it->ramp);
                if(it->ramp)ensure(std::next(it)!=marks.end(),"Create the endpoint before enabling a ramp");
            }
        }
        ensure(!marks.back().ramp,"A ramp needs an endpoint");
        next=Timebase::build(std::move(marks));
    }
    conform(next,j);
    return overview(p);
}
}
