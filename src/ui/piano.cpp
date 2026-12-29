#include "studio.hpp"
namespace ml::ui {
void Studio::roll(R r){
    r=r.pad(9,6);
    if(noNotes(r,false))return;
    auto& t=*track();auto& c=*current();
    if(pressed&&live)notesVisible=over(r);
    noteHeader(r.top(28),t,c,false);
    float h=clamp(r.h*.158f,42.f,91.f);
    auto g=r.sub(74,58,r.w-85,r.h-69-h);
    pianoArea=g;
    bool editable=live&&!t.frozen;
    double beats=std::max(.125,doc.spanBeats(c.start,c.duration)),step=1./rollGrid;
    const auto& scale=doc.key;
    std::array<int,128> rowFor{},keyFor{};
    const auto& index=notesFor(c);
    const auto& used=index.keys;
    int count=0;
    for(int key=0;key<128;++key){
        rowFor[key]=count;
        if(!scale.fold||!scale.scale||scale.contains(key)||used[key])keyFor[count++]=key;
    }
    int rows=clamp(int(g.h/noteHeight),5,count);
    int low=clamp(rowFor[clamp(baseKey,0,127)],0,count-rows);
    if(hot(r.foot(r.h-35))&&wheel){
        if(ctrl){
            double t=g.nx(mouse.x)*beats/zoomPiano+pianoStart;
            zoomPiano=clamp(zoomPiano*std::pow(1.3f,wheel),.25f,std::max(80.f,float(beats/(2*step))));
            pianoStart=t-g.nx(mouse.x)*beats/zoomPiano;
        }else if(shift)pianoStart-=wheel*beats*.11/zoomPiano;
        else low=clamp(low+int(std::round(wheel*3)),0,count-rows);
        wheel=0;
    }
    baseKey=keyFor[low];
    float dy=g.h/rows;
    double span=std::max(2*step,beats/zoomPiano);
    pianoStart=clamp(pianoStart,0.,std::max(0.,beats-span));
    auto x=[&](double beat){return g.x+g.w*float((beat-pianoStart)/span);};
    auto y=[&](int key){return g.bottom()-dy*(rowFor[clamp(key,0,127)]-low+1);};
    auto at=[&](float x){return pianoStart+g.nx(x)*span;};
    auto pitch=[&](float v){return keyFor[clamp(low+int((g.bottom()-v)/dy),0,count-1)];};
    auto fitPitch=[&](int key){return scale.snap&&!alt?scale.nearest(key):clamp(key,0,127);};
    auto snap=[&](double v,bool floor=false){return alt?std::max(0.,v):std::max(0.,(floor?std::floor(v/step):std::round(v/step))*step);};
    const C tint=colors[t.color%8];
    R velocity{g.x,g.bottom()+4,g.w,h-5};
    R more{r.x,g.bottom()+4,70,h-5};
    R ruler{g.x,g.y-20,g.w,20};
    box({r.x,g.y-20,r.w,r.h-38},pal.graph,5);
    int top=keyFor[low+rows-1];
    if(button({r.x+1,g.y-21,70,20},nullptr,scale.scale?scale.name(true):tr("Лад","Scale"),scale.scale?Active:Fill,tr("Лад и инструменты MIDI · Ctrl + P","Scale and MIDI tools · Ctrl + P"),12))openTransform(Transform::Scale);
    for(int row=low+rows-1;row>=low;--row){
        int keyIndex=keyFor[row];
        int pc=keyIndex%12;
        bool black=pc==1||pc==3||pc==6||pc==8||pc==10;
        float pos=y(keyIndex);
        R keyRow{r.x+2,pos,69,dy-1};
        bool hover=hot(keyRow);
        C back=black?pal.graph:pal.panel;
        if(scale.scale){
            if(!scale.contains(keyIndex))back=pal.base;
            else back=blend(back,tint,pc==scale.root?.165f:.046f);
        }
        box({g.x,pos,g.w,dy-1},back);
        if(pc==(scale.scale?scale.root:0))line(g.x,pos+dy-1,g.right(),pos+dy-1,scale.scale?alpha(tint,141):pal.border);
        bool played=noteStart.contains(keyIndex)||memberHeld(keyIndex);
        box(keyRow,hover||played?tint:black?pal.control:pal.text,2);
        if(scale.scale&&scale.contains(keyIndex))box(keyRow.left(pc==scale.root?7.f:3.f),tint,1);
        if(!black||hover||scale.scale)text(keyRow.pad(7,0),noteName(keyIndex),11.5f,black&&!played&&!hover?pal.text:pal.base,Mono,Right);
        if(hover){
            pointer();
            if(down&&!drag.key&&lastKey!=keyIndex){
                if(lastKey>=0)key(lastKey,0);
                monitor.armed=t.id;graphDirty=true;key(keyIndex,int(noteVelocity));lastKey=keyIndex;
            }
        }
    }
    clip({g.x,ruler.y,g.w,g.h+20+h});
    float widthPerStep=float(g.w*step/span);
    double tick=step;
    while(g.w*tick/span<6)tick*=2;
    float lastLabel=g.x-65;
    for(double beat=std::floor(pianoStart/tick)*tick;beat<=pianoStart+span;beat+=tick){
        float px=std::round(x(beat));
        auto q=doc.quarter(c.start)+beat;auto label=doc.barAt(q);
        bool bar=std::abs(q-label.start)<1e-6;
        bool strong=bar||std::abs(std::remainder(q-label.start,label.meter.unit()))<1e-6;
        line(px,g.y,px,velocity.bottom(),bar?pal.faint:strong?pal.border:alpha(pal.line,145));
        if((bar||(strong&&g.w*label.meter.unit()/span>55))&&px>=lastLabel+59){
            text({px+5,g.y-19,57,17},label.text(q),11.5f,pal.muted,Mono);
            lastLabel=px;
        }
    }
    if(x(beats)<g.right())box({x(beats),g.y,g.right()-x(beats),g.h},alpha(pal.base,146));
    if(hit(ruler)){pianoCursor=snap(at(mouse.x));seek(doc.advance(c.start,pianoCursor));}
    if(hot(g))box({g.x,y(pitch(mouse.y)),g.w,dy},alpha(tint,18));
    if(scale.ghost){
        for(auto& other:doc.tracks)if(other.id!=t.id&&!other.mute)for(auto& part:other.clips){
            if(!part.midi||part.muted||part.sessionOnly||part.end()<=c.start||part.start>=c.end())continue;
            double offset=doc.between(c.start,part.start);
            if(offset>=pianoStart+span||offset+doc.spanBeats(part.start,part.duration)<=pianoStart)continue;
            notesFor(part).visit(pianoStart-offset,pianoStart+span-offset,[&](const Note& n){
                if(n.muted||n.key<baseKey||n.key>top||keyFor[rowFor[n.key]]!=n.key)return;
                double from=n.beat+offset,to=std::min(n.beat+n.length,doc.spanBeats(part.start,part.duration))+offset;
                if(to<=pianoStart||from>=pianoStart+span||from>=to)return;
                R bar{x(from),y(n.key)+2,std::max(2.f,x(to)-x(from)-1),dy-4};
                box(bar,alpha(colors[other.color%8],37),2);
                if(bar.w>3)outline(bar,alpha(colors[other.color%8],123),2);
            });
        }
    }
    const Note* hovered=nullptr;bool edge=false;
    const auto valueFor=[&](const Note& n){
        if(midiLane==-2)return 127+int(n.deviation);
        if(midiLane==-3)return int(n.release);
        if(midiLane==-4)return int(std::round(n.chance*127));
        return n.velocity;
    };
    float base=midiLane==-2?velocity.cy():velocity.bottom();
    auto levelY=[&](int v){return velocity.bottom()-velocity.h*v/(midiLane==-2?254:127);};
    if(midiLane==-2)line(velocity.x,base,velocity.right(),base,pal.faint);
    bool overview=c.notes.size()>1024&&g.w/span<12;
    if(overview)pixels.start(int(std::ceil(g.w)),rows);
    bool playing=transport.playing();
    const C inks[]={pal.faint,tint,blend(tint,pal.ink,.46f),pal.ink};
    index.visit(pianoStart-3*span/g.w,pianoStart+span,[&](const Note& n){
        R a{x(n.beat),y(n.key)+1,std::max(3.f,x(n.beat+n.length)-x(n.beat)-1),dy-2};
        if(a.right()<g.x||a.x>g.right())return;
        bool picked=selectedNotes.contains(n.id);
        bool onAir=playing&&cursor>=doc.advance(c.start,n.beat)&&cursor<doc.advance(c.start,n.beat+n.length);
        int state=onAir?3:picked?2:n.muted?0:1;
        auto col=inks[state];
        bool inView=n.key<=top&&n.key>=baseKey;
        if(inView&&hot(a)&&editable){hovered=&n;edge=mouse.x>a.right()-std::min(7.f,a.w*.36f);}
        if(overview){
            pixels.add(a.x-g.x,std::max(1.f,x(n.beat+n.length)-a.x),rowFor[n.key]-low,valueFor(n),
                n.muted?100:clamp(int(n.chance*170)+60,60,230),state);
            return;
        }
        if(inView){
            box(a,alpha(col,n.muted?100:clamp(int(n.chance*170)+60,60,230)),2);
            if(picked)outline(a.inset(-1),pal.ink,3);
            if(a.w>36&&dy>13)text(a.pad(4,0),noteName(n.key),11,pal.base,Mono);
            if(n.gesture&&a.w>9){
                auto& g=*n.gesture;
                int axis=!g.lines[0].empty()?0:!g.lines[1].empty()?1:2;
                float lo=axis==0?-2.f:0.f,hi=axis==0?2.f:127.f;
                if(axis==0)for(auto& pt:g.lines[0]){lo=std::min(lo,pt.value);hi=std::max(hi,pt.value);}
                auto b=a.inset(1.7f);
                if(a.w>64)b=b.end(b.w-28);
                auto yline=[&](float x){return b.bottom()-b.h*(g.at(axis,x)-lo)/(hi-lo);};
                int count=clamp(int(b.w*.21f),3,56);
                auto prior=yline(0);
                for(int i=1;i<=count;++i){
                    auto v=yline(float(i)/count);
                    line(b.x+(i-1)*b.w/count,prior,b.x+i*b.w/count,v,alpha(pal.base,193),1.25f);prior=v;
                }
            }
        }
        if(midiLane<0){
            auto y=levelY(valueFor(n)),w=clamp(a.w,3.f,10.f);
            box({a.x,std::min(base-1,y),w,std::max(1.f,std::abs(base-y))},alpha(col,picked?245:143),1);
            if(midiLane==-1&&n.deviation){
                float other=levelY(clamp(n.velocity+n.deviation,1,127));
                box({a.x,std::min(y,other),w,std::max(1.f,std::abs(y-other))},alpha(pal.gold,147),1);
                line(a.x,other,a.x+w,other,pal.gold,1.4f);
            }
            if(midiLane<-1)line(a.x,y,a.x+w,y,picked?pal.ink:col,1.4f);
        }
    });
    if(overview){
        pixels.draw([&](int row,int start,int width,int state,int intensity){
            box({g.x+start,y(keyFor[low+row])+1,float(width),dy-2},alpha(inks[state],intensity));
        });
        if(midiLane<0)for(int j=0;j<pixels.width;++j)if(auto v=pixels.velocity[j]){
            float y=levelY(v&255);
            box({g.x+j,std::min(y,base-1),1,std::max(1.f,std::abs(base-y))},alpha(inks[v>>8],(v>>8)>=2?245:166));
        }
    }
    float pos=x(doc.between(c.start,cursor));
    if(cursor>=c.start&&cursor<=c.end()){
        box({pos,g.y,1.2f,g.h+h},pal.ink);dl->AddTriangleFilled({pos-4,g.y-5},{pos+5,g.y-5},{pos,g.y+1},pal.ink);
    }
    unclip();
    if(hovered){
        pointer(edge?ImGuiMouseCursor_ResizeEW:ImGuiMouseCursor_ResizeAll);
        status=noteName(hovered->key)+fmt("   ·   V %d  (%+d)   ·   R %d   ·   ",hovered->velocity,int(hovered->deviation),int(hovered->release))+percent(hovered->chance);
        if(alt&&(rightClick||dbl)){
            auto id=hovered->id;selectedNotes={id};selectedNote=id;
            openExpression(id);return;
        }
        if(rightClick||dbl){
            rememberChange(tr("Удаление ноты","Remove note"));
            Id id=hovered->id;selectedNotes.erase(id);std::erase_if(c.notes.edit(),[id](auto& n){return n.id==id;});hovered=nullptr;
        }else if(pressed){
            if(shift&&selectedNotes.contains(hovered->id))selectedNotes.erase(hovered->id);
            else{
                if(!shift&&!selectedNotes.contains(hovered->id))selectedNotes.clear();
                selectedNotes.insert(hovered->id);selectedNote=hovered->id;
                noteVelocity=hovered->velocity;noteChance=hovered->chance*100;
                noteDeviation=hovered->deviation;noteRelease=hovered->release;
                originalNotes.clear();for(auto& n:c.notes)if(selectedNotes.contains(n.id))originalNotes[n.id]=n;
                motion={edge?Mode::NoteEnd:Mode::Note,t.id,c.id,at(mouse.x)};motion.note=*hovered;
                startDrag(750,0);
                if(!transport.playing()){monitor.armed=t.id;key(hovered->key,int(noteVelocity));lastKey=hovered->key;}
            }
        }
    }else if(hit(g)&&editable){
        if(shift){
            startDrag(751,0);selectedNotes.clear();
        }else{
            rememberChange(tr("Добавить ноту","Insert note"));
            double start=snap(at(mouse.x),true);
            auto& note=c.notes.edit().emplace_back(Note{start,step,fitPitch(pitch(mouse.y)),int(noteVelocity),noteChance*.01f});
            note.deviation=int8_t(noteDeviation);note.release=uint8_t(noteRelease);
            selectedNote=note.id;selectedNotes={note.id};pianoCursor=start+step;
            c.duration=std::max(c.duration,doc.spanTime(c.start,note.beat+note.length));
            motion={Mode::NoteEnd,t.id,c.id,at(mouse.x)};motion.note=note;motion.touched=true;
            originalNotes.clear();originalNotes[note.id]=note;startDrag(750,0);
            if(!transport.playing()){monitor.armed=t.id;key(note.key,note.velocity);lastKey=note.key;}
        }
    }
    if(active(750)&&down&&editable&&motion.clip==c.id){
        auto delta=at(mouse.x)-motion.time;
        int offset=pitch(mouse.y)-pitch(drag.from.y);
        if(std::hypot(mouse.x-drag.from.x,mouse.y-drag.from.y)>2){
            if(!motion.touched){rememberChange(tr("Перемещение нот","Edit notes"));motion.touched=true;}
            for(auto& n:c.notes.edit())if(auto it=originalNotes.find(n.id);it!=originalNotes.end()){
                auto& before=it->second;
                if(motion.mode==Mode::NoteEnd)n.length=std::max(alt?.01:step,snap(before.length+delta));
                else{
                    n.beat=snap(before.beat+delta);n.key=offset?fitPitch(before.key+offset):before.key;
                }
                c.duration=std::max(c.duration,doc.spanTime(c.start,n.beat+n.length));
            }
            updateProject();
        }
    }
    if(active(751)&&down){
        R selection{std::min(mouse.x,drag.from.x),std::min(mouse.y,drag.from.y),std::abs(mouse.x-drag.from.x),std::abs(mouse.y-drag.from.y)};
        box(selection,alpha(pal.accent,35));outline(selection,pal.accent,2);
        selectedNotes.clear();
        for(auto& n:c.notes)if(x(n.beat+n.length)>selection.x&&x(n.beat)<selection.right()&&y(n.key)+dy>selection.y&&y(n.key)<selection.bottom())selectedNotes.insert(n.id);
    }
    controllerLane(velocity,more,c,pianoStart,span,editable);
    if(midiLane<0){
        struct Setting {
            float& value;
            int lo,hi,initial;
            const char *name,*abbr;
            void set(Note& n,int i,float v)const{
                if(i==1)n.deviation=int8_t(v);
                else if(i==2)n.release=uint8_t(v);
                else if(i==3)n.chance=v*.01f;
                else n.velocity=int(v);
            }
        };
        Setting settings[]={
            {noteVelocity,1,127,100,tr("Сила удара","Velocity"),"V"},
            {noteDeviation,-126,126,0,tr("Разброс силы","Velocity deviation"),"±"},
            {noteRelease,0,127,0,tr("Отпускание","Release velocity"),"R"},
            {noteChance,0,100,100,tr("Вероятность, %","Probability, %"),"%"}
        };
        int kind=clamp(-midiLane-1,0,3);
        if(hot(velocity)&&editable){
            pointer(ImGuiMouseCursor_ResizeNS);
            status=string(settings[kind].name)+tr("   ·   Рисуйте мышью   ·   Shift — только выделенные","   ·   Drag to draw   ·   Shift for selected notes only");
            if(!kind)status+=tr("   ·   Ctrl — разброс","   ·   Ctrl for deviation");
            if(pressed)startDrag(752,float(ctrl&&!kind?1:kind),settings[kind].name);
        }
        if(active(752)&&down&&editable){
            int i=int(drag.value);auto& s=settings[i];
            float margin=clamp(widthPerStep*.5f,7.f,15.f);
            float left=std::min(drag.from.x,mouse.x)-margin;
            float right=std::max(drag.from.x,mouse.x)+margin;
            bool changed=false;
            for(size_t j=0;j<c.notes.size();++j){
                auto& n=c.notes[j];float px=x(n.beat);
                if(px<left||px>right||(shift&&!selectedNotes.contains(n.id)))continue;
                float t=std::abs(mouse.x-drag.from.x)<.001f?1.f:clamp((px-drag.from.x)/(mouse.x-drag.from.x),0.f,1.f);
                float f=1-velocity.ny(drag.from.y+t*(mouse.y-drag.from.y));
                s.value=i==1&&!kind?clamp(std::round(f*127)-n.velocity,-126.f,126.f):std::round(s.lo+(s.hi-s.lo)*f);
                Note next=n;s.set(next,i,s.value);
                if(n==next)continue;
                if(drag.pending){rememberChange(s.name);drag.pending=false;}
                c.notes.edit()[j]=next;changed=true;
            }
            if(changed)updateProject();
            drag.from=mouse;
        }
        auto param=[&](R b,int i){
            auto& s=settings[i];
            auto p=valueParam(s.name,float(s.lo),float(s.hi),float(s.initial),1);
            if(editable&&modify(b,s.value,p,true,0,false))
                for(auto& n:c.notes.edit())if(selectedNotes.contains(n.id))s.set(n,i,s.value);
            box(b,hot(b)&&editable?pal.hot:pal.control,3);
            text(b,fmt("%s %.0f",s.abbr,s.value),11.5f,pal.text,Mono,Center);hint(b,s.name);
        };
        float hh=std::min(25.f,more.h*.5f-1);
        param(more.top(hh).left(more.w-21),kind);
        param(more.sub(0,hh+2,more.w,hh),kind==3?0:3);
    }
    int vertical=count-rows-low;
    scrollbar({g.right()+3,g.y,6,g.h},vertical,count,rows);
    baseKey=keyFor[clamp(count-rows-vertical,0,count-rows)];
    int horizontal=int(pianoStart*120);
    scrollbar({g.x,r.bottom()-6,g.w,5},horizontal,int(beats*120),int(span*120),true);
    pianoStart=horizontal/120.;
}
}
