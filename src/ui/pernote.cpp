#include "studio.hpp"
#include <numeric>
namespace ml::ui {
void Studio::openExpression(Id note){
    auto* c=current();auto* t=track();
    if(!c||!c->midi||!t||c->notes.empty()){
        message(tr("Выберите MIDI-клип с нотами","Select a MIDI clip containing notes"));return;
    }
    if(t->frozen){message(tr("Сначала разморозьте дорожку","Unfreeze the track first"));return;}
    if(recording())return;
    if(transport.playing())pause();
    panic();
    auto& d=fingersEdit;d={};d.clip=c->id;
    d.order.resize(c->notes.size());std::iota(d.order.begin(),d.order.end(),0);
    std::stable_sort(d.order.begin(),d.order.end(),[&](int a,int b){
        auto& i=c->notes[a];auto& j=c->notes[b];
        return i.beat==j.beat?i.key>j.key:i.beat<j.beat;
    });
    int focus=-1;
    auto wanted=note?note:selectedNote;
    for(int i:d.order){
        if(selectedNotes.contains(c->notes[i].id)){
            ++d.linked;
            if(focus<0)focus=i;
        }
        if(c->notes[i].id==wanted)focus=i;
    }
    mpe::Plan plan;plan.build(*t,doc,true);d.overflow=plan.overflow;
    d.arp=!t->bypass&&std::any_of(t->fx.begin(),t->fx.end(),[](auto& f){return f.type==Fx::Arp&&f.enabled;});
    expressionSelect(focus<0?d.order.front():focus);
    show(Window::Expression);
}
void Studio::expressionSave(){
    auto& d=fingersEdit;auto* c=current();
    if(d.focus<0||!c||d.focus>=int(c->notes.size()))return;
    auto& n=c->notes[d.focus];
    if(int(d.item.velocity)==n.velocity&&int(d.item.release)==n.release&&
       (n.gesture?d.item.motion==*n.gesture:d.item.motion.empty()))d.edits.erase(d.focus);
    else d.edits[d.focus]=d.item;
}
void Studio::expressionSelect(int index){
    auto& d=fingersEdit;auto* c=current();
    if(!c||index<0||index>=int(c->notes.size()))return;
    bool listen=cuePlay;stopCue();expressionSave();
    d.focus=index;
    d.row=int(std::find(d.order.begin(),d.order.end(),index)-d.order.begin());
    if(d.row<d.list||d.row>=d.list+7)d.list=std::max(0,d.row-3);
    auto& n=c->notes[index];
    d.item={};
    if(auto it=d.edits.find(index);it!=d.edits.end())d.item=it->second;
    else{
        if(n.gesture)d.item.motion=*n.gesture;
        d.item.velocity=float(n.velocity);d.item.release=float(n.release);
    }
    float span=0;
    for(auto& p:d.item.motion.lines[mpe::Pitch])span=std::max(span,std::abs(p.value));
    if(span>0){d.zoom=0;for(auto factor:{1,2,6,12,24})if(span>factor)++d.zoom;}
    d.comment.clear();d.tracking=d.painting=d.bending=false;
    expressionPoint(d.axis,0);
    if(listen)expressionPlay(true);
}
void Studio::expressionPoint(int axis,int pt){
    auto& d=fingersEdit;d.axis=axis;
    auto& line=d.item.motion.lines[axis];
    d.point=pt>=0&&pt<int(line.size())?pt:-1;
    if(d.point<0){d.phase=d.bend=0;d.value=mpe::centre(axis);return;}
    auto& p=line[pt];d.phase=float(p.phase*100);d.value=p.value;d.bend=p.bend*100;
}
void Studio::expressionTouch(bool once){
    auto& d=fingersEdit;
    if(once&&d.tracking)return;
    d.tracking=once;
    if(d.past.size()>=80)d.past.erase(d.past.begin());
    d.past.push_back({d.focus,d.item});d.future.clear();d.comment.clear();
    stopCue();
}
void Studio::expressionUndo(bool redo){
    auto& d=fingersEdit;
    auto& from=redo?d.future:d.past;auto& to=redo?d.past:d.future;
    if(from.empty())return;
    stopCue();
    auto action=std::move(from.back());from.pop_back();
    if(action.index!=d.focus)expressionSelect(action.index);
    to.push_back({d.focus,std::move(d.item)});d.item=std::move(action.item);
    expressionPoint(d.axis,0);d.tracking=false;d.comment.clear();
}
void Studio::expressionShape(int index){
    auto& d=fingersEdit;
    expressionTouch();
    auto& points=d.item.motion.lines[d.axis];points.clear();
    bool pitch=d.axis==mpe::Pitch;
    float base=mpe::centre(d.axis),extent=pitch?std::array{1.f,2.f,6.f,12.f,24.f,48.f}[d.zoom]:127.f;
    float a=pitch?-extent*.7f:0,b=pitch?extent*.7f:127;
    if(index==0)points={{0,base},{1,base}};
    else if(index==1)points={{0,a,-.25f},{1,b}};
    else if(index==2)points={{0,b,.3f},{1,a}};
    else if(index==3)points={{0,base,-.32f},{.4,b,.12f},{1,base}};
    else if(index==4)points={{0,base},{.7,base,-.35f},{.91,b,.15f},{1,b}};
    else if(index==5){
        for(int i=0;i<=96;++i){
            auto u=i/96.;
            auto depth=float(std::min(1.,u*4.))*std::min(pitch?.24f:47.f,extent*.6f);
            points.push_back({u,(pitch?0.f:64.f)+depth*float(std::sin(u*12*pi))});
        }
    }else if(index==6)points={{0,b,.35f},{.18,base},{1,base}};
    expressionPoint(d.axis,0);
}
void Studio::expressionWrite(Clip& copy){
    auto& d=fingersEdit;expressionSave();
    if(d.edits.empty()&&!d.all)return;
    auto& list=copy.notes.edit();
    for(auto& [slot,item]:d.edits)if(slot<int(list.size())){
        auto& n=list[slot];
        mpe::replace(n,item.motion);n.velocity=clamp(int(std::lround(item.velocity)),1,127);
        n.release=uint8_t(clamp(int(std::lround(item.release)),0,127));
    }
    if(d.all){
        auto gesture=list[d.focus].gesture;
        for(auto& n:list)if(selectedNotes.contains(n.id))n.gesture=gesture;
    }
}
void Studio::expressionPlay(bool toggle){
    auto& d=fingersEdit;auto* c=current();auto* t=track();
    bool playing=cuePlay;
    stopCue();
    if(playing==toggle||!c||!t||d.focus<0||c->id!=d.clip)return;
    Project test=doc;Track chosen=*t;chosen.clips.clear();
    chosen.mute=chosen.solo=false;chosen.midiOut.hardwareOnly=false;
    auto clip=*c;
    if(!d.before)expressionWrite(clip);
    auto n=clip.notes[d.focus];
    double beats=std::max(n.beat+n.length,doc.spanBeats(c->start,c->duration));
    if(d.solo){
        beats=std::max(n.length+.25,.5);
        static_cast<Timebase&>(test)=doc.window(doc.advance(c->start,n.beat),beats);
        n.beat=0;n.muted=false;n.chance=1;n.deviation=0;
        clip.notes={n};clip.controllers.clear();
    }else static_cast<Timebase&>(test)=doc.window(c->start,beats);
    d.head=test.seconds(n.beat);d.tail=test.seconds(n.beat+n.length);
    clip.start=0;clip.muted=clip.sessionOnly=false;
    clip.duration=test.loopEnd=test.seconds(beats);
    test.loop=true;test.loopStart=0;test.master.mute=false;
    chosen.clips.push_back(std::move(clip));
    for(auto& group:test.groups)group.solo=group.mute=false;
    test.tracks.clear();test.tracks.push_back(std::move(chosen));
    Monitor listen;listen.gainDb=monitor.gainDb;listen.dim=monitor.dim;listen.mute=monitor.mute;
    transport.publish(test,listen);
    pauseAt=edit.cursor;cuePlay=graphDirty=true;transport.play(0);
}
void Studio::expressionCommit(){
    auto& d=fingersEdit;auto* c=current();auto* t=track();
    if(c&&c->id==d.clip&&t&&!t->frozen&&d.focus>=0){
        auto copy=*c;expressionWrite(copy);
        if(c->notes!=copy.notes){
            rememberChange(tr("Выразительность нот","Note expression"));c->notes=std::move(copy.notes);
            graphDirty=true;
        }
        selectedNote=c->notes[d.focus].id;
        if(!d.all&&!selectedNotes.contains(selectedNote))selectedNotes={selectedNote};
        notesVisible=true;
    }
    close();
}
}
