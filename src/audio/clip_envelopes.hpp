#pragma once
#include "../model.hpp"

namespace ml {
Clip printClipEnvelopes(const Clip&,const Timebase&,int rate,const Paths&,const Path& folder,const Progress& cb={});
class ClipReader {
    const Clip& clip;
    const Timebase& clock;
    std::array<LaneCursor,clipTargets> cursors{};
    double origin{},span{},elapsed{};
    float value(int i,double q){
        auto& e=clip.envelopes->lanes[i];
        return cursors[i].read(e.phase(q,span,elapsed));
    }
public:
    ClipReader(const Clip& c,const Timebase& timing,double skipped):clip(c),clock(timing){
        origin=timing.quarter(c.start);span=timing.spanBeats(c.start,c.duration);
        elapsed=skipped;
        for(int i=0;i<clipTargets;++i)cursors[i].bind(&c.envelopes->lanes[i].curve);
    }
    template<class Read>
    Frame at(double local,Read sample){
        auto q=clock.quarter(clip.start+local)-origin;
        Frame x;
        if(!cursors[5])x=sample(local);
        else{
            // The offset is measured in beats and wraps inside this clip.
            // A short crossfade over a held step avoids an abrupt discontinuity.
            auto& lane=clip.envelopes->lanes[5];
            const auto& pts=lane.curve.points;
            auto read=[&](float shift){
                if(shift==0||span<1.e-9)return sample(local);
                auto at=q+double(shift);at-=std::floor(at/span)*span;
                return sample(clock.seconds(origin+at)-clip.start);
            };
            auto now=value(5,q);
            x=read(now);
            auto first=cursors[5].index;
            if(first){
                const auto& right=pts[first-1];
                bool wrap=first==1&&lane.loop&&lane.period>0&&elapsed+q+lane.offset>=lane.period;
                auto& left=pts[wrap?pts.size()-1:first>=2?first-2:0];
                if((wrap||left.hold)&&left.value!=right.value){
                    auto age=(lane.phase(q,span,elapsed)-right.t)*lane.duration(span);
                    if(age>=0&&age<.02){
                        auto seconds=local-clock.spanTime(clip.start,q-age);
                        if(seconds>=0&&seconds<.002){
                            float mix=float(seconds*500.);
                            x=x*mix+read(left.value)*(1.f-mix);
                        }
                    }
                }
            }
        }
        if(cursors[0])x=x*toGain(value(0,q));
        if(cursors[2]||cursors[3]||cursors[4]){
            float width=cursors[2]?value(2,q):1.f;
            float mid=x.mid(),side=.5f*(x.l-x.r)*width;
            if(cursors[3])mid*=toGain(value(3,q));
            if(cursors[4])side*=toGain(value(4,q));
            x={mid+side,mid-side};
        }
        if(cursors[1]){
            auto pan=value(1,q);
            x.l*=std::min(1.f,1.f-pan);x.r*=std::min(1.f,1.f+pan);
        }
        return x;
    }
};
}
