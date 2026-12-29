#include "studio.hpp"
#include "shade.hpp"
#include "audio/instruments.hpp"

namespace ml::ui {
bool Studio::openInstrument(Fx type,Id channel){
    if(recording()){message(tr("Сначала завершите запись","End recording first"));return false;}
    auto* t=channel?doc.track(channel):track();
    if(!channel&&(!t||std::none_of(t->clips.begin(),t->clips.end(),[](auto& c){return c.midi;}))){
        if(doc.tracks.size()>=maxTracks){message(tr("Достигнут предел дорожек","Track limit reached"),true);return false;}
        addTrack(true);t=track();
    }
    if(!t||t->frozen){message(tr("Сначала разморозьте дорожку","Unfreeze this track first"),true);return false;}
    if(monitor.armed!=t->id)panic();
    monitor.armed=edit.track=t->id;keyboard=true;graphDirty=true;
    if(!t->find(edit.clip)||!t->find(edit.clip)->midi){
        edit.clip=0;
        for(auto& c:t->clips)if(c.midi){selectClip(c.id);break;}
    }
    focusBus(t->id,true);
    auto active=std::find_if(t->fx.begin(),t->fx.end(),[type](auto& m){return m.type==type&&m.enabled;});
    if(active==t->fx.end())active=std::find_if(t->fx.begin(),t->fx.end(),[type](auto& m){return m.type==type;});
    if(active!=t->fx.end()){
        if(!active->enabled)toggleDevice(*active);
        focusFx(active->id);rackScroll=std::max(0,int(active-t->fx.begin())-2);
    }else insertFx(Slot(type));
    return true;
}
void Studio::arpPrint(){
    auto* t=track();auto* c=current();auto* m=effect();
    if(!t||t->frozen||bus().id!=t->id||!c||!c->midi||!m||m->type!=Fx::Arp||recording())return;
    if(doc.tracks.size()>=maxTracks)throw Error(tr("Достигнут предел дорожек","Track limit reached"));
    auto original=c->id;
    auto printed=*c;
    for(auto& step:t->fx)if(step.type==Fx::Arp&&(step.enabled||step.id==m->id))
        printed=bakeArp(printed,step,doc,c->start);
    if(printed.notes.empty()){message(tr("Нет нот для переноса","There are no notes to print"));return;}
    printed.name+=" · Arp";
    printed.id=newId();
    cloneTrack(t->id);
    auto* dest=track();
    dest->clips={std::move(printed)};dest->takes.clear();
    dest->name=dest->clips.front().name;
    // Leave the source available for re-editing, with just this clip muted.
    doc.find(original).second->muted=true;
    for(auto& slot:dest->fx)if(slot.type==Fx::Arp)slot.enabled=false;
    panic();monitor.armed=dest->id;
    selectClip(dest->clips.front().id,true);
    message(tr("Ноты на новой дорожке. Исходный клип заглушён.","MIDI printed to a new track. Source clip muted."));
}
void Studio::synthPreset(R r,Slot& m){
    static const auto factory=[](){
        vector<std::array<float,maxParams>> presets;
        Slot patch(Fx::Poly);
        for(int i=0;i<int(synth::patches().size());++i){synth::load(patch,i);presets.push_back(patch.p);}
        return presets;
    }();
    int index=int(std::find(factory.begin(),factory.end(),m.p)-factory.begin());
    auto& names=synth::patches();
    if(!select(r,index==int(factory.size())?tr("Свой тембр","Custom patch"):names[index].get(),
        tr("Заводские тембры · свой звук можно сохранить в пресете цепочки","Factory patches · save custom sounds as a rack preset"),pal.mint))return;
    Choices list;
    for(int i=0;i<int(names.size());++i){
        list.emplace_back(names[i].get(),[this,i]{
            if(auto* slot=effect();slot&&slot->type==Fx::Poly){
                rememberChange(synth::patches()[i].get());
                float mix=slot->mix;synth::load(*slot,i);slot->mix=mix;
            }
        },ic::AudioWaveform,fmt("%02d",i+1),i==index);
    }
    list.emplace_back();
    list.emplace_back(tr("Сохранить цепочку…","Save rack…"),[this]{preset(true);},ic::Save);
    pop(std::move(list),r,241);
}
void Studio::parameterMenu(R r,Slot& m,int index){
    if(context(r)){
        if(shift)quickMacro(m.id,index);
        else setAutomation(bus().id,{Target::Parameter,m.id,index});
    }
}
void Studio::instrumentDials(R r,Slot& m,C tint,std::initializer_list<int> indices){
    const auto& def=device(m.type);
    float w=r.w/indices.size();int k=0;
    for(int index:indices){
        R dial=r.sub(w*k++,0,w,r.h).pad(1,0);
        auto p=def.args[index];
        if(m.type==Fx::Poly){
            if(index==synth::ShapeA||index==synth::ShapeB)p.title={"Морфинг","Morph"};
            if(index==synth::EnvAttack||index==synth::EnvDecay||index==synth::EnvSustain||index==synth::EnvRelease)
                p.title=def.args[index-4].title;
            if(index==synth::Spread)p.title={"Ширина","Width"};
            if(index==synth::Motion)p.title={"Морфинг A","Wave A"};
            if(index==synth::Depth)p.title={"Глубина","Depth"};
            if(index==synth::TrackAmount)p.title={"Клавиша","Key track"};
        }
        if(m.type==Fx::Arp&&index==arp::Chance&&w<85)p.title={"Шанс","Chance"};
        if(r.h>=56)knob(dial,m.p[index],p,tint);
        else{
            text(dial.top(16),p.title.get(),12,pal.muted,Strong,Center);
            field(dial.foot(std::max(15.f,dial.h-18)),m.p[index],p,true,{},tint);
        }
        mappedIndicator(dial,m,index);
        parameterMenu(dial,m,index);
    }
}
void Studio::instrumentKeys(R r){
    int octaves=clamp(int(r.w/173),2,7);
    int base=clamp(octave+1-octaves/2,0,10-octaves)*12;
    int count=7*octaves+1;
    float w=r.w/count;
    int finger=-1;
    constexpr int white[]={0,2,4,5,7,9,11};
    for(int pass=0;pass<2;++pass)for(int i=0;i<count;++i){
        int degree=i%7;
        if(pass&&(degree==2||degree==6||i==count-1))continue;
        int note=base+12*(i/7)+white[degree]+pass;
        R keyRect=r.sub(w*i,0,w-1,r.h);
        if(pass)keyRect=r.sub(w*(i+.695f),0,w*.61f,r.h*.6f);
        bool pressed=noteStart.contains(note);
        if(hot(keyRect))finger=note;
        box(keyRect,pressed?pal.mint:pass?pal.base:pal.text,3);
        if(!pass&&degree==0)text(keyRect.foot(19),noteName(note),11,pal.base,Mono,Center);
    }
    if(finger>=0){
        pointer();hint(r,noteName(finger));
        if(down&&!drag.key&&lastKey!=finger){
            if(lastKey>=0)key(lastKey,0);
            monitor.armed=bus().id;graphDirty=true;
            key(finger,clamp(int(noteVelocity*(.52f+r.ny(mouse.y)*.65f)),1,127),true);
            lastKey=finger;
        }
    }
}

void Studio::synthPanel(R b,Slot& m){
    namespace s=synth;
    auto& p=m.p;
    const auto& def=device(m.type);
    R nav=b.top(26);
    constexpr Text titles[]={{"Генераторы","Oscillators"},{"Фильтр","Filter"},{"Огибающие","Envelopes"},{"Модуляция","Modulation"},{"Голоса","Voices"}};
    const char* symbols[]={ic::Waves,ic::Filter,ic::ChartSpline,ic::Orbit,ic::Piano};
    float total=0;
    for(auto& title:titles)total+=width(title.get(),13,Strong)+45;
    bool icons=total<=nav.w;float x=nav.x;
    for(int k=0;k<5;++k){
        float w=icons?width(titles[k].get(),13,Strong)+41:nav.w/5-4;
        if(button({x,b.y,w,26},icons?symbols[k]:nullptr,titles[k].get(),polyPage==k?Active:Plain))polyPage=k;
        x+=w+4;
    }
    const char* modes[]={"Poly","Mono","Legato"};
    if(nav.right()-x>150){
        auto label=fmt("%s   ×%d",modes[clamp(int(p[s::Mode]),0,2)],int(p[s::Unison]));
        text({x,nav.y,nav.right()-x-44,26},label,13,pal.mint,Mono,Right);
        if(icon(nav.end(33),ic::Piano,tr("Экранные клавиши · Shift + Tab","On-screen keys · Shift + Tab"),expand))expand=!expand;
    }
    b=b.foot(b.h-32);
    if(b.h>290){
        float h=clamp(b.h*.2f,58.f,94.f);
        instrumentKeys(b.foot(h).pad(0,3));b=b.top(b.h-h-8);
    }
    float d=std::min(106.f,std::max(41.f,b.h*.414f));
    R plot=b.top(b.h-d-7),dials=b.foot(d).pad(0,2);
    auto grid=[&](R r,C tint){
        box(r,pal.graph,6);outline(r,alpha(pal.border,187),6);
        for(int i=1;i<12;++i){
            float x=r.x+r.w*i/12;
            line(x,r.y+4,x,r.bottom()-4,alpha(i%3?pal.line:pal.border,i%3?77:100));
        }
        for(int i=1;i<6;++i)line(r.x+4,r.y+r.h*i/6,r.right()-4,r.y+r.h*i/6,i==3?alpha(tint,63):alpha(pal.line,82));
    };
    auto trace=[&](R r,C col,const auto& read,float thickness=1.8f,bool fill=false){
        int count=clamp(int(r.w),48,840);
        std::array<V,841> points;
        for(int i=0;i<=count;++i){
            float u=float(i)/count;
            points[i]={r.x+r.w*u,r.y+r.h*clamp(float(read(u)),0.f,1.f)};
        }
        if(fill)shade(dl,points.data(),count+1,r.bottom(),alpha(col,68),alpha(col,3));
        dl->AddPolyline(points.data(),count+1,col,0,thickness);
    };
    auto pick=[&](R r,int arg,vector<string> names,C color){
        auto index=clamp(int(std::round(p[arg])),0,int(names.size())-1);
        if(select(r,names[index],def.args[arg].title.get(),color))
            options(r,names,index,[this,arg](int j){if(auto* e=effect()){rememberChange(e->name());e->p[arg]=float(j);}},171);
        parameterMenu(r,m,arg);
    };
    auto two=[&](R r,int i){
        float w=(r.w-8)*.5f;
        return r.sub((w+8)*i,0,w,r.h);
    };
    if(polyPage==0){
        for(int i=0;i<2;++i){
            R panel=two(plot,i);int index=i?s::ShapeB:s::ShapeA;
            C tint=i?pal.accent:pal.mint;
            grid(panel,tint);
            float top=panel.h>70?29:0;
            R image=panel.foot(panel.h-top).pad(9,4);
            clip(image);
            float shape=p[index];
            int layers=image.h>=65?5:3;
            for(int j=layers;j>=0;--j){
                float dz=float(j)/layers;
                auto offset=image.w*.059f;
                R path=image.pad(offset*.52f,0).shift(offset*(dz-.5f));
                trace(path,j?alpha(tint,int(92-61*dz)):tint,[&](float x){
                    float morph=clamp(shape+(shape>6?-dz:dz)*.94f,0.f,7.f);
                    return .59f-dz*.22f-s::wave(morph,x*2)*.34f;
                },j?1.15f:2.f);
            }
            unclip();
            modify(image,p[index],def.args[index]);
            hint(image,tr("Перетаскивайте для плавного перехода между формами","Drag to morph between waveforms"));
            parameterMenu(image,m,index);
            auto tag=panel.sub(6,5,24,22);
            box(tag,blend(pal.graph,tint,.2f),4);text(tag,i?"B":"A",13,tint,Bold,Center);
            R choice=panel.sub(36,5,std::min(159.f,panel.w-130),22);
            vector<string> names;
            for(int j=0;j<8;++j)names.push_back(s::waveform(j));
            pick(choice,index,std::move(names),tint);
            auto hz=440.f*std::exp2((p[index+1]+p[index+2]*.01f)/12.f);
            if(top)text(panel.top(30).end(129).pad(7,0),fmt("%.1f Hz",hz),12.5f,pal.muted,Mono,Right);
            if(i==0)instrumentDials(two(dials,i),m,tint,{s::ShapeA,s::PitchA,s::FineA,s::LevelA});
            else instrumentDials(two(dials,i),m,tint,{s::ShapeB,s::PitchB,s::FineB,s::LevelB});
        }
    }else if(polyPage==1){
        grid(plot,pal.mint);R r=plot.pad(10,6);
        float sr=float(doc.rate),maxHz=std::min(20000.f,.47f*sr);
        int mode=int(p[s::Filter]);
        auto db=[&](float u,float frequency){
            float hz=25.f*std::pow(maxHz/25.f,u);
            float w=std::tan(float(pi)*hz/sr)/std::tan(float(pi)*clamp(frequency/sr,.00001f,.448f));
            float damp=w/p[s::Resonance],a=1-w*w,den=std::sqrt(a*a+damp*damp);
            float f=mode==0?1:mode==1?damp:mode==2?w*w:mode==3?std::abs(a):den;
            return .39f-toDb(f/den)/64.f;
        };
        trace(r,alpha(pal.accent,150),[&](float u){return db(u,p[s::Cutoff]*std::exp2(p[s::Depth]/12));},1.6f);
        trace(r,pal.mint,[&](float u){return db(u,p[s::Cutoff]);},2.1f,true);
        float cutoff=std::log(p[s::Cutoff]/25.f)/std::log(maxHz/25.f);
        float x=r.x+cutoff*r.w,y=r.y+r.h*clamp(db(cutoff,p[s::Cutoff]),0.f,1.f);
        line(x,r.y,x,r.bottom(),alpha(pal.mint,100));circ(x,y,8,alpha(pal.mint,56));circ(x,y,4,pal.mint);
        auto choice=r.top(23).left(160);
        if(hot(r)&&!over(choice))pointer(ImGuiMouseCursor_ResizeAll);
        if(hit(r)&&!over(choice))startDrag(879,0,def.args[s::Cutoff].title.get());
        if(active(879)&&down){
            if(drag.pending){rememberChange(m.name());drag.pending=false;}
            p[s::Cutoff]=def.args[s::Cutoff].actual(r.nx(mouse.x));
            p[s::Resonance]=def.args[s::Resonance].actual(1-r.ny(mouse.y));changed();
        }
        pick(choice,s::Filter,{tr("Пропуск НЧ","Low-pass"),tr("Полосовой","Band-pass"),tr("Пропуск ВЧ","High-pass"),tr("Режекторный","Notch"),tr("Отключён","Bypass")},pal.mint);
        text(r.top(23).end(211),tr("Огибающая фильтра","Filter envelope"),12,pal.accent,Strong,Right);
        instrumentDials(dials,m,pal.mint,{s::Cutoff,s::Resonance,s::Depth,s::TrackAmount,s::Drive,s::Sub,s::Noise,s::PM});
    }else if(polyPage==2){
        for(int i=0;i<2;++i){
            R panel=two(plot,i);
            C tint=i?pal.gold:pal.mint;grid(panel,tint);
            auto j=i?s::EnvAttack:s::Attack;
            float a=p[j],d=p[j+1],hold=p[j+2]*.01f,release=p[j+3];
            float total=a+d+release,scale=total*1.25f;
            float aEnd=.07f+.7f*a/scale,dEnd=aEnd+.06f+.7f*d/scale,rStart=dEnd+.22f;
            float top=panel.h>70?24:7;
            R r=panel.foot(panel.h-top).pad(10,7);
            auto level=[&](float t){
                if(t<aEnd)return t/aEnd;
                if(t<dEnd)return hold+(1-hold)*std::exp(-7.f*(t-aEnd)/(dEnd-aEnd));
                if(t<rStart)return hold;
                return hold*std::exp(-9.25f*(t-rStart)/(1-rStart));
            };
            trace(r,tint,[&](float t){return 1-level(t);},2,true);
            int handle=0;
            for(float q:{aEnd,dEnd,rStart}){
                int arg=j+(handle==2?3:handle);
                float x=r.x+q*r.w,y=r.bottom()-r.h*level(q);
                R hitbox{x-9,y-9,18,18};
                Id control=controlId(panel,Id(310+arg));
                auto& spec=def.args[arg];
                if(hot(hitbox)){
                    pointer(handle?ImGuiMouseCursor_ResizeAll:ImGuiMouseCursor_ResizeEW);
                    hint(hitbox,string(spec.title.get())+(handle?tr(" и уровень удержания"," and sustain"):""));
                    if(hit(hitbox))startDrag(control,spec.normalized(p[arg]),spec.title.get());
                }
                if(active(control)&&down&&!pressed){
                    float direction=handle==2?-1.f:1.f;
                    float next=spec.actual(drag.value+direction*(mouse.x-drag.from.x)/r.w*(shift?.28f:1.55f));
                    float sustain=handle?def.args[j+2].actual(1-r.ny(mouse.y)):p[j+2];
                    if(next!=p[arg]||sustain!=p[j+2]){
                        if(drag.pending)rememberChange(m.name());
                        drag.pending=false;p[arg]=next;p[j+2]=sustain;changed();
                    }
                }
                parameterMenu(hitbox,m,arg);
                if(hot(hitbox)||active(control))circ(x,y,9.f,alpha(tint,50));
                line(x,r.bottom(),x,y,alpha(tint,80));circ(x,y,3.8f,tint);++handle;
            }
            if(top>7){
                auto head=panel.top(top).pad(9,0);
                text(head,i?tr("Фильтр","Filter"):tr("Громкость","Amplitude"),13,tint,Strong);
                text(head,fmt("A + D + R    %.2f s",.001f*total),12,pal.muted,Mono,Right);
            }
            if(i)instrumentDials(two(dials,i),m,tint,{s::EnvAttack,s::EnvDecay,s::EnvSustain,s::EnvRelease});
            else instrumentDials(two(dials,i),m,tint,{s::Attack,s::Decay,s::Sustain,s::Release});
        }
    }else if(polyPage==3){
        grid(plot,pal.accent);
        R r=plot.pad(9,6);
        int mode=int(p[s::Lfo]),sync=clamp(int(p[s::Sync]),0,int(std::size(s::beats))-1);
        float hz=sync?float(doc.tempoAt(cursor)/60./s::beats[sync]):p[s::Rate];
        R graph=r.foot(r.h*(r.h>72?.7f:.95f));
        trace(graph,pal.accent,[&](float u){
            float time=u*clamp(hz*1.5f,1.f,20.f);
            float x=time-std::floor(time);
            float f=mode==1?1-4*std::abs(x-.5f):mode==2?x*2-1:mode==3?(x<.5f?1.f:-1.f):
                    mode==4?std::sin(std::floor(time)*357.41f+1):std::sin(x*float(pi)*2);
            return .5f-.41f*f;
        },2);
        pick(r.top(23).left(155),s::Lfo,{s::waveform(0),s::waveform(1),s::waveform(2),s::waveform(3),"S & H"},pal.accent);
        pick(r.sub(162,0,102,23),s::Sync,{std::begin(s::divisions),std::end(s::divisions)},pal.mint);
        text(r.top(23).end(142),fmt("%.2f Hz",hz),13,pal.text,Mono,Right);
        R rate=dials.left(dials.w/7);
        if(sync){
            text(rate.top(18),tr("Темп","Tempo"),12,pal.muted,Strong,Center);
            glyph(rate,ic::Clock3,pal.accent,21);
            text(rate.foot(18),s::divisions[sync],13,pal.text,Mono,Center);
        }else instrumentDials(rate,m,pal.accent,{s::Rate});
        instrumentDials(dials.end(dials.w-rate.w),m,pal.accent,{s::Vibrato,s::Sweep,s::Tremolo,s::Motion,s::Wheel,s::Pressure});
    }else{
        grid(plot,pal.blue);
        R r=plot.pad(9,6);
        pick(r.top(23).left(122),s::Mode,{"Poly","Mono","Legato"},pal.blue);
        text(r.top(23).end(203),fmt(tr("Голосов  %d   ×   %d","Voices  %d   ×   %d"),p[s::Mode]?1:int(p[s::Voices]),int(p[s::Unison])),13,pal.muted,Mono,Right);
        float span=std::min(r.h*.32f,r.w*.13f);
        auto interaction=r.foot(r.h-24);
        if(hot(interaction)&&p[s::Unison]>1){
            pointer(ImGuiMouseCursor_ResizeAll);
            hint(interaction,tr("Ширина по горизонтали, расстройка по вертикали","Drag horizontally for spread, vertically for detune"));
            if(hit(interaction))startDrag(889,0,m.name());
        }
        if(active(889)&&down){
            if(drag.pending)rememberChange(m.name());
            drag.pending=false;
            p[s::Spread]=def.args[s::Spread].actual(std::abs(mouse.x-r.cx())/(r.w*.4f));
            p[s::Detune]=def.args[s::Detune].actual(std::abs(mouse.y-r.cy())/span);
            changed();
        }
        for(int i=0;i<int(p[s::Unison]);++i){
            float k=p[s::Unison]==1?0.f:i*2.f/(p[s::Unison]-1)-1;
            float x=r.cx()+k*p[s::Spread]*.004f*r.w;
            float y=r.cy()-k*p[s::Detune]/75*span;
            float from=std::lerp(r.cx(),x,.55f);
            line(from,r.bottom(),x,y,alpha(pal.blue,182),1.6f);
            circ(x,y,10,alpha(pal.blue,45));circ(x,y,4,pal.blue);
        }
        text(r.foot(19),"L",12,pal.muted,Mono);
        text(r.foot(19),"R",12,pal.muted,Mono,Right);
        instrumentDials(dials,m,pal.blue,{s::Unison,s::Detune,s::Spread,s::Glide,s::Voices,s::Bend,s::Velocity,s::Pan,s::Level});
    }
}

void Studio::arpPanel(R b,Slot& m){
    auto& p=m.p;
    R nav=b.top(26);
    auto pick=[&](R r,int arg,vector<string> names,int first=0){
        auto index=clamp(int(p[arg])-first,0,int(names.size())-1);
        if(select(r,names[index],device(m.type).args[arg].title.get(),arg==arp::Rate?pal.gold:pal.mint))
            options(r,names,index,[this,arg,first](int j){if(auto* e=effect()){rememberChange(e->name());e->p[arg]=float(j+first);}},178);
        parameterMenu(r,m,arg);
    };
    float w=clamp((nav.w-303)*.5f,114.f,185.f),x=nav.x;
    auto take=[&](float width){auto r=R{x,nav.y,width,nav.h};x+=width+6;return r;};
    vector<string> names;
    for(int i=0;i<9;++i)names.push_back(arp::style(i));
    pick(take(w),arp::Pattern,names);
    names.clear();for(int i=0;i<12;++i)names.push_back(arp::harmony(i));
    pick(take(w),arp::Chord,names);
    pick(take(91),arp::Rate,{std::begin(synth::divisions)+3,std::end(synth::divisions)},3);
    auto toggle=[&](R r,int arg,const char* sym,const char* title,const char* help){
        if(button(r,r.w>89&&r.w<112?nullptr:sym,r.w>89?title:"",p[arg]>.5f?Active:Fill,help)){rememberChange(m.name());p[arg]=p[arg]>.5f?0:1;}
        parameterMenu(r,m,arg);
    };
    float space=(nav.right()-x-6)*.5f;
    toggle(take(space),arp::Restart,ic::Magnet,tr("Сетка","Grid"),
        tr("Синхронизировать первый шаг с сеткой проекта","Align the first step to the project grid"));
    toggle(take(space),arp::Latch,ic::Lock,tr("Удержание","Latch"),
        tr("Удерживать ноты до следующего аккорда. Esc — остановить","Hold the notes until the next chord. Esc stops the arpeggiator"));
    b=b.foot(b.h-32);
    if(b.h>290){
        float h=clamp(b.h*.2f,58.f,94.f);
        instrumentKeys(b.foot(h).pad(0,3));b=b.top(b.h-h-8);
    }
    float d=std::min(106.f,std::max(41.f,b.h*.414f));
    R plot=b.top(b.h-d-7),dials=b.foot(d).pad(0,2);
    box(plot,pal.graph,6);outline(plot,pal.line,6);
    vector<int> keys;
    if(monitor.armed==bus().id)for(auto& [key,v]:noteStart)keys.push_back(key);
    bool held=!keys.empty();
    auto* c=current();
    if(keys.empty()&&c&&c->midi&&track()==doc.track(bus().id)){
        double t=doc.between(c->start,cursor);
        auto chord=[&](double beat){
            for(auto& note:c->notes)if(!note.muted&&note.beat<=beat+.001&&note.beat+note.length>beat)keys.push_back(note.key);
        };
        chord(t);
        if(keys.empty()&&!c->notes.empty()){
            double first=1e12;
            for(auto& note:c->notes)if(!note.muted)first=std::min(first,note.beat);
            chord(first);
        }
    }
    int pattern=int(p[arp::Pattern]);
    int steps=plot.w<640?12:16;
    auto sequence=arpOrder(m,keys,pattern==8?128:steps);
    if(sequence.empty()){
        text(plot,tr("Удерживайте ноты на клавиатуре или выберите MIDI-клип","Hold notes on the keyboard or select a MIDI clip"),14,pal.muted,Strong,Center);
    }else{
        int lo=*std::min_element(sequence.begin(),sequence.end()),hi=*std::max_element(sequence.begin(),sequence.end());
        auto r=plot.pad(7,5);float step=r.w/steps;
        bool numbers=r.h>=78;
        if(numbers)r=r.top(r.h-21);
        float thick=clamp(r.h/(hi-lo+1)*1.25f,3.5f,13.f);
        float swing=p[arp::Swing]*.005f;
        int play=-1;
        if(transport.playing()&&m.enabled){
            double t=doc.quarter(transport.position())/synth::beats[clamp(int(p[arp::Rate]),3,13)];
            if(t>=0)play=(int(t*.5)*2+(std::fmod(t,2.)>=1+swing))%steps;
        }
        for(int i=0;i<steps;++i){
            float x=r.x+step*(i+(i%2?swing:0)),width=step*(1+(i%2?-swing:swing));
            C tint=i==play?pal.ink:i%4==0?pal.gold:pal.mint;
            auto col=R{x,r.y,width-2,r.h};
            box(col,alpha(tint,i==play?25:i%4==0?15:7),3);
            auto display=[&](int note){
                float y=hi==lo?r.cy():r.y+thick+(r.h-thick*2)*(hi-note)/(hi-lo);
                float len=clamp(width*p[arp::Gate]*.01f-2,2.f,width-2);
                R gate{x,y-thick*.5f,len,thick};box(gate,alpha(tint,76+int(1.7f*p[arp::Chance])),2);
            };
            if(pattern==8){
                bool visible[128]{};
                for(int note:sequence)if(!visible[note]){display(note);visible[note]=true;}
            }else display(sequence[i]);
            if(numbers)text({x,r.bottom()+2,width-2,19},pattern==8?std::to_string(i+1):noteName(sequence[i]),11.8f,
                i==play||i%4==0?tint:pal.muted,Mono,Center);
        }
        hint(plot,held?tr("Нажатые клавиши","Held keys"):tr("Рисунок по нотам клипа у курсора или первому аккорду","Preview based on the chord at the cursor or the first chord"));
    }
    instrumentDials(dials,m,pal.mint,{arp::Gate,arp::Octaves,arp::Swing,arp::Transpose,arp::Velocity,arp::Accent,arp::Chance,arp::Repeats,arp::Offset});
}
}
