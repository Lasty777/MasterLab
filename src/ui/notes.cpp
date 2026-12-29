#include "studio.hpp"

namespace ml::ui {
namespace {
vector<string> instruments(){
    return {tr("Синус","Sine"),tr("Треугольник","Triangle"),tr("Пила","Saw"),tr("Квадрат","Square"),tr("Клавиши","Keys"),tr("Ударные","Drums"),tr("Сэмплер","Sampler"),"VSTi",tr("Пэды","Sample pads"),tr("Синтезатор Poly","Poly synth"),tr("Мультисэмплер","Multisampler")};
}
}
void Studio::selectSampler(Id id){
    if(!doc.track(id)||doc.track(id)->frozen)return;
    choose(Pick::Open,tr("Сэмпл","Sample"),mediaFilter(),prefs.mediaPath,false,[this,id](Files files){
        job(tr("Загружаю сэмпл","Loading sample"),[this,id,path=files.front()](const Progress& cb){
            auto s=importMedia(path,paths,cb);
            return [this,id,s]{
                assignSamples({s},id,-1);
            };
        });
    });
}
void Studio::instrumentChoice(R r,Track& t){
    auto list=instruments();
    auto label=list[int(t.instrument)];
    if(t.instrument==Instrument::Sample&&t.sampler)label=utf8(t.sampleFile.filename());
    if(t.instrument==Instrument::External)for(auto& fx:t.fx)if(fx.enabled&&fx.info.instrument){label=fx.name();break;}
    if(select(r,label,tr("Инструмент на дорожке","Track instrument"))){
        options(r,list,int(t.instrument),[this,id=t.id](int index){
            auto type=Instrument(index);
            if(type==Instrument::Sample){auto* t=doc.track(id);if(t&&t->sampler)openSampler(id,-1);else selectSampler(id);}
            else if(type==Instrument::Pads)openSampler(id,36);
            else if(type==Instrument::Multi)openZones(id);
            else if(type==Instrument::Poly)openInstrument(Fx::Poly,id);
            else if(type==Instrument::External){focusBus(id);effectsPage=1;show(Window::Effects);effectCategory=2;}
            else{
                editTrack(id,tr("Инструмент","Instrument"),[type](Track& t){t.activate(type);});
                monitor.armed=id;panic();
            }
        },186);
    }
}
void Studio::instrument(R b,Track& t){
    box(b,pal.head,6);
    auto left=b.left(std::min(259.f,b.w*.38f)).pad(14,0);
    text({left.x,b.cy()-33,left.w,20},tr("Инструмент","Instrument"),14,pal.text,Strong);
    instrumentChoice({left.x,b.cy()-4,left.w,32},t);
    auto area=b.end(b.w-left.w-59).pad(8,3);
    if(t.instrument==Instrument::Multi){
        auto open=area.sub(0,area.h*.5f-17,area.w*.65f,34);
        if(button(open,ic::Piano,fmt(tr("Зоны  ·  %d","Zones  ·  %d"),int(t.layers.size())),Active))openZones(t.id);
        knob(area.end(area.w*.3f),t.tune,valueParam(tr("Строй","Tuning"),-48,48,0,.1f,Unit::Semitone),pal.accent,true);
        return;
    }
    if(t.instrument==Instrument::Poly||t.instrument==Instrument::External){
        R open{area.x,area.cy()-15,area.w*.47f,30};
        if(button(open,ic::SlidersHorizontal,tr("Параметры","Edit device"),Active)){
            focusBus(t.id,true);for(auto& fx:t.fx)if(fx.enabled&&fx.generator()){focusFx(fx.id);break;}
        }
        if(button(open.shift(area.w*.5f),ic::AudioLines,tr("Арпеджиатор","Arpeggiator"),Fill))defer([this,id=t.id]{openInstrument(Fx::Arp,id);});
        return;
    }
    float w=area.w/3;
    auto dial=[&](int i,float& v,Param p){
        knob(area.sub(w*i,0,w,area.h),v,p,pal.accent,true);
    };
    dial(0,t.attack,valueParam(tr("Атака","Attack"),.1f,4000,4,.1f,Unit::Ms,true));
    dial(1,t.release,valueParam(tr("Затухание","Release"),1,8000,110,1,Unit::Ms,true));
    dial(2,t.tune,valueParam(tr("Строй","Tuning"),-48,48,0,.1f,Unit::Semitone));
}
bool Studio::noNotes(R r,bool drums){
    auto* c=current();
    if(c&&c->midi)return false;
    float x=r.cx(),y=r.cy();
    glyph({x-20,y-66,40,40},drums?ic::Grid2x2:ic::Piano,pal.accent,31);
    text({r.x,y-13,r.w,28},tr("Выберите MIDI-клип или создайте новый","Select a MIDI clip or create one"),17,pal.ink,Strong,Center);
    if(button({x-125,y+35,250,35},ic::Plus,drums?tr("Новая драм-машина","New drum machine"):tr("Новая дорожка MIDI","New MIDI track"),Active,{},14))defer([this,drums]{addTrack(true,drums);});
    return true;
}
void Studio::noteSelection(int cmd,int amount){
    auto* c=current();
    if(!c||!c->midi||!track()||track()->frozen)return;
    const auto selected=[this](const Note& n){return selectedNotes.count(n.id)>0;};
    bool all=selectedNotes.empty();
    auto step=1./rollGrid;
    if(cmd==NAll){selectedNotes.clear();for(auto& n:c->notes)selectedNotes.insert(n.id);notesVisible=true;return;}
    if(cmd==NCopy||cmd==NCut||cmd==NDuplicate){
        clipboard.notes.clear();
        for(auto& n:c->notes)if(selected(n)||all)clipboard.notes.push_back(n);
        if(clipboard.notes.empty())return;
        if(cmd==NCopy)return;
    }
    if(cmd==NPaste&&clipboard.notes.empty())return;
    if(cmd==NDelete&&all)return;
    rememberChange(tr("Редактор нот","MIDI editing"));
    if(cmd==NDelete||cmd==NCut){
        std::erase_if(c->notes.edit(),[&](auto& n){return all||selected(n);});
        selectedNotes.clear();selectedNote=0;return;
    }
    if(cmd==NPaste||cmd==NDuplicate){
        double first=1e9,last=0;
        for(auto& n:clipboard.notes){first=std::min(first,n.beat);last=std::max(last,n.beat+n.length);}
        double dx=(cmd==NPaste?pianoCursor:last)-first;
        selectedNotes.clear();
        for(auto note:clipboard.notes){
            note.beat=std::max(0.,note.beat+dx);note.id=newId();
            c->notes.push_back(note);selectedNotes.insert(note.id);selectedNote=note.id;
            c->duration=std::max(c->duration,doc.spanTime(c->start,note.beat+note.length));
        }
        pianoCursor=last+dx;return;
    }
    if(cmd==NQuantize||cmd==NHuman){
        Clip temp;for(auto& n:c->notes)if(all||selected(n))temp.notes.push_back(n);
        if(cmd==NHuman)humanize(temp,.59f);else quantize(temp,step,strength,swing);
        int i=0;
        for(auto& n:c->notes.edit())if(all||selected(n)){
            n=temp.notes[i++];n.beat=std::min(n.beat,std::max(0.,doc.spanBeats(c->start,c->duration)-.01));
        }
        return;
    }
    double start=1e9,end=0;int lo=128,hi=0;
    vector<double> onsets;
    if(cmd==NLegato){
        onsets.reserve(c->notes.size());
        for(auto& n:c->notes)onsets.push_back(n.beat);
        std::sort(onsets.begin(),onsets.end());
    }
    for(auto& n:c->notes)if(all||selected(n)){
        start=std::min(start,n.beat);end=std::max(end,n.beat+n.length);
        lo=std::min(lo,n.key);hi=std::max(hi,n.key);
    }
    for(auto& n:c->notes.edit())if(all||selected(n)){
        if(cmd==NShift)n.key=clamp(n.key+amount,0,127);
        if(cmd==NMove)n.beat=std::max(0.,n.beat+amount*step);
        if(cmd==NMute)n.muted=!n.muted;
        if(cmd==NInvert)n.key=clamp(hi+lo-n.key,0,127);
        if(cmd==NReverse)n.beat=std::max(0.,start+end-n.beat-n.length);
        if(cmd==NStretch){
            double k=amount>0?2.:.5;
            n.beat=start+(n.beat-start)*k;n.length=std::max(.005,n.length*k);
        }
        if(cmd==NLegato){
            double to=doc.spanBeats(c->start,c->duration);
            auto next=std::upper_bound(onsets.begin(),onsets.end(),n.beat+.001);
            if(next!=onsets.end())to=std::min(to,*next);
            n.length=std::max(.01,to-n.beat);
        }
        c->duration=std::max(c->duration,doc.spanTime(c->start,n.beat+n.length));
    }
}
void Studio::noteHeader(R b,Track& t,Clip& c,bool drums){
    float x=b.x;
    auto take=[&](float w){R row{x,b.y,w,b.h};x+=w+6;return row;};
    if(b.w>705)text(take(clamp(b.w*.16f,100.f,215.f)),c.name,14.4f,pal.ink,Strong);
    instrumentChoice(take(133),t);
    bool armed=keyboard&&monitor.armed==t.id;
    if(icon(take(31),ic::Keyboard,tr("Играть на клавиатуре · K","Computer MIDI keyboard · K"),armed)){
        panic();keyboard=!armed;monitor.armed=keyboard?t.id:0;graphDirty=true;
    }
    bool samples=t.instrument==Instrument::Sample||t.instrument==Instrument::Pads||t.instrument==Instrument::Multi;
    auto editSounds=[&]{if(t.instrument==Instrument::Multi)openZones(t.id);else openSampler(t.id,t.instrument==Instrument::Sample?-1:stepBank);};
    if(icon(take(31),samples?ic::Grid2x2:ic::SlidersHorizontal,samples?tr("Открыть сэмплер · Ctrl + J","Open sampler · Ctrl + J"):tr("Настройки инструмента","Instrument settings"))){
        if(samples)editSounds();
        else if(t.instrument==Instrument::Poly)defer([this,id=t.id]{openInstrument(Fx::Poly,id);});
        else if(t.instrument==Instrument::External){
            focusBus(t.id,true);for(auto& slot:t.fx)if(slot.info.instrument&&slot.enabled){focusFx(slot.id);break;}
        }
        else{focusBus(t.id);tabId=Tab::Clip;}
    }
    R step=take(72);
    if(select(step,"1/"+std::to_string(rollGrid*4),tr("Шаг сетки нот","MIDI grid"))){
        Choices options;
        for(int i:{1,2,3,4,6,8,12,16})options.emplace_back(fmt("1/%d",i*4),[this,i]{rollGrid=i;},nullptr,"",i==rollGrid);
        pop(std::move(options),step,111);
    }
    if(button(take(b.w>805?144:35),ic::Magnet,b.w>805?tr("Квантизация","Quantize"):"",Fill,tr("Выровнять ноты по сетке · Ctrl + U","Align notes to grid · Ctrl + U")))noteSelection(NQuantize);
    if(button(take(b.w>732?96:32),ic::WandSparkles,b.w>732?"MIDI":"",Active,tr("Преобразования и лад · Ctrl + P","Transform notes and choose a scale · Ctrl + P")))openTransform();
    auto more=take(34);
    if(icon(more,ic::Ellipsis,tr("Преобразования нот","Note tools")))noteTools(more,t,c);
    if(drums){
        if(b.right()-x>232||(!samples&&t.instrument==Instrument::Drums&&b.right()-x>41)){
            auto connected=patterns::linked(doc,t.id,c)!=0;
            bool label=b.right()-x>317;
            if(button(take(label?124:32),connected?ic::Link2:ic::Grid2x2,
                label?tr("Паттерны","Patterns"):"",connected?Active:Fill,
                tr("Несколько партий · Ctrl + Alt + P","Multi-instrument patterns · Ctrl + Alt + P")))openPatterns();
        }
        if(samples&&b.right()-x>102){
            if(button(b.end(105),ic::AudioWaveform,tr("Сэмплер","Sampler"),Fill))editSounds();
        }else if(!samples&&t.instrument!=Instrument::Drums&&b.right()-x>180&&button(b.end(178),ic::Drum,tr("Включить ударные","Use drum kit"),Active)){
            rememberChange(tr("Ударные","Drums"));t.activate(Instrument::Drums);
        }
    }else{
        float right=b.right();
        if(b.w>900){
            if(icon(b.end(29),ic::ZoomIn,tr("Приблизить","Zoom in")))zoomPiano=std::min(std::max(80.f,float(doc.spanBeats(c.start,c.duration)*rollGrid*.5)),zoomPiano*1.5f);
            if(icon(b.end(62).left(29),ic::ZoomOut,tr("Отдалить","Zoom out")))zoomPiano=std::max(.25f,zoomPiano/1.5f);
            right-=75;
        }
        if(right-x>92){
            auto label=tr("Кривые отдельных нот · Ctrl + Alt + M","Note expression · Ctrl + Alt + M");
            if(button(take(81),ic::ChartSpline,"MPE",notesFor(c).expressive?Active:Fill,label,13,pal.mint))openExpression();
        }
        if(right-x>198){
            text({x+6,b.y,70,b.h},"Swing",13,pal.muted);
            fader({x+70,b.y,83,b.h},swing,valueParam("Swing",0,1,0,.01f),pal.accent,false,false);
            text({x+163,b.y,55,b.h},percent(swing),12,pal.text,Mono);
        }
    }
}
void Studio::noteTools(R b,Track&,Clip&){
    Choices list;
    auto item=[&](const char* title,int action,int amount=0,string key={}){
        list.emplace_back(title,[this,action,amount]{noteSelection(action,amount);},nullptr,key);
    };
    list.emplace_back(tr("Выразительность нот · MPE","Note expression · MPE"),[this]{openExpression();},ic::ChartSpline,"Ctrl Alt M");
    list.emplace_back(tr("Паттерны","Patterns"),[this]{openPatterns();},ic::Grid2x2,"Ctrl Alt P");
    if(auto* c=current();c&&patterns::linked(doc,edit.track,*c)){
        list.emplace_back(tr("Независимый клип","Detach MIDI clip"),[this]{
            if(auto* target=current()){rememberChange(tr("Отвязать от паттерна","Detach from pattern"));target->origin.reset();}
        },ic::Unlink2);
    }
    list.emplace_back(tr("Инструменты MIDI","MIDI transformations"),[this]{openTransform();},ic::WandSparkles,"Ctrl P");
    list.emplace_back(tr("Синтезатор Poly","Poly synth"),[this]{openInstrument(Fx::Poly);},ic::Piano,"Ctrl Shift P");
    list.emplace_back(tr("Арпеджиатор","Arpeggiator"),[this]{openInstrument(Fx::Arp);},ic::AudioLines,"Ctrl Shift A");
    item(tr("Выделить все ноты","Select all notes"),NAll,0,"Ctrl A");
    item(tr("Дублировать","Duplicate"),NDuplicate,0,"Ctrl D");
    item(tr("Человечность","Humanize"),NHuman);
    item(tr("Легато","Legato"),NLegato);
    item(tr("Ретроград","Reverse notes"),NReverse);
    item(tr("Инверсия высоты","Invert pitches"),NInvert);
    item(tr("Растянуть вдвое","Double time range"),NStretch,1);
    item(tr("Сжать вдвое","Halve time range"),NStretch,-1);
    item(tr("Октава вверх","Octave up"),NShift,12);
    item(tr("Октава вниз","Octave down"),NShift,-12);
    list.emplace_back(tr("Сила квантизации","Quantize amount"),[this]{
        exact(tr("Сила квантизации, %","Quantize amount, %"),strength*100,[this](float v){strength=clamp(v*.01f,0.f,1.f);});
    },ic::Magnet,percent(strength));
    list.emplace_back("Swing",[this]{exact("Swing %",swing*100,[this](float v){swing=clamp(v*.01f,0.f,1.f);});},ic::Timer,percent(swing));
    pop(std::move(list),b,232);
}
}
