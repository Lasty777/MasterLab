#include "studio.hpp"

namespace ml::ui {
ArrangementView Studio::currentView()const{
    return {viewStart,span,laneScroll,laneH,autoFit,follow};
}
void Studio::setView(ArrangementView v){
    if(!(v.length>0))return;
    if(v.fit)fit();
    else{
        viewStart=std::max(0.,v.start);
        span=std::max(.005,v.length);
        autoFit=false;
    }
    follow=v.follow&&prefs.follow;
    laneH=clamp(v.height,56.f,210.f);
    laneScroll=std::max(0,v.first);
}
bool Studio::overviewOpen(float height)const{
    if(!prefs.navigator||height<124)return false;
    return prefs.navigator==2||active(609)||(height>=217&&(height>=380||span<doc.duration()*.98));
}
void Studio::toggleOverview(){
    if(session||expand){session=expand=false;prefs.navigator=2;return;}
    prefs.navigator=navigator.visible?0:2;
}
void Studio::showRegion(){
    double a=edit.a,b=edit.b;
    int first=laneScroll;
    if(!edit.range()){
        if(doc.loop&&doc.loopEnd>doc.loopStart){a=doc.loopStart;b=doc.loopEnd;}
        else{
            b=0;
            for(int i=0;i<int(doc.tracks.size());++i)for(auto& c:doc.tracks[i].clips){
                if(c.sessionOnly||!edit.selected(c.id))continue;
                if(b<=0){a=c.start;first=i;}
                a=std::min(a,c.start);b=std::max(b,c.end());
            }
        }
    }else if(!edit.allRows)first=rowsFor(doc,edit).first;
    if(!(b>a)){message(tr("Сначала выделите диапазон или клип","Select a range or clip first"));return;}
    auto v=currentView();navigator.history.save(v);
    session=expand=false;v.first=std::max(0,first);
    v.region(a,b,std::max({.04,b*1.04,doc.duration()*1.04}),.035);
    setView(v);
}
void Studio::stepView(bool forward){
    setView(navigator.history.step(currentView(),forward));
}
void Studio::overviewMenu(R r){
    Choices choices;
    choices.emplace_back(Text{"Обзор при увеличении","Auto overview"},[this]{prefs.navigator=1;},ic::PanelBottom,"",prefs.navigator==1);
    choices.emplace_back(Text{"Всегда показывать","Always show"},[this]{prefs.navigator=2;},nullptr,"",prefs.navigator==2);
    choices.emplace_back(Text{"Скрыть обзор","Hide overview"},[this]{prefs.navigator=0;},nullptr,"",!prefs.navigator);
    choices.emplace_back();
    choices.emplace_back(Text{"К выделению или циклу","Selection or loop"},[this]{showRegion();},ic::ScanLine,"Z");
    choices.emplace_back(Text{"Весь проект","Fit project"},[this]{navigator.history.save(currentView());fit();},ic::Maximize2,"F");
    choices.emplace_back(Text{"Предыдущий вид","Previous view"},[this]{stepView();},ic::Undo2,"X",false,navigator.history.back.empty());
    choices.emplace_back(Text{"Следующий вид","Next view"},[this]{stepView(true);},ic::Redo2,"Shift X",false,navigator.history.next.empty());
    choices.emplace_back();
    choices.emplace_back(Text{"Очистить виды 1–4","Clear views 1–4"},[this]{navigator.history.marks={};},ic::Eraser);
    pop(std::move(choices),r,251);
}
void Studio::overviewBins(int x,int y,double extent){
    auto& n=navigator;
    if(n.nx==x&&n.ny==y&&n.cacheTime==extent&&n.version==revision)return;
    n.bins.assign(size_t(x*y),{});
    n.cacheTime=extent;n.nx=x;n.ny=y;n.version=revision;
    const int tracks=int(doc.tracks.size());
    const double scale=x/extent;
    // The full overview has a bounded number of columns and rows, independent
    // of project length. Group dense tracks into the same row.
    int budget=std::max(65536,x*y*4);
    for(int row=0;row<tracks;++row){
        auto& t=doc.tracks[row];
        auto* bin=n.bins.data()+(row*y/tracks)*x;
        for(auto& c:t.clips){
            if(c.sessionOnly||c.start>=extent||c.duration<=0)continue;
            int first=clamp(int(c.start*scale),0,x-1);
            int last=clamp(int(std::ceil(c.end()*scale)),first+1,x);
            const int color=c.midi||c.src?(t.color&7):8;
            const bool muted=c.muted||t.mute;
            for(int i=first;i<last;++i){
                auto& b=bin[i];
                // For overlapped clips, keep the strongest visible source.
                if(b.color>=0&&!b.muted&&(muted||(b.peak>=1&&i!=first)))continue;
                float amplitude=.62f;
                if(c.src&&budget>0){
                    --budget;
                    double a=c.sourceAt(clamp(i/scale-c.start,0.,c.duration));
                    double z=c.sourceAt(clamp((i+1)/scale-c.start,0.,c.duration));
                    if(a>z)std::swap(a,z);
                    auto p=c.src->overview(int64_t(a*c.src->rate),int64_t(std::ceil(z*c.src->rate)));
                    amplitude=std::sqrt(clamp(std::max(-p.lo,p.hi)*1.25f,0.f,1.f));
                }
                if(b.color<0||(!muted&&b.muted)||amplitude>b.peak)
                    b={amplitude,color,i==first,muted};
                if(i==first)b.edge=true;
            }
        }
    }
}
}
