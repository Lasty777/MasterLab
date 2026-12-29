#include "studio.hpp"
#include "audio/clip_envelopes.hpp"

namespace ml::ui {
void Studio::openClipCurves(){
    auto [t,c]=doc.find(edit.clip);
    if(!t||!c){message(tr("Сначала выберите клип","Select a clip first"));return;}
    if(t->frozen){message(tr("Сначала разморозьте дорожку","Unfreeze this track first"));return;}
    if(recording()){message(tr("Сначала завершите запись","End recording first"));return;}
    if(transport.playing())pause();
    auto& d=curveDraft;d={};
    d.id=c->id;d.length=std::max(.000001,doc.spanBeats(c->start,c->duration));
    d.edit.data=ClipEnvelopes::get(*c);
    int target=0;
    for(int i=0;i<clipTargets;++i)if(!d.edit.data.lanes[i].curve.points.empty()){target=i;break;}
    curveTarget(target);
    show(Window::ClipCurves);
}
void Studio::curveScale(){
    auto& d=curveDraft;
    auto r=clipRange(current()->midi,d.edit.lane);
    d.floor=r.min;d.ceiling=r.max;
    if(!d.full&&r.unit==Unit::dB){
        d.floor=-24;d.ceiling=6;
        for(auto& pt:d.active().curve.points){
            d.floor=std::min(d.floor,std::floor(pt.value/6)*6);
            d.ceiling=std::max(d.ceiling,std::ceil(pt.value/6)*6);
        }
        d.floor=std::max(d.floor,r.min);
    }
    if(!d.full&&r.unit==Unit::Semitone){
        d.floor=-12;d.ceiling=12;
        for(auto& pt:d.active().curve.points){
            d.floor=std::min(d.floor,std::floor(pt.value/12)*12);
            d.ceiling=std::max(d.ceiling,std::ceil(pt.value/12)*12);
        }
    }
}
void Studio::curveTarget(int i,bool reset){
    auto& d=curveDraft;
    d.edit.lane=clamp(i,0,clipTargets-1);
    auto& v=d.edit;auto& points=d.active().curve.points;
    if(reset)v.node=points.empty()?-1:0;
    else if(v.node>=int(points.size()))v.node=int(points.size())-1;
    auto range=clipRange(current()->midi,v.lane);
    d.low=range.min;d.high=range.max;
    if(range.unit==Unit::dB){d.low=-12;d.high=0;}
    else if(range.unit==Unit::Semitone){d.low=0;d.high=12;}
    else if(current()->midi&&i==0){d.low=65;d.high=110;}
    else if(current()->midi&&i==3){d.low=35;d.high=100;}
    else if(!current()->midi&&i==2){d.low=.5f;d.high=1.3f;}
    else if(!current()->midi&&i==5){d.low=-.5f;d.high=.5f;}
    d.origin=0;d.span=1;d.full=false;d.background.clear();d.dragging=false;
    curveScale();
}
void Studio::curveChange(bool group){
    auto& d=curveDraft;
    d.refresh=true;d.warning.clear();
    if(group&&d.dragging)return;
    d.dragging=group;
    size_t size=0;
    for(auto& l:d.edit.data.lanes)size+=l.curve.points.size();
    size_t limit=clamp<size_t>(360000/std::max<size_t>(size,1),4,90);
    while(d.undo.size()>=limit)d.undo.erase(d.undo.begin());
    d.undo.push_back(d.edit);d.redo.clear();
}
void Studio::curveHistory(bool redo){
    auto& d=curveDraft;
    auto& from=redo?d.redo:d.undo;auto& to=redo?d.undo:d.redo;
    if(from.empty())return;
    drag={};d.warning.clear();d.refresh=true;
    to.push_back(d.edit);d.edit=std::move(from.back());from.pop_back();
    curveTarget(d.edit.lane,false);
}
void Studio::curveRemove(int i){
    auto& d=curveDraft;auto& pts=d.active().curve.points;
    if(i<0||i>=int(pts.size()))return;
    curveChange();auto& rows=pts.edit();rows.erase(rows.begin()+i);
    d.edit.node=std::min(i,int(rows.size())-1);
}
void Studio::curveTools(int tool){
    auto& d=curveDraft;auto& line=d.active();auto& l=line.curve;
    auto range=clipRange(current()->midi,d.edit.lane);
    if(tool==0){
        if(!l.points.empty()){curveClipboard=line;copiedRange=range;}
        return;
    }
    if(tool==1&&!curveClipboard)return;
    if(tool>=3&&l.points.empty())return;
    curveChange();
    if(tool==1){
        line=*curveClipboard;
        if(range.min!=copiedRange.min||range.max!=copiedRange.max)
            for(auto& p:l.points.edit())p.value=range.actual(copiedRange.normalized(p.value));
    }else if(tool==2){
        l.enabled=true;l.points.clear();
        l.fill(0,1,d.low,d.high,LaneShape(d.shape),int(d.cycles),++d.seed);
    }else if(tool==3){
        line={};
    }else if(tool==4){
        l.simplify((range.max-range.min)*.002f,0,1);
    }else if(tool==5){
        float low=range.max,high=range.min;
        for(auto& p:l.points){low=std::min(low,p.value);high=std::max(high,p.value);}
        for(auto& p:l.points.edit())p.value=clamp(high+low-p.value,range.min,range.max);
    }else if(tool==6){
        auto old=l.points;
        // A reversed step holds the value on its original left. Add a
        // narrow transition at the discontinuity instead of moving the step.
        vector<Point> rev;
        rev.reserve(old.size());
        for(size_t n=old.size();n-->0;){
            auto p=old[n];p.t=1-p.t;p.bend=n?-old[n-1].bend:0;p.hold=false;
            rev.push_back(p);
            if(n&&old[n-1].hold&&old[n-1].value!=p.value){
                double at=p.t+std::min(1.e-7,(old[n].t-old[n-1].t)*.1);
                if(at>p.t&&at<1-old[n-1].t){
                    rev.back().hold=true;
                    rev.push_back({at,old[n-1].value,0,true});
                }
            }
        }
        if(rev.size()<=65536)l.points.edit()=std::move(rev);
        else d.warning=tr("Слишком много точек для реверса","Too many points to reverse");
    }else if(tool==7)l.enabled=!l.enabled;
    d.edit.node=l.points.empty()?-1:0;
    curveScale();
}
void Studio::curvePlay(bool toggle){
    auto& d=curveDraft;
    if(toggle&&cuePlay){stopCue();return;}
    if(!toggle&&!cuePlay)return;
    auto p=doc;
    auto [t,c]=p.find(d.id);if(!t||!c)return;
    if(!c->midi&&!c->src){d.warning=tr("Нужен исходный файл","Source file is missing");return;}
    if(!d.before)d.edit.data.assign(*c);
    c->muted=c->sessionOnly=false;
    for(auto& group:p.groups){group.solo=false;if(d.solo)group.mute=false;}
    for(auto& track:p.tracks)track.solo=false;
    t->solo=d.solo;t->mute=false;
    Monitor listen;
    listen.gainDb=monitor.gainDb;listen.dim=monitor.dim;listen.mute=monitor.mute;
    // In solo, use the Session scheduler so an independent period can
    // span several clip passes. In context loop the arrangement instead.
    if(d.solo){p.loop=false;listen.session.push_back({t->id,c->id,c->start});}
    else {p.loop=true;p.loopStart=c->start;p.loopEnd=c->end();}
    double start=c->start;
    try{
        transport.publish(p,listen);graphDirty=true;
        if(!cuePlay||!transport.playing()){
            pauseAt=edit.cursor;cuePlay=true;
            transport.play(start+d.cue,d.solo);
        }
        d.lastPublish=clock;d.refresh=false;
    }catch(const std::exception& e){stopCue();d.warning=e.what();}
}
void Studio::curveCommit(bool print){
    auto& d=curveDraft;
    stopCue();
    auto [t,c]=doc.find(d.id);if(!t||!c||t->frozen){close();return;}
    if(!print){
        if(!d.undo.empty()){
            rememberChange(tr("Огибающие клипа","Clip envelopes"));
            d.edit.data.assign(*c);
        }
        close();return;
    }
    auto clip=*c;
    d.edit.data.assign(clip);
    if(!clip.envelopes||!clip.envelopes->count(true))return;
    job(tr("Применяю огибающие","Printing envelopes"),
        [this,d=std::move(d),clip=std::move(clip),timing=Timebase(doc),rate=doc.rate](const Progress& cb)mutable->Action{
        try{
            auto baked=printClipEnvelopes(clip,timing,rate,paths,paths.data/"Processed",cb);
            return [this,baked=std::move(baked)]()mutable{
                auto [t,c]=doc.find(baked.id);if(!t||!c)return;
                rememberChange(tr("Вписать огибающие в клип","Print clip envelopes"));
                *c=std::move(baked);waves.clear();miniatures.clear();
            };
        }catch(const Cancelled&){d.warning=tr("Отменено","Cancelled");}
        catch(const std::exception& e){d.warning=e.what();}
        return [this,d=std::move(d)]()mutable{
            curveDraft=std::move(d);show(Window::ClipCurves);
        };
    });
}
}
