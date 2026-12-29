#include "studio.hpp"

namespace ml::ui {
void Studio::openTempoMap(int selected){
    if(recording()){message(tr("Сначала завершите запись","End recording first"));return;}
    if(transport.playing())pause();
    tempoPreview=0;commitTempoAt=0;
    auto& d=conductor;d={};
    d.timing=doc;d.marks=doc.tempoPoints();
    if(selected<0)selected=doc.tempoMap?int(doc.tempoMap->indexTime(edit.cursor)):0;
    tempoSelect(selected,false);
    d.cue=doc.quarter(edit.cursor);
    tempoFit();show(Window::Conductor);
}
void Studio::tempoFit(){
    auto& d=conductor;
    double lo=320,hi=30;
    for(auto& p:d.marks){lo=std::min(lo,p.bpm);hi=std::max(hi,p.bpm);}
    double center=(hi+lo)/2.,extent=std::max(20.,(hi-lo)*.76);
    d.floor=std::max(30.,10.*std::floor((center-extent)/10));
    d.ceiling=std::min(320.,10.*std::ceil((center+extent)/10));
    double limit=std::max({doc.quarter(doc.duration()),d.cue+4.,d.marks.back().beat+4.,32.});
    d.origin=0;d.span=std::ceil(limit/4.)*4.;
}
void Studio::tempoZoom(double factor,float pivot){
    auto& d=conductor;
    double span=clamp(d.span*factor,1.,500000.);
    d.origin=clamp(d.origin+(d.span-span)*pivot,0.,std::max(0.,500000.-span));d.span=span;
}
void Studio::tempoSelect(int index,bool center){
    auto& d=conductor;
    d.index=clamp(index,0,int(d.marks.size())-1);
    auto& m=d.marks[d.index];
    d.cue=m.beat;
    if(center&&(d.cue<d.origin||d.cue>d.origin+d.span))
        d.origin=std::max(0.,d.cue-d.span*.5);
    d.scroll=clamp(d.scroll,d.index-3,d.index);
    if(cuePlay)transport.seek(d.timing.seconds(d.cue));
}
void Studio::tempoChange(bool group){
    auto& d=conductor;
    stopCue();d.warning.clear();
    if(group&&d.dragging)return;
    d.dragging=group;
    size_t maxUndo=clamp<size_t>(180000/std::max<size_t>(d.marks.size(),1),4,80);
    while(d.undo.size()>=maxUndo)d.undo.erase(d.undo.begin());
    d.undo.emplace_back(d.timing,d.index);d.redo.clear();
}
void Studio::tempoUpdate(){
    auto& d=conductor;
    try{
        d.marks.back().ramp=false;
        d.timing=Timebase::build(d.marks);
        auto& m=d.marks[d.index];
        if(m.bpm<d.floor)d.floor=std::max(30.,std::floor(m.bpm/10.)*10-10);
        if(m.bpm>d.ceiling)d.ceiling=std::min(320.,std::ceil(m.bpm/10.)*10+10);
        d.cue=m.beat;d.warning.clear();
    }catch(const std::exception& e){
        d.warning=e.what();
        d.marks=d.timing.tempoPoints();tempoSelect(d.index);
    }
}
void Studio::tempoInsert(double q,double bpm){
    auto& d=conductor;
    q=clamp(q,0.,500000.);
    auto it=std::lower_bound(d.marks.begin(),d.marks.end(),q-.0000001,[](auto& p,double b){return p.beat<b;});
    int index=int(it-d.marks.begin());
    if(it!=d.marks.end()&&std::abs(it->beat-q)<.0000001){tempoSelect(index);return;}
    if(d.marks.size()>=Timebase::maxTempoPoints){
        d.warning=tr("Достигнут предел точек","Maximum number of points reached");return;
    }
    bool ramp=it!=d.marks.end()&&it!=d.marks.begin()&&(it-1)->ramp;
    tempoChange();
    d.marks.insert(it,{q,clamp(bpm,30.,320.),{0,0},ramp});
    d.index=index;tempoUpdate();tempoSelect(index);
}
void Studio::tempoRemove(){
    auto& d=conductor;
    if(d.index<1)return;
    tempoChange();d.marks.erase(d.marks.begin()+d.index);
    d.index=std::min(d.index,int(d.marks.size())-1);
    tempoUpdate();tempoSelect(d.index);
}
void Studio::tempoUndo(bool redo){
    auto& d=conductor;
    auto& from=redo?d.redo:d.undo;auto& to=redo?d.undo:d.redo;
    if(from.empty())return;
    stopCue();d.dragging=false;d.warning.clear();drag={};
    to.emplace_back(d.timing,d.index);
    auto [time,index]=std::move(from.back());from.pop_back();
    d.timing=std::move(time);d.marks=d.timing.tempoPoints();
    tempoSelect(index);tempoUpdate();
}
void Studio::tempoSource(){
    auto* c=current();if(!c)return;
    auto& d=conductor;
    try{
        auto map=warpLeader(doc,*c);
        tempoChange();
        d.timing=std::move(map);d.marks=d.timing.tempoPoints();
        auto q=doc.quarter(c->start);
        tempoSelect(d.timing.tempoMap?int(d.timing.tempoMap->indexQuarter(q)):0);tempoFit();
    }catch(const std::exception& e){d.warning=e.what();}
}
void Studio::tempoCommit(bool preview){
    if(cuePlay){stopCue();if(preview)return;}
    if(!preview&&doc.sameTiming(conductor.timing)){close();return;}
    auto d=std::move(conductor);
    auto title=preview?tr("Готовлю прослушивание","Preparing preview"):tr("Пересчитываю карту темпа","Applying tempo map");
    job(title,[this,d=std::move(d),preview,p=doc](const Progress& cb)mutable->Action{
        try{
            auto policy=d.move;policy.temporary=preview;
            conformTempo(p,d.timing,policy,paths,preview?paths.cache/"Warp":paths.data/"Processed",cb);
            if(preview){
                return [this,d=std::move(d),p=std::move(p)]()mutable{
                    conductor=std::move(d);show(Window::Conductor);
                    Monitor listen;listen.metronome=conductor.previewClick;
                    listen.gainDb=monitor.gainDb;listen.dim=monitor.dim;listen.mute=monitor.mute;
                    auto at=p.seconds(conductor.cue);
                    p.loop=false;
                    transport.publish(p,listen);graphDirty=true;pauseAt=edit.cursor;cuePlay=true;
                    transport.play(at,true);
                };
            }
            return [this,p=std::move(p)]()mutable{
                rememberChange(tr("Карта темпа","Tempo map"));
                edit.cursor=doc.convert(edit.cursor,p);
                if(edit.range()){edit.a=doc.convert(edit.a,p);edit.b=doc.convert(edit.b,p);}
                pauseAt=cursor=edit.cursor;
                scenePlan.clear();monitor.session.clear();liveRun=false;
                doc=std::move(p);waves.clear();miniatures.clear();normalizeSelection();
                if(autoFit)fit();
                message(tr("Карта темпа применена","Tempo map applied"));
            };
        }catch(const Cancelled&){d.warning=tr("Отменено","Cancelled");}
        catch(const std::exception& e){d.warning=e.what();}
        return [this,d=std::move(d)]()mutable{
            conductor=std::move(d);show(Window::Conductor);
        };
    });
}
}
