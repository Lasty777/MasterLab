#include "studio.hpp"
namespace ml::ui {
void Studio::lane(R r,Track& t,int index){
    if(t.id==edit.track)box(r,alpha(colors[t.color%8],7));
    clip(r);
    bool different=false;
    const bool pointerInLane=hot(r)&&tool!=Tool::Range&&!automation;
    Id hovered=0,editA=0,editB=0;
    const float top=std::min(21.f,(r.h-6)*.37f)+3;
    auto joint=[&](const Clip& a,const Clip& b){
        return R{xAt(b.start)+1,r.y+top,xAt(a.end())-xAt(b.start)-2,r.h-top-3};
    };
    auto handle=[](R x){float w=x.w>105?83.f:22.f;return R{x.cx()-w*.5f,x.cy()-10,w,20};};
    if(pointerInLane){
        // Hit-test only the upper clip at an overlap. A gesture should start once.
        const Clip* last=nullptr;
        for(auto& c:t.clips){
            if(c.sessionOnly||c.end()<viewStart||c.start>viewStart+span)continue;
            float x=xAt(c.start);
            if(R{x+1,r.y+3,std::max(2.f,xAt(c.end())-x-2),r.h-6}.has(mouse))hovered=c.id;
            if(last&&tool==Tool::Select&&!t.frozen&&fade::paired(*last,c,doc.rate)){
                auto region=joint(*last,c);
                if(region.w>=26&&region.h>=23&&handle(region).has(mouse)){editA=last->id;editB=c.id;}
            }
            last=&c;
        }
    }
    const Clip* prior=nullptr;
    for(auto& c:t.clips){
        if(c.sessionOnly||c.end()<viewStart||c.start>viewStart+span)continue;
        float x=xAt(c.start),end=xAt(c.end());
        R b{x+1,r.y+3,std::max(2.f,end-x-2),r.h-6};
        bool allow=live;
        if(pointerInLane&&(hovered!=c.id||editA))live=false;
        drawClip(b,t,c,(t.solo?false:t.mute)||automation);
        live=allow;
        if(hot(b)&&tool!=Tool::Range)different=true;
        if(prior&&!automation&&prior->src&&c.src&&fade::paired(*prior,c,doc.rate)){
            auto area=joint(*prior,c);
            auto display=area;
            display.x=std::max(area.x,r.x);display.w=std::min(area.right(),r.right())-display.x;
            if(display.w>=4&&area.h>=18){
                clip(display);
                box(display,blend(pal.graph,pal.accent,.052f));
                auto preview=[&](const Clip& sample,bool second){
                    auto tone=second?pal.accent:pal.mint;
                    R shape{xAt(sample.start)+1,area.y+(second?area.h*.5f:0),xAt(sample.end())-xAt(sample.start)-2,area.h*.5f};
                    waveform(shape,sample,alpha(tone,(sample.muted||t.mute)?55:143),true);
                    V old;
                    for(int i=0;i<=64;++i){
                        float at=display.x+display.w*i/64;
                        auto phase=area.nx(at);
                        double local=second?phase*c.fadeIn:prior->duration-(1-phase)*prior->fadeOut;
                        V pt{at,area.bottom()-2-(area.h-4)*sample.envelope(local)};
                        if(i)dl->AddLine(old,pt,tone,1.7f);
                        old=pt;
                    }
                };
                preview(*prior,false);preview(c,true);
                if(area.w>=26&&area.h>=23){
                    auto grip=handle(area);bool active=editB==c.id;
                    box(grip,active?pal.accent:pal.control,5);outline(grip,active?pal.ink:pal.border,5);
                    glyph(grip.left(22),ic::GitMerge,active?pal.graph:pal.text,13);
                    if(grip.w>24)text(grip.end(59),fmt(c.fadeIn>=1?"%.2f s":"%.0f ms",c.fadeIn>=1?c.fadeIn:c.fadeIn*1000),11.7f,active?pal.graph:pal.ink,Mono);
                    if(active){
                        pointer();hint(grip,tr("Редактор перехода · Ctrl + Alt + F","Edit crossfade · Ctrl + Alt + F"));
                        if(pressed||rightClick)defer([this,editA,editB]{openFades(editA,editB);});
                    }
                }
                unclip();
            }
        }
        prior=&c;
    }
    if(recordMidi||recorder.active()){
        int lane=monitor.recording.index(t.id);
        if(t.id==recordTrack||lane>=0)recordingLane(r,std::max(lane,0));
    }
    if(t.frozen){
        for(float x=r.x-r.h;x<r.right();x+=14)line(x,r.bottom(),x+r.h,r.y,alpha(pal.blue,27));
    }
    if(automation)drawAutomation(r,t);
    else if(!different&&hot(r)){
        double time=snap(atX(mouse.x));
        if((dbl||(tool==Tool::Draw&&pressed))&&!t.frozen)defer([this,id=t.id,time]{createMidi(id,time);});
        else if(pressed){edit.track=t.id;edit.clip=0;dragRange(t.id,time);}
        if(rightClick){
            edit.track=t.id;edit.clip=0;edit.cursor=time;
            Choices m;
            m.emplace_back(tr("Вставить","Paste"),[this]{paste();},ic::Clipboard,"Ctrl V",false,clipboard.material.empty());
            m.emplace_back(tr("Вставить аудио","Insert audio"),[this,id=t.id,time]{importFiles(id,time);},ic::FileAudio);
            m.emplace_back(tr("Вставить MIDI-клип","Insert MIDI clip"),[this,id=t.id,time]{createMidi(id,time);},ic::Piano);
            m.emplace_back(tr("Добавить маркер","Add marker"),[this,time]{addMarker(time);},ic::Flag);
            popup(std::move(m),mouse);
        }
    }
    unclip();
}
void Studio::waveform(R r,const Clip& c,C color,bool solid){
    if(!c.src||r.h<2||r.w<1||c.duration<=0)return;
    clip(r);
    float x0=std::max(r.x,dl->GetClipRectMin().x),x1=std::min(r.right(),dl->GetClipRectMax().x);
    int n=int(std::ceil(x1-x0));
    if(n<=0||n>16384){unclip();return;}
    double local=c.duration*(x0-r.x)/r.w,scale=c.duration/r.w;
    auto& cached=waves[c.id^(solid?1ull<<63:0)];
    cached.update(c.src,n,c.sourceAt(local)*c.src->rate,c.speed*(c.reverse?-scale:scale)*c.src->rate);
    const auto& src=*c.src;
    const bool samples=std::abs(cached.step)<1.02;
    const float h=r.h*.45f*toGain(c.gain)/clamp(src.peak,.065f,1.f);
    float y=r.cy(),prev=y;
    line(x0,y,x1,y,alpha(color,83));
    for(int i=0;i<n;++i){
        auto p=cached.data[i];
        float x=x0+i,f=(c.fadeIn>0||c.fadeOut>0)?c.envelope(local+i*scale):1.f;
        if(samples){
            float next=y-src[std::llround(cached.start+i*cached.step)].mid()*h*f;
            if(i)line(x-1,prev,x,next,color,1.3f);
            prev=next;
        }else{
            float top=clamp(y-p.hi*h*f,r.y,r.bottom()),low=clamp(y-p.lo*h*f,r.y,r.bottom());
            float a=clamp(p.air*.65f,0.f,.44f);
            C fill=prefs.colors?blend(color,pal.ink,a):color;
            box({x,top,1,std::max(.7f,low-top)},fill);
        }
    }
    unclip();
}
void Studio::drawClip(R r,Track& t,Clip& c,bool faded){
    bool selected=edit.selected(c.id),hover=hot(r)&&!automation;
    bool companion=false;
    if(!selected&&edit.clip&&!edit.range()&&!c.sessionOnly)if(auto* link=linked::group(doc,t.id);link&&link->contains(edit.track)&&edit.track!=t.id){
        if(auto* active=current();active&&!active->sessionOnly)companion=linked::matched(c,*active,doc.rate);
    }
    bool missing=!c.midi&&!c.src;
    C tint=missing?pal.red:colors[t.color%8],col=tint;
    if(faded||c.muted)col=blend(pal.graph,col,.42f);
    const float y=r.y,head=std::min(21.f,r.h*.37f);
    bool levelHandle=false;
    R activeRect{std::max(r.x,laneArea.x-5),y,0,r.h};
    activeRect.w=std::min(r.right(),laneArea.right()+5)-activeRect.x;
    box(activeRect,blend(pal.graph,col,selected?.24f:.17f),4);
    clip(activeRect);
    box(activeRect.top(head),blend(pal.graph,col,hover||selected?.51f:.34f));
    if(r.w>27){
        R label{std::max(laneArea.x,r.x)+5,r.y,0,head};
        label.w=std::max(0.f,activeRect.right()-label.x-8);
        if(label.w>37){
            glyph(label.left(15),missing?ic::FileWarning:c.muted?ic::VolumeX:c.midi?ic::Piano:isVideo(c.file)?ic::Video:ic::AudioLines,pal.ink,13);
            label.x+=19;label.w-=19;
        }
        if(c.envelopes&&label.w>53){
            glyph(label.left(15),ic::Spline,c.envelopes->count(true)?pal.mint:pal.muted,13);
            label.x+=18;label.w-=18;
        }
        if(label.w>119&&!c.midi&&!t.frozen&&(hover||selected)){
            R handle=label.end(79).pad(1,1);
            label.w-=83;
            levelHandle=hot(handle);
            box(handle,alpha(pal.graph,levelHandle?215:127),4);
            glyph(handle.left(22),ic::Volume2,levelHandle?pal.mint:pal.text,12);
            text(handle.end(52),fmt("%+.1f dB",c.gain),11,pal.ink,Mono,Center);
            hint(handle,tr("Уровень клипа · тяните вверх или вниз. Двойной щелчок сбрасывает усиление.",
                "Clip gain · drag vertically. Double-click to reset."));
        }else if(label.w>155&&(c.gain||c.reverse||c.speed!=1)){
            string tag=c.reverse?"REV":c.speed!=1?fmt("%.2f×",c.speed):dbText(c.gain);
            text(label.end(67),tag,11,pal.text,Mono,Right);label.w-=70;
        }
        text(label,c.name,12.5f,c.muted?pal.muted:pal.ink,Strong);
    }
    auto wave=r.foot(r.h-head);
    if(c.midi){
        const auto& index=notesFor(c);
        int lo=c.notes.empty()?63:index.low,hi=c.notes.empty()?70:index.high;
        int m=(lo+hi)/2;lo=std::min(lo,m-4);hi=std::max(hi,m+4);
        float dy=(wave.h-7)/(hi-lo+1);
        double scale=laneArea.w*60./doc.tempoAt(c.start)/span;

        if(c.notes.size()>1024&&scale<18.){
            auto& view=miniatures.at(c.id);
            if(doc.tempoMap)view.prepare(int(std::ceil(activeRect.w)),atX(activeRect.x),laneArea.w/span,doc,c.start);
            else view.prepare(int(std::ceil(activeRect.w)),doc.between(c.start,atX(activeRect.x)),scale);
            for(auto& run:view.runs)
                box({activeRect.x+run.start,wave.y+3+(hi-run.key)*dy,float(run.end-run.start),clamp(dy-.32f,1.f,4.f)},alpha(col,run.opacity));
        }else index.visit(doc.between(c.start,atX(activeRect.x-2)),doc.between(c.start,atX(activeRect.right())),[&](const Note& n){
            float x=xAt(doc.advance(c.start,n.beat)),end=xAt(doc.advance(c.start,n.beat+n.length));
            if(end<activeRect.x||x>activeRect.right())return;
            box({x,wave.y+3+(hi-n.key)*dy,std::max(2.f,end-x-1),clamp(dy-.4f,1.3f,4.f)},alpha(col,n.muted?60:std::min(255,97+n.velocity*2)),1);
        });
    }else if(c.src)waveform(wave,c,col);
    else text(activeRect.foot(wave.h).pad(12,0),tr("Не найден файл · Указать путь","Missing file · Locate"),13,pal.red);
    const bool resize=r.w>14&&hover&&tool==Tool::Select&&!t.frozen;
    Mode mode=Mode::Move;
    auto fade=[&](bool start){
        auto length=start?c.fadeIn:c.fadeOut;
        float w=float(r.w*length/c.duration);
        float anchor=start?r.x+w:r.right()-w;
        if(length>0&&w>2){
            float lo=std::max(0.f,start?(laneArea.x-r.x)/w:(r.right()-laneArea.right())/w);
            float hi=std::min(1.f,start?(laneArea.right()-r.x)/w:(r.right()-laneArea.x)/w);
            V prev;
            for(int i=0;i<=28;++i){
                float p=std::lerp(lo,hi,i/28.f);
                float y=wave.bottom()-c.envelope(start?p*length:c.duration-p*length)*(wave.h-2);
                V pt{start?r.x+w*p:r.right()-w*p,y};
                if(i)dl->AddLine(prev,pt,alpha(pal.ink,167),1.2f);
                prev=pt;
            }
        }
        if(!resize)return;
        if(!c.midi&&length>0&&w>27){
            float x=start?r.x+w*.5f:r.right()-w*.5f;
            float y=wave.bottom()-c.envelope(start?.5*length:c.duration-.5*length)*(wave.h-2);
            if(std::hypot(mouse.x-x,mouse.y-y)<7){
                mode=start?Mode::CurveIn:Mode::CurveOut;pointer(ImGuiMouseCursor_ResizeNS);
                status=tr("Изгиб кривой · Двойной щелчок открывает фейды","Bend fade · Double-click to edit");
            }
            circ(x,y,4.2f,pal.shadow);circ(x,y,3.3f,pal.ink,1.6f);
        }
        anchor=clamp(anchor,r.x+5,r.right()-5);
        if(std::abs(mouse.x-anchor)<7&&std::abs(mouse.y-wave.y)<8){
            mode=start?Mode::FadeIn:Mode::FadeOut;pointer(ImGuiMouseCursor_ResizeEW);
            status=tr("Длина фейда","Fade length");
        }
        circ(anchor,wave.y,3.8f,pal.shadow);circ(anchor,wave.y,2.9f,pal.ink);
    };
    fade(true);fade(false);
    unclip();
    if(companion&&!hover)outline(activeRect,alpha(pal.mint,147),4,1.3f);
    if(selected||hover)outline(activeRect,alpha(selected?tint:pal.ink,selected?216:148),4,selected?1.5f:1.f);
    if(!hover||tool==Tool::Range)return;
    if(resize&&mode==Mode::Move){
        if(mouse.x<r.x+5)mode=Mode::TrimL;
        else if(mouse.x>r.right()-5)mode=Mode::TrimR;
        pointer(mode!=Mode::Move?ImGuiMouseCursor_ResizeEW:ImGuiMouseCursor_Hand);
    }
    if(resize&&levelHandle){
        mode=Mode::Gain;pointer(ImGuiMouseCursor_ResizeNS);
    }else if(resize&&alt&&shift&&c.src){
        mode=Mode::Slip;pointer(ImGuiMouseCursor_ResizeEW);
        status=tr("Сдвинуть звук внутри клипа","Slip the audio inside the clip");
    }
    if(context(r)){pickClip(c.id,false,true);clipMenu(c.id,mouse);}
    if(hit(r)){
        pickClip(c.id,shift&&mode==Mode::Move&&tool==Tool::Select,mode==Mode::Move&&tool==Tool::Select);
        if(!edit.selected(c.id))return;
        double t0=atX(mouse.x);
        if(missing){defer([this,id=c.id]{relink(id);});return;}
        if(tool==Tool::Split){
            if(!t.frozen){edit.cursor=snap(t0);defer([this]{splitClip();});}return;
        }
        if(dbl&&mode==Mode::Gain){editClip(c.id,tr("Уровень клипа","Clip gain"),[](Clip& c){c.gain=0;});return;}
        if(dbl&&(mode==Mode::CurveIn||mode==Mode::CurveOut||mode==Mode::FadeIn||mode==Mode::FadeOut)&&c.src&&!c.midi){
            defer([this,id=c.id,mode]{
                openFades(id);
                if(modal==Window::Fades)fadeStart(mode==Mode::CurveIn||mode==Mode::FadeIn?fade::Mode::In:fade::Mode::Out);
            });return;
        }
        if(dbl){selectClip(c.id,true);return;}
        if(!t.frozen)dragClip(t,c,mode,t0);
        if(!transport.playing())edit.cursor=std::max(c.start,snap(t0));
    }
}
void Studio::dragClip(Track& t,Clip& c,Mode mode,double at){
    startDrag(603,0);motion={mode,t.id,c.id,at,0,c};
}
void Studio::dragRange(Id track,double time){
    startDrag(603,0);
    motion={Mode::Range,track,0,time};edit.clear();edit.allRows=!track;seek(time);
}
void Studio::handleMotion(){
    if(!active(603)||!live)return;
    auto& m=motion;
    if(m.mode==Mode::Range){
        if(std::abs(mouse.x-drag.from.x)>2){
            double t=snap(atX(mouse.x));
            edit.a=std::min(t,m.time);edit.b=std::max(t,m.time);
            if(m.track)if(auto* other=underTrack(mouse.y))edit.through=other->id;
            edit.cursor=edit.a;
        }
        return;
    }
    auto [t,c]=doc.find(m.clip);
    if(!t||!c||m.mode==Mode::Point)return;
    const auto& old=m.original;
    if(!m.touched&&std::hypot(mouse.x-drag.from.x,mouse.y-drag.from.y)<3)return;
    using Operation=linked::Drag;
    auto op=m.mode==Mode::Gain?Operation::Gain:m.mode==Mode::FadeIn?Operation::FadeIn:m.mode==Mode::FadeOut?Operation::FadeOut:
        m.mode==Mode::CurveIn?Operation::BendIn:m.mode==Mode::CurveOut?Operation::BendOut:
        m.mode==Mode::Slip?Operation::Slip:m.mode==Mode::TrimL?Operation::Left:Operation::Right;
    if(!m.touched){
        try{
            if(m.mode!=Mode::Move)m.peers=linked::family(doc,t->id,*c,linked::scopeFor(op));
            else if(!doc.editGroups.empty()){
                auto selected=linked::expand(doc,edit);
                auto rows=rowsFor(doc,selected);
                for(int i=rows.first;i<=rows.last;++i)if(rows.contains(i)&&doc.tracks[i].frozen)
                    throw Error(tr("Сначала разморозьте выбранные дорожки","Unfreeze selected tracks first"));
            }
            rememberChange(tr("Монтаж клипа","Edit clip"));m.touched=true;
            if(m.mode==Mode::Move){m.moving=beginMove(doc,edit,ctrl);m.clip=edit.clip;}
        }catch(const std::exception& e){drag={};message(e.what(),true,5);return;}
    }
    double dx=atX(mouse.x)-m.time;
    if(m.mode==Mode::Move){
        int shift=0;
        if(auto* dest=underTrack(mouse.y))shift=int(dest-doc.tracks.data())-rowOf(doc,m.track);
        for(auto& moved:m.moving){
            auto i=moved.row+shift;
            if(i<0||i>=int(doc.tracks.size())||doc.tracks[i].frozen||linked::group(doc,doc.tracks[moved.row].id)){shift=0;break;}
        }
        moveGroup(doc,edit,m.moving,snap(old.start+dx)-old.start,shift,released);
        if(shift&&!released){
            clip(laneArea);
            for(auto& moved:m.moving){
                auto* item=doc.tracks[moved.row].find(moved.clip);
                if(!item)continue;
                auto i=moved.row+shift;
                auto color=colors[doc.tracks[i].color%8];
                float y=laneArea.y+(i-laneScroll)*laneH;
                R target{xAt(item->start),y+3,xAt(item->end())-xAt(item->start),laneH-6};
                box(target,alpha(color,55),3);outline(target,color,3,2);
            }
            unclip();
        }
        updateProject();return;
    }
    double value=dx;
    if(m.mode==Mode::Gain)value=(drag.from.y-mouse.y)*(shift?.02f:.20f);
    if(m.mode==Mode::CurveIn||m.mode==Mode::CurveOut){
        float bend=m.mode==Mode::CurveIn?old.inShape.bend:old.outShape.bend;
        value=bend+(drag.from.y-mouse.y)*(shift?.002f:.015f);
    }
    if(m.mode==Mode::FadeIn)value=old.fadeIn+dx;
    if(m.mode==Mode::FadeOut)value=old.fadeOut-dx;
    if(m.mode==Mode::TrimL)value=snap(old.start+dx)-old.start;
    if(m.mode==Mode::TrimR)value=snap(old.end()+dx)-old.end();
    linked::adjust(doc,m.peers,op,value,released);
    if(m.mode==Mode::Gain){
        status=fmt("%+.1f dB",c->gain);pointer(ImGuiMouseCursor_ResizeNS);
    }else if(m.mode==Mode::Slip){
        status=timecode(c->offset);pointer(ImGuiMouseCursor_ResizeEW);
    }else if(m.mode==Mode::CurveIn||m.mode==Mode::CurveOut){
        status=fmt(tr("Изгиб   %+.2f","Bend   %+.2f"),m.mode==Mode::CurveIn?c->inShape.bend:c->outShape.bend);
        pointer(ImGuiMouseCursor_ResizeNS);
    }
    updateProject();
}
}
