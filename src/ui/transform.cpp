#include "studio.hpp"

namespace ml::ui {
void Studio::openTransform(Transform mode){
    auto* c=current();auto* t=track();
    if(!c||!c->midi||!t){
        message(tr("Выберите MIDI-клип и нажмите Ctrl + P","Select a MIDI clip and press Ctrl + P"));return;
    }
    if(t->frozen){message(tr("Сначала разморозьте дорожку","Unfreeze the track first"));return;}
    if(recorder.active()||recordMidi||recordingSession)return;
    if(transport.playing())pause();
    transform={};auto& d=transform;
    d.clip=c->id;d.spec.key=doc.key;d.spec.division=rollGrid;d.spec.select(mode);
    d.all=selectedNotes.empty()||std::none_of(c->notes.begin(),c->notes.end(),[&](auto& n){return selectedNotes.contains(n.id);});
    for(auto& n:c->notes)(d.all||selectedNotes.contains(n.id)?d.before:d.other).push_back(n);
    show(Window::Transform);
}
void Studio::transformSource(Id id){
    auto [t,c]=doc.find(id);
    if(!t||!c)return;
    auto& d=transform;
    if(d.listen){stopCue();d.listen=false;}
    d.dirty=true;d.source=id;d.grooveName=t->name+" / "+c->name;d.groove.clear();
    if(c->midi){d.groove=c->notes;return;}
    auto state=std::move(d);
    job(tr("Извлекаю грув","Extracting groove"),[this,d=std::move(state),clip=*c,tempo=Timebase(doc)](const Progress& cb)mutable->Action{
        try{
            Rhythm pattern=detectRhythm(clip,cb);
            d.groove=notesForHits(pattern,tempo,36,clip.start);
            // Peak of the first 32 milliseconds encodes the relative accent.
            const auto& src=*clip.src;
            float peak=.001f;
            vector<float> accents;
            for(double time:pattern.hits){
                auto a=frames(clip.sourceAt(time),src.rate);
                auto b=frames(clip.sourceAt(std::min(clip.duration,time+.032)),src.rate);
                if(a>b)std::swap(a,b);
                auto level=src.overview(a,b+1);
                accents.push_back(std::max(std::abs(level.lo),std::abs(level.hi)));
                peak=std::max(peak,accents.back());
            }
            for(size_t i=0;i<d.groove.size();++i)d.groove[i].velocity=int(std::round(20+107*std::sqrt(accents[i]/peak)));
        }catch(const Cancelled&){d.source=0;d.grooveName.clear();d.groove.clear();}
        catch(const std::exception& e){d.source=0;d.grooveName=e.what();d.groove.clear();}
        return [this,d=std::move(d)]()mutable{
            if(!current()||current()->id!=d.clip)return;
            transform=std::move(d);show(Window::Transform);
        };
    });
}
void Studio::rebuildTransform(){
    auto& d=transform;
    if(!d.dirty&&d.built==d.spec)return;
    if(d.listen){stopCue();d.listen=false;}
    d.built=d.spec;d.dirty=false;d.after.clear();d.error.clear();
    try{
        if(d.spec.type==Transform::Groove&&d.groove.empty())
            d.error=tr("Выберите источник грува с нотами или атаками.","Choose a groove source with notes or transients.");
        else d.after=transformNotes(d.before,d.spec,d.groove);
    }catch(const std::exception& e){d.error=e.what();}
}
void Studio::listenTransform(bool original){
    auto& d=transform;
    bool same=d.listen&&d.original==original;
    if(d.listen){stopCue();d.listen=false;}
    if(same||!track()||!current())return;
    auto& notes=original?d.before:d.after;
    if(notes.empty())return;
    Project test=doc;
    Track chosen=*track();chosen.clips.clear();chosen.mute=chosen.solo=false;
    Clip clip=*current();clip.notes=notes;clip.sessionOnly=false;clip.muted=false;clip.start=0;
    double begin=1e9,end=0;
    for(auto& n:notes){begin=std::min(n.beat,begin);end=std::max(end,n.beat+n.length);}
    begin=std::floor(begin);end=std::ceil(end-.000001);
    for(auto& n:clip.notes.edit())n.beat-=begin;
    auto count=std::max(1.,end-begin);
    static_cast<Timebase&>(test)=doc.window(doc.advance(current()->start,begin),count);
    clip.duration=test.loopEnd=test.seconds(count);
    test.loop=true;test.loopStart=0;test.master.mute=false;
    for(auto& group:test.groups)group.solo=group.mute=false;
    chosen.clips.push_back(std::move(clip));
    test.tracks.clear();test.tracks.push_back(std::move(chosen));
    Monitor listen;listen.gainDb=monitor.gainDb;listen.dim=monitor.dim;listen.mute=monitor.mute;
    transport.publish(test,listen);
    pauseAt=edit.cursor;cuePlay=graphDirty=d.listen=true;d.original=original;
    transport.play(0);
}
void Studio::applyTransform(bool onlyKey){
    auto& d=transform;auto* c=current();auto* t=track();
    if(!c||!t||t->frozen||d.clip!=c->id)return;
    if(!onlyKey&&(d.after.empty()||!d.error.empty()))return;
    rememberChange(onlyKey?tr("Лад","Scale"):transformSpec(d.spec.type).title.get());
    doc.key=d.spec.key;
    if(!onlyKey){
        selectedNotes.clear();selectedNote=0;
        double end=0;
        for(auto& n:d.after){
            selectedNotes.insert(n.id);
            end=std::max(end,n.beat+n.length);
        }
        selectedNote=d.after.front().id;
        c->notes=std::move(d.other);
        auto& events=c->notes.edit();
        events.insert(events.end(),d.after.begin(),d.after.end());
        std::stable_sort(events.begin(),events.end(),[](auto& a,auto& b){return a.beat<b.beat;});
        c->duration=std::max(c->duration,doc.spanTime(c->start,end));
        if(edit.clip==c->id){baseKey=clamp(d.after.front().key-4,0,119);notesVisible=true;}
    }
    rollGrid=d.spec.division;
    close();tabId=Tab::Piano;
}
void Studio::transformPanel(R b){
    auto& d=transform;auto& r=d.spec;auto& key=r.key;
    if(!current()||current()->id!=d.clip){close();return;}
    R top=b.top(32);
    auto root=top.left(66);
    if(select(root,pitchName(key.root),tr("Тоника","Root"))){
        vector<string> names;for(int i=0;i<12;++i)names.emplace_back(pitchName(i));
        options(root,names,key.root,[this](int i){transform.spec.key.root=i;},95);
    }
    auto scale=top.sub(74,0,226,32);
    if(select(scale,scaleName(key.scale),tr("Лад проекта","Project scale"))){
        vector<string> names;for(int i=0;i<scaleCount;++i)names.emplace_back(scaleName(i));
        options(scale,names,key.scale,[this](int i){transform.spec.key.scale=i;},238);
    }
    auto option=[&](int i,const char* name,bool& active,const char* description){
        auto w=(top.w-318)/3;
        toggle(top.sub(324+i*w,0,w-17,32),name,active,description);
    };
    option(0,tr("Привязка","Snap to scale"),key.snap,tr("Привязывать новые ноты к ладу. Alt временно отключает привязку.","Snap new notes to scale. Hold Alt to bypass snapping."));
    option(1,tr("Свернуть","Fold"),key.fold,tr("Оставить ряды лада и занятые ноты","Keep scale rows and occupied pitches visible"));
    option(2,tr("Соседние","Ghost notes"),key.ghost,tr("Видеть ноты соседних дорожек за текущим клипом","Show overlapping notes on other tracks"));
    R body=b.sub(0,49,b.w,b.h-104);
    float nav=std::min(b.w*.226f,207.f);
    auto side=body.left(nav);auto main=body.end(body.w-nav-20);
    const int count=int(Transform::Count);
    float h=side.h/count;
    box(side,pal.graph,7);
    for(int i=0;i<count;++i){
        auto a=side.sub(3,i*h,side.w-6,h).pad(1,1.3f);
        auto action=Transform(i);
        bool selected=r.type==action;
        if(selected||hot(a))box(a,selected?alpha(pal.accent,35):pal.control,5);
        text(a.sub(12,0,25,a.h),fmt("%02d",i+1),12,selected?pal.accent:pal.faint,Mono);
        text(a.sub(41,0,a.w-46,a.h),transformSpec(action).title.get(),13.5f,selected?pal.accent:pal.text,Strong);
        if(hot(a))pointer();
        if(hit(a)){
            r.select(action);
            if(action==Transform::Chord&&!key.scale)r.style=3;
        }
    }
    auto& spec=transformSpec(r.type);
    R row=main.top(31);
    float remaining=row.right();
    auto take=[&](float w){remaining-=w+6;return R{remaining,row.y,w,row.h};};
    if(spec.random&&icon(take(33),ic::Dices,tr("Другой вариант","Reroll variation")))++r.seed;
    if(icon(take(33),ic::RotateCcw,tr("Сбросить параметры","Reset parameters")))r.select(r.type);
    if(spec.grid){
        auto step=take(86);
        if(select(step,fmt("1/%d",r.division*4),tr("Шаг сетки","Grid size"))){
            Choices opts;
            for(int i:{1,2,3,4,6,8,12,16})opts.emplace_back(fmt("1/%d",i*4),[this,i]{transform.spec.division=i;},nullptr,"",r.division==i);
            pop(std::move(opts),step,113);
        }
    }
    if(!spec.styles.empty()){
        auto style=take(std::min(222.f,(row.w-103)*.45f));
        if(select(style,spec.styles[r.style].get())){
            vector<string> names;for(auto& x:spec.styles)names.emplace_back(x.get());
            options(style,names,r.style,[this](int i){transform.spec.style=i;},205);
        }
    }
    if(r.type==Transform::Groove){
        auto source=take(std::min(283.f,(row.w-160)*.66f));
        if(select(source,d.grooveName.empty()?tr("Образец грува","Groove source"):d.grooveName,tr("Другой аудио- или MIDI-клип","Another audio or MIDI clip"))){
            Choices opts;
            for(auto& t:doc.tracks)for(auto& c:t.clips){
                if((c.midi&&c.notes.empty())||(!c.midi&&!c.src))continue;
                opts.emplace_back(t.name+" / "+c.name,[this,id=c.id]{transformSource(id);},c.midi?ic::Piano:ic::AudioWaveform,timecode(c.start,false),d.source==c.id);
            }
            if(!opts.empty())pop(std::move(opts),source,330);
        }
    }
    text(row.left(remaining-main.x-7),spec.title.get(),17,pal.ink,Strong);
    paragraph(main.sub(0,38,main.w,42),spec.summary.get(),13.5f,pal.muted);
    auto controls=main.foot(clamp(body.h*.23f,74.f,105.f));
    float spacing=std::min(controls.w/float(spec.args.size()),158.f);
    float x0=controls.cx()-float(spec.args.size())*spacing*.5f;
    for(int j=0;j<int(spec.args.size());++j){
        auto item=controls.sub(x0-controls.x+j*spacing,0,spacing-2,controls.h);
        if(knob(item,r.amount[j],spec.args[j],j==0?pal.accent:pal.mint,false))d.dirty=true;
    }
    rebuildTransform();
    auto chart=main.sub(0,82,main.w,controls.y-main.y-91);
    box(chart,pal.graph,6);outline(chart,pal.line,6);
    auto caption=chart.top(28).pad(10,0);
    text(caption.left(caption.w*.55f),fmt(tr("%s   %zu → %zu нот","%s   %zu → %zu notes"),d.all?tr("Клип","Clip"):tr("Выделено","Selected"),d.before.size(),d.after.size()),13,pal.text,Strong);
    text(caption.end(caption.w*.44f),tr("Контур — до    •    Заливка — после","Outline — original   •   Fill — result"),12,pal.muted,Regular,Right);
    R grid=chart.sub(42,32,chart.w-54,chart.h-43);
    int lo=127,hi=0;double start=1e9,end=0;
    for(auto* notes:{&d.before,&d.after})for(auto& n:*notes){
        lo=std::min(n.key,lo);hi=std::max(n.key,hi);
        start=std::min(n.beat,start);end=std::max(n.beat+n.length,end);
    }
    if(d.before.empty()){lo=56;hi=68;start=0;end=8;}
    lo=std::max(0,lo-1);hi=std::min(127,hi+1);
    float dy=grid.h/(hi-lo+1);
    start=std::floor(start);end=std::max(start+1.,std::ceil(end-.000001));
    auto x=[&](double beat){return grid.x+grid.w*float((beat-start)/(end-start));};
    auto y=[&](int k){return grid.y+dy*(hi-k);};
    for(int k=hi;k>=lo;--k){
        if(key.contains(k))box({grid.x,y(k),grid.w,std::max(1.f,dy-.8f)},alpha(pal.text,k%12==key.root?26:9));
        if(k%12==key.root&&dy*12>15)text({chart.x,y(k)+dy*.5f-7,37,14},noteName(k),10.5f,pal.muted,Mono,Right);
    }
    double tick=1./r.division;
    while(grid.w*tick/(end-start)<12)tick*=2;
    for(double t=start;t<end;t+=tick){
        auto px=x(t);bool bar=std::abs(std::remainder(t,4.))<1e-5;
        line(px,grid.y,px,grid.bottom(),bar?pal.border:pal.line);
    }
    auto draw=[&](const vector<Note>& notes,bool after){
        // Keep a long selection responsive while previewing a large repeat count.
        size_t stride=1+notes.size()/6000;
        for(size_t i=0;i<notes.size();i+=stride){
            auto& n=notes[i];
            R note{x(n.beat),y(n.key)+.5f,std::max(2.f,x(n.beat+n.length)-x(n.beat)-1),std::max(1.7f,dy-1)};
            if(after)box(note,alpha(n.muted?pal.muted:pal.mint,int((90+1.24*n.velocity)*(.26+.74*n.chance))),1.6f);
            else outline(note,alpha(pal.accent,187),1.6f);
        }
    };
    draw(d.before,false);draw(d.after,true);
    if(d.listen&&cuePlay&&transport.playing()){
        const auto& notes=d.original?d.before:d.after;
        double first=1e9;
        for(auto& n:notes)first=std::min(first,n.beat);
        float px=x(std::floor(first)+doc.spanBeats(doc.advance(current()->start,std::floor(first)),transport.position()));
        if(px<=grid.right())line(px,grid.y,px,grid.bottom(),pal.ink,1.5f);
    }
    if(!d.error.empty()){
        box(chart.inset(1),alpha(pal.graph,216),6);
        text(chart.pad(11,0),d.error,14,pal.gold,Strong,Center);
    }
    auto footer=b.foot(37);
    line(b.x,footer.y-9,b.right(),footer.y-9,pal.line);
    bool active=d.listen&&cuePlay&&transport.playing();
    bool can=!d.after.empty()&&d.error.empty();
    auto audition=[&](R part,bool before){
        bool on=active&&before==d.original;
        bool allowed=before?!d.before.empty():can;
        if(button(part,on?ic::Square:ic::Play,before?tr("До","Before"):tr("После","After"),!allowed?Disabled:on?Active:Fill))
            listenTransform(before);
    };
    audition(footer.left(114),true);audition(footer.sub(121,0,117,37),false);
    auto apply=footer.end(177);
    if(button(apply.shift(-200).left(193),ic::Piano,tr("Только сетка","Grid settings only"),Fill,tr("Сохранить лад и настройки вида без изменения нот","Keep scale and display settings without changing notes"))){applyTransform(true);return;}
    if(button(apply,ic::Check,tr("Применить","Apply"),can?Primary:Disabled)){applyTransform();return;}
    if(live&&!nextFocus&&ImGui::IsKeyPressed(ImGuiKey_Space,false)&&can)listenTransform(false);
}
}
