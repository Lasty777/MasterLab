#include "studio.hpp"

namespace ml::ui {
void Studio::overview(R r,float side){
    auto& n=navigator;
    auto& hist=n.history;
    box(r,pal.head);box(r.top(1),pal.line);
    const float cell=std::min(30.f,(side-17)/6);
    auto buttonAt=[&](int i){return R{r.x+6+i*cell+(i>=2?5:0),r.cy()-12,cell-2,24};};
    if(icon(buttonAt(0),ic::Undo2,tr("Предыдущий вид · X","Previous view · X"),false,hist.back.empty()?pal.faint:pal.text,14))stepView();
    if(icon(buttonAt(1),ic::Redo2,tr("Следующий вид · Shift + X","Next view · Shift + X"),false,hist.next.empty()?pal.faint:pal.text,14))stepView(true);
    box({r.x+6+2*cell+1,r.cy()-7,1,14},pal.border);
    for(int k=0;k<4;++k){
        auto b=buttonAt(k+2);
        auto& mark=hist.marks[k];
        bool has=mark.length>0;
        string tip=has?timecode(mark.start)+" – "+timecode(mark.start+mark.length)+tr("    Shift — заменить    ПКМ — очистить","    Shift to replace    Right click to clear"):
            tr("Запомнить вид","Save current view");
        if(button(b,nullptr,std::to_string(k+1),has?mark.same(currentView())?Active:Fill:Plain,tip,12,has?pal.accent:pal.muted)){
            if(!has||shift)mark=currentView();
            else{hist.save(currentView());setView(mark);}
        }
        if(context(b))mark={};
    }
    const R strip{laneArea.x,r.y+4,laneArea.w,r.h-7};
    using Part=ArrangementNavigator::Part;
    const double extent=active(609)?n.extent:std::max({.005,doc.duration()*1.04,span+viewStart});
    auto xOf=[&](double t){return strip.x+float(t/extent)*strip.w;};
    const double at=extent*strip.nx(mouse.x);
    float left=xOf(viewStart),right=xOf(viewStart+span);
    if(hot(strip)&&!drag.key){
        const bool inside=mouse.x>=left&&mouse.x<=right;
        float a=std::abs(mouse.x-left),b=std::abs(mouse.x-right);
        bool edge=std::min(a,b)<=5&&(right-left>13||!inside);
        auto part=shift?Part::Region:edge?(a<b?Part::Start:Part::End):Part::Pan;
        pointer(shift?ImGuiMouseCursor_ResizeAll:edge?ImGuiMouseCursor_ResizeEW:ImGuiMouseCursor_Hand);
        hint(strip,timecode(at)+tr("    ↔ сдвиг    ↕ масштаб    Shift — область    2× — курсор",
            "    Drag to pan and zoom    Shift to frame    Double click to seek"));
        if(rightClick)overviewMenu({mouse.x,mouse.y,1,1});
        else if(wheel){
            hist.save(currentView(),clock);
            auto view=currentView();
            view.anchor(at,inside?(at-viewStart)/span:.5,span*std::pow(.74,wheel),extent);
            setView(view);wheel=0;
        }else if(dbl||(pressed&&ctrl)){
            seek(at);
            if(!inside){hist.save(currentView());auto v=currentView();v.anchor(at,.5,span,extent);setView(v);}
        }else if(startDrag(609,0)){
            n.old=currentView();n.extent=extent;n.from=at;n.part=part;
            n.changed=n.moved=false;
        }
    }
    if(active(609)&&live){
        n.moved=n.moved||std::hypot(mouse.x-drag.from.x,mouse.y-drag.from.y)>=3;
        bool outside=n.from<n.old.start||n.from>n.old.start+n.old.length;
        if((n.part==Part::Region?released&&std::abs(mouse.x-drag.from.x)>2:n.moved||outside)){
            if(!n.changed){hist.save(n.old);n.changed=true;}
            setView(n.move(at,mouse.y-drag.from.y));
        }
    }
    left=xOf(viewStart);right=xOf(viewStart+span);
    box(strip,pal.graph,3);
    const int nx=clamp(int(strip.w),16,1536);
    const int ny=clamp(int((strip.h-4)/4),1,std::min(9,int(doc.tracks.size())));
    // While moving a clip, refresh once on release instead of redrawing the
    // entire session at every mouse position.
    if(!active(603)||n.bins.empty())overviewBins(nx,ny,extent);
    clip(strip);
    float dx=strip.w/n.nx,dy=(strip.h-4)/n.ny;
    for(int j=0;j<n.ny;++j){
        auto* bin=n.bins.data()+j*n.nx;
        float y=strip.y+2+j*dy;
        int i=0;
        while(i<n.nx){
            auto& start=bin[i];
            if(start.color<0){++i;continue;}
            C tint=start.color==8?pal.red:colors[start.color];
            bool wave=dy>=5&&start.color!=8;
            int k=i+1;
            while(k<n.nx&&bin[k].color==start.color&&!bin[k].edge&&bin[k].muted==start.muted)++k;
            float x=std::round(strip.x+i*dx);
            float w=std::max(1.f,std::round(strip.x+k*dx)-x-(k-i>=4?1:0));
            box({x,y,w,dy-1},alpha(tint,start.muted?58:wave?90:182),dy>7?2:0);
            if(wave&&!start.muted){
                for(int p=i;p<k;++p){
                    float h=std::round(bin[p].peak*(dy-2));
                    float x1=std::round(strip.x+p*dx);
                    if(h>=1&&x1<x+w)
                        box({x1,std::round(y+(dy-h-1)*.5f),std::min(x+w-x1,std::round(strip.x+(p+1)*dx)-x1),h},alpha(tint,205));
                }
            }
            i=k;
        }
    }
    if(edit.range()){
        float l=xOf(edit.a),h=xOf(edit.b);
        box({l,strip.y,h-l,strip.h},alpha(pal.blue,62));
    }
    for(auto& m:doc.markers)box({xOf(m.time),strip.y,1,strip.h},alpha(pal.gold,147));
    if(doc.loop)box({xOf(doc.loopStart),strip.y,xOf(doc.loopEnd)-xOf(doc.loopStart),2},pal.accent);
    box(strip.left(std::max(0.f,left-strip.x)),alpha(pal.shadow,132));
    box(strip.end(std::max(0.f,strip.right()-right)),alpha(pal.shadow,132));
    bool region=active(609)&&n.part==Part::Region&&!released;
    if(region){
        left=xOf(std::min(n.from,at));right=xOf(std::max(n.from,at));
        box({left,strip.y,right-left,strip.h},alpha(pal.mint,64));
    }
    C edge=active(609)?pal.mint:hot(strip)?pal.ink:pal.text;
    R visible{left,strip.y,std::max(1.f,right-left),strip.h};
    outline(visible,edge,2,1.3f);
    if(visible.w>=12)for(float x:{left+1,right-4})box({x,strip.cy()-5,3,10},edge,1);
    float playhead=std::round(xOf(cursor));
    box({playhead-1,strip.y,3,strip.h},alpha(pal.shadow,179));
    box({playhead,strip.y,1,strip.h},pal.ink);
    unclip();
}
}
