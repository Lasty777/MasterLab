#include "studio.hpp"
namespace ml::ui {
void Studio::clipPanel(R r){
    r=r.pad(10,8);
    auto* c=current();auto* t=track();
    if(!c||!t){
        glyph(r.top(r.h-64),ic::AudioWaveform,pal.faint,32);
        text(r,tr("Выберите клип на дорожке","Select a clip on the timeline"),17,pal.ink,Strong,Center);
        if(button({r.cx()-113,r.cy()+34,226,34},ic::FolderOpen,tr("Импорт медиа","Import media"),Active))importFiles();
        return;
    }
    const Id id=c->id;
    const auto color=colors[t->color%8];
    R header=r.top(28);
    glyph(header.left(23),c->midi?ic::Piano:ic::AudioLines,color,18);
    text(header.sub(31,0,header.w*.34f,28),c->name,14.5f,pal.ink,Strong);
    if(hit(header.left(header.w*.34f)))prompt(tr("Имя клипа","Clip name"),c->name,[this,id](string v){editClip(id,tr("Имя","Name"),[&](Clip& c){c.name=v;});});
    if(c->src){
        auto& s=*c->src;
        auto tag=fmt("%d Hz   ·   %d ch   ·   %s",s.rate,s.channels,timecode(c->duration).c_str());
        auto width=header.w*.64f-(header.w>860?336:277);
        if(width>140)text(header.sub(header.w*.36f,0,width,28),tag,12,pal.muted,Mono,Center);
        hint(header,utf8(c->file));
    }
    if(t->frozen){
        if(button(header.end(177),ic::Snowflake,tr("Разморозить","Unfreeze"),Active))toggleFreeze(t->id);
        text(r,tr("Клип на замороженной дорожке","Clip on a frozen track"),16,pal.blue,Strong,Center);
        return;
    }
    auto buttonAt=header.end(c->midi?290:header.w>860?329:271).left(c->midi?134:34);
    if(button(buttonAt,ic::Spline,c->midi?tr("Огибающие","Envelopes"):"",c->envelopes?Active:Fill,
              tr("Огибающие клипа · Ctrl + Alt + E","Clip envelopes · Ctrl + Alt + E"),c->midi?13:16))openClipCurves();
    if(icon(header.end(29),ic::Ellipsis,tr("Меню клипа","Clip menu")))clipMenu(id,mouse);
    if(button(header.end(68).left(32),c->muted?ic::VolumeX:ic::Volume2,{},c->muted?Danger:Fill,tr("Включить / заглушить","Activate / deactivate"),16)){
        editClip(c->id,tr("Заглушить","Mute"),[](Clip& c){c.muted=!c.muted;});
    }
    if(button(header.end(109).left(33),ic::Repeat2,{},doc.loop?Active:Fill,tr("Зациклить клип","Loop clip"),16)){
        edit.a=c->start;edit.b=c->end();toggleLoop();
    }
    if(button(header.end(149).left(33),ic::Scissors,{},Fill,tr("Разделить у курсора","Split at cursor"),16))defer([this]{splitClip();});
    if(!c->midi&&c->src){
        bool wide=header.w>860;
        R pin=header.end(wide?288:230).left(wide?91:33);
        if(button(pin,ic::AlignHorizontalSpaceAround,wide?"Warp":"",c->warp?Active:Fill,tr("Метки Warp · Ctrl + W","Warp markers · Ctrl + W"),wide?13:16))
            warpDialog();
    }
    if(!c->midi&&button(header.end(190).left(33),ic::FolderOpen,{},Fill,tr("Заменить исходник","Replace clip source"),16))relink(id);
    auto precise=[this,id](R b,const char* label,double current,int which){
        text(b.left(72),label,13,pal.muted,Strong);
        R target=b.end(b.w-75);
        if(button(target,nullptr,timecode(current),Subtle,tr("Ввести время в секундах","Enter time in seconds"),13)){
            prompt(label,fmt("%.6f",current),[this,id,which](string v){
                std::replace(v.begin(),v.end(),',','.');double s=clamp(finite(std::stod(v)),0.,86400.);
                editClip(id,tr("Время клипа","Clip time"),[&](Clip& c){
                    if(!which)c.moveTo(s,doc);
                    if(which==1)c.duration=std::max(.001,s);
                    if(which==2&&c.src)c.offset=std::min(s,std::max(0.,c.src->duration()-.001));
                });
            },tr("В секундах","In seconds"));
        }
    };
    R bottom=r.foot(32);
    if(c->midi){
        auto inst=r.sub(0,39,r.w,std::min(r.h-96,138.f));
        instrument(inst,*t);
        precise(bottom.left(195),tr("Старт","Start"),c->start,0);
        precise(bottom.sub(219,0,197,32),tr("Длина","Length"),c->duration,1);
        if(button(bottom.end(140),ic::Piano,tr("Ноты","Piano roll"),Active))tabId=Tab::Piano;
        if(button(bottom.end(287).left(139),ic::Grid2x2,tr("Шаги","Steps"),Fill))tabId=Tab::Steps;
        if(r.h>305){
            auto info=R{r.x,inst.bottom()+22,r.w,28};
            text(info.left(314),fmt(tr("Нот · %d      Длина · %.2f долей","Notes · %d      Length · %.2f beats"),int(c->notes.size()),doc.spanBeats(c->start,c->duration)),14,pal.muted,Strong);
            if(button(info.end(186),ic::Plus,tr("Удлинить на такт","Extend by bar"),Fill))editClip(c->id,tr("Удлинить","Extend"),[this](Clip& c){c.duration+=doc.spanTime(c.end(),doc.meterAt(c.end()).quarters());});
        }
        return;
    }
    if(!c->src){
        text(r,tr("Исходный файл не найден","Source file is missing"),17,pal.gold,Strong,Center);
        if(button({r.cx()-113,r.cy()+32,226,34},ic::FolderSearch,tr("Найти файл","Locate file"),Active))relink(id);
        return;
    }
    const float h=clamp(r.h*.32f,70.f,112.f);
    auto graph=r.sub(0,39,r.w,r.h-h-93);
    box(graph,pal.graph,5);
    auto inside=graph.pad(8,3);
    waveform(inside,*c,color,true);
    if(cursor>=c->start&&cursor<=c->end())box({inside.x+(cursor-c->start)/c->duration*inside.w,graph.y,1,graph.h},pal.ink);
    if(edit.range()){
        float l=clamp(float((edit.a-c->start)/c->duration),0.f,1.f),u=clamp(float((edit.b-c->start)/c->duration),0.f,1.f);
        box({inside.x+l*inside.w,graph.y,(u-l)*inside.w,graph.h},alpha(pal.ink,35));
    }
    if(hot(inside)){
        pointer(ImGuiMouseCursor_ResizeEW);
        double at=inside.nx(mouse.x)*c->duration;
        if(pressed){edit.clear();seek(c->start+at);startDrag(818,float(at));}
        status=timecode(at)+"    ·    "+std::to_string(frames(c->sourceAt(at),c->src->rate))+tr(" сэмплов"," samples");
    }
    if(active(818)&&down&&std::abs(mouse.x-drag.from.x)>2){
        double at=inside.nx(mouse.x)*c->duration;
        edit.a=c->start+std::min(at,double(drag.value));edit.b=c->start+std::max(at,double(drag.value));
    }
    R controls=r.sub(0,graph.bottom()-r.y+9,r.w,h);
    float w=clamp(controls.w*.102f,82.f,139.f);
    auto dial=[&](int i){return controls.sub(i*w,0,w,h);};
    knob(dial(0),c->gain,valueParam(tr("Усиление","Gain"),-96,36,0,.1f,Unit::dB),color);
    float longest=std::max(.01f,float(c->duration));
    if(knob(dial(1),c->fadeIn,valueParam(tr("Вход","Fade in"),0,longest,0,.001f,Unit::Second),color))c->inShape.resetRange();
    if(knob(dial(2),c->fadeOut,valueParam(tr("Выход","Fade out"),0,longest,0,.001f,Unit::Second),color))c->outShape.resetRange();
    float speed=float(c->speed);
    if(knob(dial(3),speed,valueParam(tr("Скорость","Speed"),.0625f,16,1,.001f,Unit::Plain,true),color,true,fmt("%.3f×",speed),false)){
        c->duration*=c->speed/speed;c->speed=speed;c->constrain();
    }
    auto values=controls.end(controls.w-4*w-18);
    float width=(values.w-21)*.5f,spacing=h<80?30:37;
    R row{values.x,values.cy()-spacing*.5f-13,width,26};
    precise(row,tr("Старт","Start"),c->start,0);
    precise(row.shift(0,spacing),tr("Длина","Length"),c->duration,1);
    row=row.shift(width+21);
    precise(row,tr("Сдвиг","Offset"),c->offset,2);
    row=row.shift(0,spacing);
    bool custom=c->inShape.custom()||c->outShape.custom();
    if(button(row.left(68),ic::GitMerge,tr("Фейды","Fades"),Plain,tr("Фейды и переходы · Ctrl + Alt + F","Fades and crossfades · Ctrl + Alt + F"),12))openFades(id);
    auto picker=row.end(row.w-75);
    if(select(picker,custom?tr("Свои","Custom"):fadeName(c->curve))){
        Choices rows;
        rows.emplace_back(tr("Настроить отдельно…","Edit separately…"),[this,id]{openFades(id);},ic::Spline,"Ctrl Alt F",custom);
        rows.emplace_back();
        for(int i=0;i<fadeCurves;++i)rows.emplace_back(fadeName(Curve(i)),[this,id,i]{
            editClip(id,tr("Форма фейдов","Fade curve"),[i](Clip& c){c.bothCurves(Curve(i));});
        },nullptr,"",!custom&&int(c->curve)==i);
        pop(std::move(rows),picker,228);
    }
    float left=bottom.x;
    auto take=[&](float width){auto r=R{left,bottom.y,width,bottom.h};left+=width+7;return r;};
    bool small=bottom.w<940,narrow=bottom.w<838;
    if(button(take(small?39:115),ic::FlipHorizontal,small?"":tr("Реверс","Reverse"),c->reverse?Active:Fill,tr("Реверс","Reverse"),small?16:13))editClip(id,tr("Реверс","Reverse"),[](Clip& c){c.reverse=!c.reverse;});
    if(button(take(narrow?44:175),ic::MoveHorizontal,narrow?"":tr("Темп и высота","Time and pitch"),Active,tr("Темп и высота","Time and pitch")))stretch();
    if(button(take(small?122:143),ic::Split,tr("Разделить","Separate"),Active,tr("Разделение на партии","Stem separation")))stemDialog();
    if(button(take(137),ic::Timer,tr("Найти BPM","Detect BPM"),Fill))analyzeTempo();
    if(button(take(narrow?44:174),ic::Scissors,narrow?"":tr("Обрезать тишину","Trim silence"),Fill,tr("Обрезать тишину","Trim silence"))){
        prompt(tr("Порог тишины, dBFS","Silence threshold, dBFS"),fmt("%.0f",threshold),[this,id](string v){
            threshold=clamp(std::stof(v),-96.f,-6.f);
            editClip(id,tr("Обрезка тишины","Trim silence"),[this](Clip& c){trimSilence(c,threshold,.012,doc);});
        });
    }
    if(button(take(149),ic::AudioLines,tr("Норма пика","Peak level"),Fill)){
        prompt(tr("Пик клипа, dBFS","Clip peak, dBFS"),"-1",[this,id](string s){
            float target=clamp(std::stof(s),-60.f,0.f);
            editClip(id,tr("Пик клипа","Clip peak"),[target](Clip& c){
                auto& source=*c.src;
                auto first=frames(c.offset,source.rate),end=std::min(source.count,frames(c.offset+c.duration*c.speed,source.rate));
                float peak=0;for(auto i=first;i<end;++i)peak=std::max(peak,source[i].peak());
                if(peak>1e-7)c.gain=clamp(target-toDb(peak),-96.f,36.f);
            });
        });
    }
}
void Studio::stretch(){
    auto* c=current();if(!c||!c->src||!track()||track()->frozen)return;
    stretchLength=float(c->duration);stretchPitch=0;tempoGuess=float(doc.tempoAt(c->start));
    show(Window::Stretch);
}
void Studio::stretchPanel(R b){
    auto* c=current();if(!c||!c->src){close();return;}
    text(b.top(26),c->name,15,pal.text,Strong);
    text(b.top(26).end(163),timecode(c->duration),14,pal.muted,Mono,Right);
    float min=std::max(.01f,float(c->duration*c->speed*.125)),max=float(c->duration*c->speed*8);
    auto row=[&](float y,const char* label,float& v,const Param& p,string value){
        auto a=b.sub(0,y,b.w,31);
        text(a.left(175),label,14,pal.text);
        fader(a.sub(184,0,a.w-328,31),v,p,pal.accent,false,false,false);
        if(button(a.end(121),nullptr,value,Fill,{},13)){
            prompt(label,fmt("%.5f",v),[this,&v,p](string s){
                std::replace(s.begin(),s.end(),',','.');v=p.safe(std::stof(s));show(Window::Stretch);
            });
        }
    };
    row(40,tr("Длина в секундах","Length in seconds"),stretchLength,valueParam("",min,max,1,.001f,Unit::Second,true),timecode(stretchLength));
    row(83,tr("Высота в полутонах","Pitch in semitones"),stretchPitch,valueParam("",-24,24,0,.01f,Unit::Semitone),fmt("%+.2f st",stretchPitch));
    toggle(b.sub(0,127,b.w,29),tr("Сохранять форманты","Preserve formants"),stretchFormant);
    auto commands=b.sub(0,173,b.w,31);
    text(commands.left(140),tr("На сетку проекта","Fit project grid"),14,pal.text);
    for(int i=0;i<4;++i){
        int n=(1<<i);
        if(button(commands.sub(148+i*103,0,95,31),nullptr,fmt(tr("%d такт.","%d bars"),n),Fill))stretchLength=clamp(float(doc.spanTime(c->start,n*doc.meterAt(c->start).quarters())),min,max);
    }
    paragraph(b.sub(0,224,b.w,44),tr("Изменения запишутся в отдельный 32-битный WAV. Исходный файл останется на месте.",
        "The result is written to a separate 32-bit WAV. The source file stays intact."),14,pal.muted);
    auto apply=b.foot(36).end(174);
    text(b.foot(36).left(222),fmt("%.2f ×   ·   %.1f BPM",stretchLength/c->duration,doc.tempoAt(c->start)),14,pal.accent,Mono);
    if(button(apply,ic::Check,tr("Применить","Apply"),Primary)){
        job(tr("Растягиваю аудио","Stretching audio"),[this,clip=*c](const Progress& cb){
            auto result=bakeStretch(clip,paths,paths.data/"Processed",stretchLength,stretchPitch,stretchFormant,cb);
            return [this,result]{editClip(result.id,tr("Темп и высота","Time and pitch"),[&](Clip& c){c=result;});if(autoFit)fit();};
        });
    }
}
void Studio::analyzeTempo(){
    auto* c=current();if(!c||!c->src)return;
    job(tr("Ищу темп и удары","Detecting tempo and hits"),[this,c=*c](const Progress& cb){
        auto result=detectRhythm(c,cb);
        return [this,r=std::move(result)]()mutable{
            rhythm=std::move(r);tempoGuess=rhythm.bpm>0?float(rhythm.bpm):float(doc.tempoAt(current()?current()->start:cursor));show(Window::Tempo);
        };
    });
}
void Studio::rhythmPanel(R b){
    auto* c=current();if(!c||!c->src){close();return;}
    auto top=b.top(51);
    text(top.left(241),fmt("%.1f BPM",tempoGuess),28,pal.mint,Mono);
    if(button(top.sub(187,9,47,30),nullptr,"÷ 2",Fill))tempoGuess=std::max(30.f,tempoGuess*.5f);
    if(button(top.sub(239,9,47,30),nullptr,"× 2",Fill))tempoGuess=std::min(320.f,tempoGuess*2);
    text(top.end(217),fmt(tr("Транзиентов · %d","Transients · %d"),int(rhythm.hits.size())),14,pal.muted,Strong,Right);
    R chart=b.sub(0,64,b.w,88);
    box(chart,pal.graph,5);waveform(chart,*c,pal.mint,true);
    for(auto time:rhythm.hits)box({chart.x+chart.w*time/c->duration,chart.y,1,chart.h},alpha(pal.gold,122));
    auto label=rhythm.bpm>0?fmt(tr("Оценка периодичности %.0f%%. При необходимости уточните темп.","Periodicity %.0f%%. Adjust the estimate if necessary."),rhythm.confidence*100.):
        tr("Не удалось уверенно определить темп. Задайте его вручную.","No reliable tempo detected. Set it manually.");
    text(b.sub(0,160,b.w,25),label,14,pal.muted);
    fader(b.sub(5,189,b.w-10,23),tempoGuess,valueParam("BPM",30,320,120,.1f),pal.accent,false,false,false);
    const char* labels[]={tr("Темп проекта","Set BPM"),tr("Подогнать","Warp to BPM"),tr("В MIDI","To MIDI"),tr("Нарезать","Slice")};
    for(int i=0;i<4;++i){
        auto w=b.w/4;
        if(button(b.foot(35).sub(i*w,0,w-6,35),nullptr,labels[i],i>=2&&rhythm.hits.empty()?Disabled:i==0?Primary:Fill))useRhythm(i);
    }
}
void Studio::useRhythm(int mode){
    auto* c=current();if(!c)return;
    close();
    if(mode==0)applyTempo(tempoGuess);
    if(mode==1){stretch();stretchLength=float(doc.spanTime(c->start,c->duration*tempoGuess/60.));}
    if(mode==2){
        auto clip=Clip::pattern(c->start,doc.spanBeats(c->start,c->duration),doc);
        clip.notes=notesForHits(rhythm,doc,36,c->start);clip.name=c->name+" · MIDI";clip.scene=0;
        rememberChange(tr("Ритм в MIDI","Hits to MIDI"));
        auto& t=doc.addTrack(clip.name);t.instrument=Instrument::Drums;t.clips.push_back(clip);selectClip(clip.id,true);
    }
    if(mode==3&&track()&&!track()->frozen){
        auto original=*c;
        auto* t=track();
        vector<Clip> parts;
        double pos=original.start;
        for(auto hit:rhythm.hits){
            double next=original.start+hit;
            if(next-pos<.018||next>original.end()-.015)continue;
            parts.push_back(original.section(pos,next,doc));pos=next;
            if(parts.size()>=2047)break;
        }
        parts.push_back(original.section(pos,original.end(),doc));
        rememberChange(tr("Нарезка по ударам","Slice at transients"));
        *c=parts.front();c->id=original.id;
        for(size_t i=1;i<parts.size();++i){
            auto& slice=parts[i];slice.name+=" "+std::to_string(i+1);slice.scene=t->freeScene();t->clips.push_back(std::move(slice));
        }
        t->sort();message(fmt(tr("Фрагментов · %d","Slices · %d"),int(parts.size())));
    }
}
}
