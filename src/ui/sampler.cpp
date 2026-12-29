#include "studio.hpp"
namespace ml::ui {
namespace {
void focusRegion(const SampleZone& z,float& zoom,float& offset){
    zoom=float(clamp(.88/(z.end-z.start),1.,32768.));
    offset=float(clamp(.5*(z.start+z.end)-.5/zoom,0.,1.-1./zoom));
}
int pageFor(int key,int count){
    return key<4?0:std::min(128-count,4+(key-4)/count*count);
}
}
void Studio::samplerCommand(){
    if(recorder.active()||recordMidi||recordingSession)return;
    if(current()&&!current()->midi){openSlicer();return;}
    if(!current()){message(tr("Выберите аудио для нарезки или клип MIDI для сэмплера","Select audio to slice or a MIDI clip to open the sampler"));return;}
    auto* t=track();if(!t)return;
    if(t->instrument==Instrument::Multi){openZones(t->id);return;}
    int key=36;
    if(t->instrument==Instrument::Sample)key=-1;
    else if(!t->pads.empty())key=t->pads.begin()->first;
    openSampler(t->id,key);
}
void Studio::openSampler(Id id,int note){
    auto* t=doc.track(id);
    if(!t||t->frozen){message(tr("Сначала разморозьте дорожку","Unfreeze this track first"));return;}
    if(recorder.active()||recordMidi||recordingSession)return;
    if(monitor.armed!=id)panic();
    monitor.armed=id;graphDirty=true;
    samplerTrack=id;editingPads=note>=0;
    padKey=clamp(note,0,127);padBank=pageFor(padKey,16);padRects.fill({});
    samplerZoom=1;samplerScroll=0;
    if(editingPads){
        stepBank=pageFor(padKey,8);
        if(auto it=t->pads.find(padKey);it!=t->pads.end())focusRegion(it->second.zone,samplerZoom,samplerScroll);
    }
    auto kind=editingPads?Instrument::Pads:Instrument::Sample;
    if(t->instrument!=kind&&(editingPads?!t->pads.empty():bool(t->sampler))){
        rememberChange(tr("Инструмент","Instrument"));t->activate(kind);
    }
    show(Window::Sampler);
}
void Studio::assignSamples(const vector<shared_ptr<Source>>& list,Id id,int note){
    auto* t=doc.track(id);
    if(!t||t->frozen||list.empty())return;
    rememberChange(tr("Загрузить сэмплы","Load samples"));
    if(note<0){
        t->sampler=list.front();t->sampleFile=t->sampler->file;
        t->sample=SampleZone{.gain=-3.54f,.mode=SampleMode::Gate};t->activate(Instrument::Sample);
    }else{
        int pos=note;
        for(auto& src:list){
            if(pos>=128)break;
            t->pads[pos++]={src->file,src,{},utf8(src->file.stem())};
        }
        t->activate(Instrument::Pads);
    }
    keyboard=true;openSampler(id,note);
}
void Studio::loadPads(Files files,Id id,int note){
    if(files.empty()||note>127||!doc.track(id))return;
    if(files.size()>size_t(note<0?1:128-note)){
        message(tr("Выберите меньше файлов или начните с более низкой ноты","Select fewer files or start on a lower note"),true);return;
    }
    if(!prefs.videoImport&&std::any_of(files.begin(),files.end(),[](auto& f){return isVideo(f);})){
        message(tr("Извлечение аудио из видео отключено в настройках","Video import is disabled in preferences"),true);return;
    }
    job(tr("Загружаю сэмплы","Loading samples"),[this,files=std::move(files),id,note](const Progress& cb){
        vector<shared_ptr<Source>> sources;
        for(auto& file:files){
            auto s=importMedia(file,paths,[&](float v){ml::progress(cb,(sources.size()+v)/files.size());});
            sources.push_back(s);
        }
        return [this,id,note,sources=std::move(sources)]{assignSamples(sources,id,note);};
    });
}
void Studio::padFromClip(Id id,int note,Id clip){
    auto [src,c]=doc.find(clip);
    auto* t=doc.track(id);if(!t||t->frozen||!src||!c||!c->src)return;
    auto sample=c->src;
    auto single=sliceToPads(*c,doc,std::array<double,1>{0.});
    auto zone=single.pads.begin()->second.zone;
    assignSamples({sample},id,note);
    if(note<0){t->sample=zone;t->sample.mode=SampleMode::Gate;t->sampleFile=c->file;}
    else t->pads[note]={c->file,sample,zone,c->name};
}
void Studio::padPanel(R b){
    auto* t=doc.track(samplerTrack);
    if(!t||t->frozen){close();return;}
    auto header=b.top(32);
    if(button(header.left(144),ic::Grid2x2,tr("Пэды","Pads"),editingPads?Active:Fill)&&!editingPads){openSampler(t->id,36);return;}
    if(button(header.sub(150,0,150,32),ic::Piano,tr("Клавиши","Keyboard"),!editingPads?Active:Fill)&&editingPads){openSampler(t->id,-1);return;}
    int note=editingPads?padKey:-1;
    if(button(header.sub(306,0,126,32),ic::Layers,tr("Зоны","Zones"),Fill,tr("Мультисэмплер · Ctrl + Alt + J","Multisampler · Ctrl + Alt + J"))){openZones(t->id);return;}
    text(header.sub(445,0,header.w-759,32),t->name,14,pal.text,Strong);
    auto from=header.end(303).left(157);
    if(button(from,ic::AudioLines,tr("Из клипа","From clip"),Fill)){
        Choices rows;
        for(auto& track:doc.tracks)for(auto& part:track.clips)if(!part.midi&&part.src)
            rows.emplace_back(track.name+" / "+part.name,[this,id=t->id,note,c=part.id]{padFromClip(id,note,c);},ic::AudioWaveform,timecode(part.start,false));
        if(rows.empty())message(tr("В проекте нет аудиоклипов","No audio clips in this project"));
        else pop(std::move(rows),from,290);
    }
    auto load=[&]{
        choose(Pick::Open,tr("Сэмплы","Samples"),mediaFilter(),prefs.mediaPath,editingPads,
            [this,id=t->id,note](Files files){loadPads(std::move(files),id,note);});
    };
    if(button(header.end(140),ic::FolderOpen,tr("Загрузить","Load"),Active))load();
    R body=b.sub(0,49,b.w,b.h-100);
    auto play=[&](int k){
        monitor.armed=samplerTrack;graphDirty=true;
        key(k,112);lastKey=k;
    };
    SampleZone* z=&t->sample;
    shared_ptr<Source> src=t->sampler;
    if(editingPads){
        auto left=body.left(std::min(body.w*.36f,325.f));
        body=body.end(body.w-left.w-18);
        auto nav=left.top(28);
        constexpr int pages[]={0,4,20,36,52,68,84,100,112};
        auto switchPage=[&](int val){padBank=val;padKey=val;stepBank=pageFor(val,8);samplerZoom=1;samplerScroll=0;};
        if(button(nav.left(28),ic::ChevronLeft,{},padBank?Fill:Disabled)&&padBank)switchPage(*std::prev(std::lower_bound(std::begin(pages),std::end(pages),padBank)));
        if(button(nav.end(28),ic::ChevronRight,{},padBank<112?Fill:Disabled)&&padBank<112)switchPage(*std::upper_bound(std::begin(pages),std::end(pages),padBank));
        auto bank=nav.pad(36,0);
        if(select(bank,noteName(padBank)+"  –  "+noteName(padBank+15)+fmt("     ·     %d – %d",padBank,padBank+15))){
            Choices list;
            for(int k:pages)list.emplace_back(noteName(k)+" – "+noteName(k+15),[this,k]{padKey=padBank=k;stepBank=pageFor(k,8);samplerZoom=1;samplerScroll=0;},nullptr,fmt("%d – %d",k,k+15),padBank==k);
            pop(std::move(list),bank);
        }
        auto pads=left.sub(0,37,left.w,left.h-71);
        float w=(pads.w+5)/4,h=(pads.h+5)/4;
        for(int i=0;i<16;++i){
            int k=padBank+i;
            auto cell=pads.sub(i%4*w,(3-i/4)*h,w-5,h-5);
            padRects[i]=cell;
            auto it=t->pads.find(k);bool set=it!=t->pads.end();
            bool active=k==padKey,held=noteStart.contains(k);
            C col=set?(it->second.src?colors[(i/4+2*i)%8]:pal.red):pal.faint;
            box(cell,held?alpha(col,180):hot(cell)?pal.hot:active?blend(pal.graph,pal.accent,.19f):pal.graph,5);
            outline(cell,active?pal.accent:pal.line,5,active?1.7f:1.f);
            text(cell.top(23).pad(8,0),noteName(k),12,active?pal.ink:col,Mono);
            if(set){
                auto& slot=it->second;
                if(slot.src&&cell.h>53){
                    Clip c;c.id=(uint64_t(0x71)<<54)|uint64_t(k);c.src=slot.src;c.speed=1;
                    c.offset=slot.zone.start*c.src->duration();c.duration=(slot.zone.end-slot.zone.start)*c.src->duration();
                    waveform(cell.sub(5,21,cell.w-10,cell.h-43),c,col,true);
                }
                text(cell.foot(23).pad(5,0),slot.name,11.5f,pal.text,Strong,Center);
                hint(cell,slot.name+"  ·  "+utf8(slot.file.filename()));
            }else glyph(cell,ic::Plus,pal.border,17);
            if(hot(cell))pointer();
            if(hit(cell)){
                padKey=k;stepBank=pageFor(k,8);samplerZoom=1;samplerScroll=0;
                if(set&&it->second.src){focusRegion(it->second.zone,samplerZoom,samplerScroll);play(k);}
                else if(dbl){note=k;load();}
            }
            if(context(cell)){
                Choices actions;
                actions.emplace_back(tr("Загрузить сэмпл","Load sample"),[this,k]{
                    choose(Pick::Open,tr("Сэмплы","Samples"),mediaFilter(),prefs.mediaPath,true,[this,id=samplerTrack,k](Files files){loadPads(std::move(files),id,k);});
                },ic::FolderOpen);
                if(k!=padKey&&t->pads.contains(padKey))actions.emplace_back(tr("Копия выбранного пэда","Copy selected pad here"),[this,k]{
                    if(auto* t=doc.track(samplerTrack);t&&t->pads.contains(padKey)){
                        rememberChange(tr("Копия пэда","Copy pad"));t->pads[k]=t->pads.at(padKey);padKey=k;
                    }
                },ic::Copy);
                if(set)actions.emplace_back(tr("Очистить пэд","Clear pad"),[this,k]{
                    if(auto* t=doc.track(samplerTrack)){rememberChange(tr("Очистить пэд","Clear pad"));t->pads.erase(k);}
                },ic::Trash2);
                popup(std::move(actions),mouse);
            }
        }
        text(left.foot(26),tr("Щелчок — играть   ·   ПКМ — действия","Click to play   ·   Right click for actions"),12,pal.muted,Regular,Center);
        auto it=t->pads.find(padKey);z=it==t->pads.end()?nullptr:&it->second.zone;src=z?it->second.src:nullptr;
    }
    if(z&&src)samplePanel(body,*t,*z,src,editingPads);
    else{
        box(body,pal.graph,7);
        glyph({body.cx()-18,body.cy()-70,36,39},ic::AudioLines,pal.accent,30);
        text({body.x,body.cy()-22,body.w,29},editingPads?tr("Перетащите аудиофайлы на пэд","Drop audio files on a pad"):tr("Перетащите звук для клавиш","Drop a sound for the keyboard"),17,pal.ink,Strong,Center);
        text({body.x,body.cy()+10,body.w,25},editingPads?tr("Несколько файлов займут соседние ноты","Multiple files fill consecutive notes"):tr("Один сэмпл можно играть по всему диапазону","Play the same sample across the keyboard"),13,pal.muted,Regular,Center);
        if(button({body.cx()-99,body.cy()+46,198,33},ic::FolderOpen,tr("Выбрать файл","Choose file"),Active))load();
    }
    auto footer=b.foot(35);
    line(b.x,footer.y-8,b.right(),footer.y-8,pal.line);
    bool listen=monitor.audition&&transport.playing();
    if(button(footer.left(137),listen?ic::Square:ic::Play,listen?tr("Стоп","Stop"):tr("Проверить","Audition"),src?Fill:Disabled)){
        if(listen)pause();else play(editingPads?padKey:int(t->sample.root));
    }
    if(src&&z){
        auto duration=(z->end-z->start)*src->duration()/z->speed;
        text(footer.sub(154,0,footer.w-338,35),timecode(duration)+"    ·    "+hz(float(src->rate))+"    ·    "+utf8(src->file.filename()),12.5f,pal.text,Mono);
    }
    if(button(footer.end(167),ic::Check,tr("Готово","Done"),Primary))close();
}
void Studio::samplePanel(R b,Track& t,SampleZone& z,const shared_ptr<Source>& src,bool pads,bool layered){
    auto modifyZone=[this,pads,k=padKey,layered](const std::function<void(SampleZone&)>& fn){
        if(layered){
            if(zones.choice>=int(zones.bank.size()))return;
            auto& target=zones.bank[zones.choice].zone;
            fn(target);target.constrain();zones.refresh=true;return;
        }
        auto* t=doc.track(samplerTrack);
        if(!t||(pads&&!t->pads.contains(k)))return;
        auto& z=pads?t->pads.at(k).zone:t->sample;
        rememberChange(tr("Сэмплер","Sampler"));fn(z);z.constrain();
    };
    R bar=b.top(28);
    vector<string> modes={tr("По клавише","Gate"),"One-shot",tr("Петля","Loop"),"Ping-pong"};
    auto mode=bar.left(138);
    if(select(mode,modes[int(z.mode)],tr("Воспроизведение","Playback")))
        options(mode,modes,int(z.mode),[=](int i){modifyZone([=](SampleZone& z){z.mode=SampleMode(i);});});
    R filter=bar.sub(144,0,131,28);
    vector<string> filters={tr("Без фильтра","Filter off"),tr("Фильтр НЧ","Low-pass"),tr("Фильтр ВЧ","High-pass"),tr("Полосовой","Band-pass")};
    if(select(filter,filters[int(z.filter)],tr("Резонансный фильтр","Resonant filter")))
        options(filter,filters,int(z.filter),[=](int i){modifyZone([=](SampleZone& z){z.filter=SampleFilter(i);});});
    auto group=bar.sub(281,0,116,28);
    if(pads){
        if(select(group,z.choke?fmt(tr("Группа %d","Choke %d"),z.choke):tr("Независ.","No choke"),tr("Новый удар прерывает другие пэды той же группы","A new hit cuts off pads in the same group"))){
            vector<string> labels{tr("Независимый","Independent")};
            for(int i=1;i<=16;++i)labels.push_back(fmt(tr("Группа %d","Choke group %d"),i));
            options(group,labels,z.choke,[=](int i){modifyZone([=](SampleZone& z){z.choke=i;});});
        }
    }else{
        if(select(group,tr("Тон · ","Root · ")+noteName(int(z.root)),tr("Опорная нота","Root note"))){
            vector<string> names;for(int k=0;k<128;++k)names.push_back(noteName(k));
            options(group,names,int(z.root),[=](int i){modifyZone([=](SampleZone& z){z.root=float(i);});});
        }
    }
    if(button(bar.end(117),ic::Repeat2,tr("Реверс","Reverse"),z.reverse?Active:Fill))modifyZone([](auto& z){z.reverse=!z.reverse;});
    float kh=clamp(b.h*.205f,69.f,94.f);
    auto knobs=b.foot(kh*2);
    auto zone=b.sub(0,39,b.w,knobs.y-b.y-84);
    box(zone,pal.graph,6);outline(zone,pal.line,6);
    auto graph=zone.inset(6);
    double span=1./samplerZoom;
    if(hot(zone)&&wheel){
        double center=samplerScroll+graph.nx(mouse.x)*span;
        if(!shift)samplerZoom=clamp(samplerZoom*std::pow(1.42f,wheel),1.f,32768.f);
        span=1./samplerZoom;
        samplerScroll=float(clamp(center-graph.nx(mouse.x)*span-(shift?span*.12*wheel:0.),0.,1.-span));wheel=0;
    }
    auto x=[&](double v){return graph.x+graph.w*float((v-samplerScroll)/span);};
    auto at=[&](float v){return clamp(samplerScroll+span*graph.nx(v),0.,1.);};
    Clip view;view.id=0x70e29110e0000000ULL;view.src=src;view.duration=src->duration()*span;view.offset=src->duration()*samplerScroll;
    waveform(graph,view,pal.mint,true);
    auto visible=[&](double v){return clamp(x(v),graph.x,graph.right());};
    box(graph.left(visible(z.start)-graph.x),alpha(pal.base,176));
    box(graph.end(graph.right()-visible(z.end)),alpha(pal.base,176));
    if(z.looped())box({visible(z.loopStart),graph.y,visible(z.loopEnd)-visible(z.loopStart),graph.h},alpha(pal.accent,36));
    auto lineMark=[&](double point,const char* name,int i,bool from,bool loop){
        float px=x(point);if(px<graph.x-.5f||px>graph.right()+.5f)return;
        C col=loop?pal.accent:pal.gold;
        bool narrow=loop?x(z.loopEnd)-x(z.loopStart)<50:x(z.end)-x(z.start)<50;
        float pos=from?px:px-24;
        if(narrow)pos=from?std::max(graph.x,px-24):std::min(graph.right()-24,px);
        R label{pos,loop?graph.bottom()-17:graph.y,24,17};
        line(px,graph.y,px,graph.bottom(),col,1.35f);
        if(!narrow||(std::abs(px-graph.x)>47&&std::abs(px-graph.right())>47)){box(label,col,3);text(label,name,11,pal.base,Strong,Center);}else label={};
        R target{px-7,loop?graph.cy():graph.y,14,graph.h*.5f};
        if(hot(label)||hot(target))pointer(ImGuiMouseCursor_ResizeEW);
        if((hit(label)||hit(target))&&!drag.key){
            if(!layered)rememberChange(tr("Границы сэмпла","Sample region"));
            startDrag(4010+i,float(point));
        }
    };
    if(z.looped()){lineMark(z.loopStart,"L",2,true,true);lineMark(z.loopEnd,"R",3,false,true);}
    lineMark(z.start,"IN",0,true,false);lineMark(z.end,"OUT",1,false,false);
    hint(graph,tr("Сверху — края звука, снизу — петля. Колесо — масштаб, Shift — прокрутка.","Trim at the top and set loop points below. Wheel zooms, Shift scrolls."));
    for(int i=0;i<4;++i)if(active(4010+i)&&down){
        auto v=at(mouse.x);
        double length=std::min(1.,2./src->count);
        if(i==0){bool linked=z.loopStart<=z.start+1e-8;z.start=std::min(std::max(0.,z.end-length),v);if(linked)z.loopStart=z.start;}
        if(i==1){bool linked=z.loopEnd>=z.end-1e-8;z.end=std::max(std::min(1.,z.start+length),v);if(linked)z.loopEnd=z.end;}
        if(i==2)z.loopStart=std::min(z.loopEnd-length,v);
        if(i==3)z.loopEnd=std::max(z.loopStart+length,v);
        z.constrain();if(layered)zones.refresh=true;else updateProject();
    }
    auto tools=zone.foot(0).shift(0,6);tools.h=26;
    text(tools.left(208),timecode(z.start*src->duration())+"  –  "+timecode(z.end*src->duration()),12,pal.text,Mono);
    if(button(tools.end(303).left(91),ic::Scan,tr("Срез","Region"),Fill,tr("По границам сэмпла","Fit sample region"),12)){
        focusRegion(z,samplerZoom,samplerScroll);
    }
    if(button(tools.end(206).left(85),ic::ZoomOut,tr("Весь","All"),Fill,{},12)){samplerZoom=1;samplerScroll=0;}
    if(button(tools.end(115),ic::RotateCcw,tr("Границы","Bounds"),Fill,tr("Вернуть полный файл","Reset sample and loop bounds"),12))
        modifyZone([](auto& z){z.start=z.loopStart=0;z.end=z.loopEnd=1;});
    float w=knobs.w/7;
    int n=0;
    auto dial=[&](float& v,const char* title,float lo,float hi,float def,float step,Unit unit,bool log=false){
        auto a=knobs.sub(w*(n%7),kh*(n/7),w,kh);
        if(knob(a,v,valueParam(title,lo,hi,def,step,unit,log),n<7?pal.accent:pal.mint,!layered)&&layered)zones.refresh=true;
        ++n;
    };
    dial(z.gain,tr("Уровень","Gain"),-72,24,0,.1f,Unit::dB);
    dial(z.pan,tr("Панорама","Pan"),-100,100,0,1,Unit::Percent);
    dial(z.tune,tr("Строй","Tune"),-48,48,0,.01f,Unit::Semitone);
    dial(z.velocity,"Velocity",0,100,100,1,Unit::Percent);
    dial(z.cutoff,tr("Срез","Cutoff"),20,21000,16000,1,Unit::Hz,true);
    dial(z.resonance,tr("Резонанс","Resonance"),.3f,12,.707f,.01f,Unit::Q,true);
    dial(z.crossfade,tr("Стык","Loop fade"),0,500,4,.1f,Unit::Ms);
    dial(pads||layered?z.attack:t.attack,tr("Атака","Attack"),.1f,4000,pads?.2f:4.f,.1f,Unit::Ms,true);
    dial(z.decay,tr("Спад","Decay"),1,9000,150,1,Unit::Ms,true);
    dial(z.sustain,tr("Плато","Sustain"),0,100,100,1,Unit::Percent);
    dial(pads||layered?z.release:t.release,tr("Хвост","Release"),1,8000,pads?75.f:110.f,1,Unit::Ms,true);
    dial(z.fadeIn,tr("Вход","Fade in"),0,2000,0,.1f,Unit::Ms);
    dial(z.fadeOut,tr("Выход","Fade out"),0,2000,0,.1f,Unit::Ms);
    dial(t.tune,tr("Общий","Global"),-48,48,0,.1f,Unit::Semitone);
}
}
