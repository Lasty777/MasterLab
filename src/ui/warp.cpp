#include "studio.hpp"
namespace ml::ui {
void Studio::applyTempo(double tempo){
    tempoPreview=0;commitTempoAt=0;
    tempo=clamp(tempo,30.,320.);
    if(std::abs(tempo-doc.bpm)<1e-6)return;
    if(recorder.active()||recordMidi||recordingSession){message(tr("Сначала завершите запись","End recording first"));return;}
    if(!hasTempoAudio(doc)){
        rememberChange(tr("Темп проекта","Project tempo"));doc.changeTempo(tempo);return;
    }
    if(transport.playing())stop();
    job(tr("Подгоняю клипы Warp к темпу","Synchronizing warped clips"),[this,p=doc,tempo](const Progress& cb)mutable{
        retimeAudio(p,tempo,paths,paths.data/"Processed",cb);
        return [this,next=std::move(p)]()mutable{
            rememberChange(tr("Темп и Warp","Tempo and warp"));
            doc=std::move(next);waves.clear();normalizeSelection();if(autoFit)fit();
        };
    });
}
void Studio::warpDialog(){
    auto* c=current();
    if(!c||!c->src||!track()||track()->frozen){
        message(tr("Выберите аудиоклип на незамороженной дорожке","Choose an audio clip on an unfrozen track"));return;
    }
    if(recorder.active()||recordMidi||recordingSession){message(tr("Сначала завершите запись","End recording first"));return;}
    if(transport.playing())pause();
    warp={};warp.map=makeWarp(*c,doc);
    warp.source=originalAudio(*c,warp.map);warp.source.id=newId();
    warp.source.gain=warp.source.fadeIn=warp.source.fadeOut=0;
    show(Window::Warp);
}
void Studio::stopCue(){
    if(!cuePlay)return;
    transport.stop(false);cuePlay=false;wasPlaying=false;graphDirty=true;
    transport.forgetIfStopped();
}
void Studio::renderWarp(bool preview){
    if(!current())return;
    stopCue();
    auto draft=warp;
    job(preview?tr("Готовлю предпрослушивание","Preparing a preview"):tr("Пересчитываю Warp","Rendering warp"),
        [this,draft=std::move(draft),clip=*current(),preview,bpm=Timebase(doc)](const Progress& cb)mutable->Action{
        try{
            const auto folder=preview?paths.cache/"Warp":paths.data/"Processed";
            auto rendered=applyWarp(clip,draft.map,bpm,paths,folder,cb);
            if(preview){
                std::error_code ec;
                fs::remove(rendered.file,ec);
                return [this,draft=std::move(draft),rendered=std::move(rendered)]()mutable{
                    warp=std::move(draft);warp.warning.clear();show(Window::Warp);
                    Project test;test.rate=doc.rate;test.master.fx.clear();test.loop=true;
                    rendered.start=0;rendered.sessionOnly=rendered.muted=false;test.loopEnd=rendered.duration;
                    test.addTrack("Warp").clips.push_back(std::move(rendered));
                    Monitor listen;listen.gainDb=monitor.gainDb;listen.dim=monitor.dim;listen.mute=monitor.mute;
                    transport.publish(test,listen);graphDirty=true;pauseAt=edit.cursor;cuePlay=true;
                    transport.play(std::max(0.,doc.spanTime(current()->start,warp.preview*warp.map.beats)));
                };
            }
            return [this,c=std::move(rendered)]()mutable{
                editClip(c.id,tr("Метки Warp","Warp markers"),[&](Clip& value){value=std::move(c);});
                if(autoFit)fit();
            };
        }catch(const Cancelled&){
            return [this,draft=std::move(draft)]()mutable{warp=std::move(draft);show(Window::Warp);};
        }catch(const std::exception& e){
            draft.warning=e.what();
            return [this,draft=std::move(draft)]()mutable{warp=std::move(draft);show(Window::Warp);};
        }
    });
}
void Studio::warpDisplay(R r){
    auto& m=warp.map;
    if(!m.src||!m.valid())return;
    const auto& src=*m.src;
    R upper=r.top(102),lower=r.foot(122);
    box(upper,pal.graph,6);box(lower,pal.graph,6);
    auto raw=upper.pad(10,9);auto grid=lower.pad(10,9);
    waveform(raw,warp.source,pal.mint,true);
    auto sx=[&](double v){return raw.x+float(v/m.duration)*raw.w;};
    auto tx=[&](double v){return grid.x+float(v/m.beats)*grid.w;};
    const double interval=4./warp.grid;
    double display=interval;
    while(grid.w*display/m.beats<8)display*=2;
    for(double beat=0;beat<=m.beats+.00001;beat+=display){
        auto x=std::round(tx(beat));
        double q=doc.quarter(current()->start)+beat;auto marker=doc.barAt(q);
        bool bar=std::abs(q-marker.start)<1e-6;
        bool whole=std::abs(std::remainder(q-marker.start,marker.meter.unit()))<1e-6;
        line(x,grid.y,x,grid.bottom(),bar?pal.faint:whole?pal.border:pal.line);
        if(x<grid.right()-34&&((bar&&grid.w*marker.meter.quarters()/m.beats>40)||(whole&&grid.w/m.beats>50)||(grid.w*display/m.beats>48)))
            text({x+4,grid.y-1,53,16},marker.text(q),11.2f,pal.muted,Mono);
    }
    const float h=(grid.h-23)*.46f/clamp(src.peak,.06f,1.f);
    float center=grid.cy()+9;
    line(grid.x,center,grid.right(),center,alpha(pal.accent,80));
    auto sourcePosition=[&](double beat){
        double second=m.sourceAtBeat(beat);
        return frames(m.offset+(m.reverse?m.duration-second:second),src.rate);
    };
    int64_t previous=sourcePosition(0);
    for(int i=1;i<=int(grid.w);++i){
        auto next=sourcePosition(double(i)*m.beats/grid.w);
        auto p=src.overview(std::min(previous,next),std::max(previous,next)+1);
        line(grid.x+i-1,center-h*p.hi,grid.x+i-1,center-h*p.lo+.7f,alpha(pal.accent,198));
        previous=next;
    }
    int near=-1;float distance=10;
    bool overSource=hot(upper);
    for(int i=0;i<int(m.markers.size());++i){
        auto& p=m.markers[i];
        auto d=std::abs(mouse.x-(overSource?sx(p.source):tx(p.beat)));
        if(d<distance&&hot(r)){distance=d;near=i;}
    }
    if(hot(r)){
        pointer(near>=0?ImGuiMouseCursor_ResizeEW:ImGuiMouseCursor_Hand);
        if(rightClick&&near>=0){
            stopCue();m.markers.erase(m.markers.begin()+near);warp.selected=near=-1;
        }
        if(pressed){
            if(shift){
                warp.preview=clamp(overSource?m.beatAtSource(raw.nx(mouse.x)*m.duration)/m.beats:double(grid.nx(mouse.x)),0.,.9999);
                if(cuePlay)transport.seek(doc.spanTime(current()->start,warp.preview*m.beats));
            }else{
                stopCue();warp.warning.clear();
                double source=overSource?raw.nx(mouse.x)*m.duration:m.sourceAtBeat(grid.nx(mouse.x)*m.beats);
                warp.selected=near>=0?near:m.insert(source);
                if(warp.selected>=0)startDrag(825,float(m.markers[warp.selected].beat));
            }
        }
    }
    if(active(825)&&down&&warp.selected>=0&&std::abs(mouse.x-drag.from.x)>1){
        double beat=drag.value+(mouse.x-drag.from.x)*m.beats/grid.w;
        if(!alt&&warp.snap)beat=std::round(beat/interval)*interval;
        m.move(warp.selected,beat);
    }
    for(int i=0;i<int(m.markers.size());++i){
        const auto& p=m.markers[i];float a=sx(p.source),b=tx(p.beat);
        C tint=i==warp.selected||i==near?pal.gold:pal.muted;
        line(a,upper.y+5,a,upper.bottom()-4,alpha(tint,195));
        line(a,upper.bottom()-4,b,lower.y+5,alpha(tint,183),1.4f);
        line(b,lower.y+5,b,lower.bottom()-4,tint,1.4f);
        circ(a,upper.bottom()-4,3.8f,tint);
        dl->AddTriangleFilled({b-5,lower.y+3},{b+5,lower.y+3},{b,lower.y+11},tint);
    }
    double position=cuePlay?doc.spanBeats(current()->start,transport.position()):warp.preview*m.beats;
    if(position>0&&position<=m.beats){
        float x=tx(position),a=sx(m.sourceAtBeat(position));
        line(x,lower.y,x,lower.bottom(),pal.ink,1.6f);line(a,upper.y,a,upper.bottom(),pal.ink,1.6f);
    }
}
void Studio::warpPanel(R b){
    auto* c=current();if(!c||!warp.map.src){close();return;}
    auto& m=warp.map;
    if(doc.tempoMap){
        auto local=doc.window(c->start,m.beats);
        m.tempo=local.bpm;m.rendered=local.tempoMap;
    }
    auto header=b.top(33);
    text(header.left(245),c->name,14.5f,pal.ink,Strong);
    text(header.sub(257,0,124,33),timecode(m.duration),13,pal.mint,Mono);
    text(header.sub(381,0,74,33),tr("Долей","Beats"),13,pal.muted);
    auto len=header.sub(448,0,104,33);
    if(button(len,nullptr,fmt("%.3f",m.beats),Fill,tr("Длительность в долях","Length in beats"),14)){
        stopCue();returnTo=Window::Warp;
        prompt(tr("Длина в долях","Length in beats"),fmt("%.6f",m.beats),[this](string v){
            std::replace(v.begin(),v.end(),',','.');
            double length=std::stod(v);
            double start=current()->start,span=warp.map.duration;
            warp.map.setBeats(clamp(length,doc.spanBeats(start,span/8),doc.spanBeats(start,span*8)));
        });
        return;
    }
    if(button(header.sub(558,0,44,33),nullptr,"÷ 2",Fill,{},13)){
        stopCue();m.setBeats(std::max(doc.spanBeats(c->start,m.duration/8),m.beats/2));
    }
    if(button(header.sub(608,0,44,33),nullptr,"× 2",Fill,{},13)){
        stopCue();m.setBeats(std::min(doc.spanBeats(c->start,m.duration*8),m.beats*2));
    }
    text(header.end(214),fmt("%.1f BPM   ·   %s",doc.tempoAt(c->start),timecode(doc.spanTime(c->start,m.beats)).c_str()),13,pal.accent,Mono,Right);
    warpDisplay(b.sub(0,47,b.w,255));
    R toolbar=b.sub(0,314,b.w,32);
    if(icon(toolbar.left(32),ic::Magnet,tr("Привязка к сетке · Alt — временно без сетки","Grid snap · Alt to bypass"),warp.snap))warp.snap=!warp.snap;
    auto grid=toolbar.sub(38,0,80,32);
    if(select(grid,"1/"+std::to_string(warp.grid))){
        Choices rows;
        for(int i:{1,2,4,8,12,16,24,32,64})
            rows.emplace_back("1/"+std::to_string(i),[this,i]{warp.grid=i;},nullptr,"",i==warp.grid);
        pop(std::move(rows),grid);
    }
    if(button(toolbar.sub(127,0,170,32),ic::ScanLine,tr("По транзиентам","Align transients"),Active,{},13)){
        stopCue();
        auto run=[](WarpDraft& w){quantizeWarp(w.map,w.hits,4./w.grid,w.strength*.01f);w.selected=-1;};
        if(warp.hits.empty()){
            auto draft=warp;
            job(tr("Ищу транзиенты","Finding transients"),[this,draft=std::move(draft),run](const Progress& cb)mutable->Action{
                try{
                    auto r=detectRhythm(draft.source,cb);draft.hits=std::move(r.hits);
                    if(!draft.hits.empty())run(draft);
                    else draft.warning=tr("Транзиенты не найдены. Добавьте метки вручную.","No transients detected. Place markers manually.");
                }catch(const Cancelled&){}
                return [this,draft=std::move(draft)]()mutable{warp=std::move(draft);show(Window::Warp);};
            });
            return;
        }
        run(warp);
    }
    field(toolbar.sub(303,0,80,32),warp.strength,valueParam(tr("Сила привязки ударов","Transient alignment strength"),0,100,100,1,Unit::Percent),false);
    text(toolbar.sub(402,0,64,32),tr("Высота","Pitch"),13,pal.muted);
    if(field(toolbar.sub(467,0,97,32),m.transpose,valueParam(tr("Высота","Pitch"),-24,24,0,.01f,Unit::Semitone),false))stopCue();
    if(toggle(toolbar.sub(581,0,150,32),tr("Форманты","Formants"),m.formant))stopCue();
    if(button(toolbar.end(131),ic::RotateCcw,tr("Сброс","Reset"),Fill,{},13)){
        stopCue();m.markers.clear();m.transpose=0;m.formant=false;m.beats=doc.spanBeats(c->start,m.duration);warp.selected=-1;warp.warning.clear();
    }
    R details=b.sub(0,356,b.w,32);
    toggle(details.left(284),tr("Следовать за темпом проекта","Follow project tempo"),m.follow);
    string data=fmt(tr("Меток  %d","Markers  %d"),int(m.markers.size()));
    if(warp.selected>=0&&warp.selected<int(m.markers.size())){
        auto& p=m.markers[warp.selected];
        data+=fmt(tr("    ·    %.3f с  →  %.3f доли","    ·    %.3f s  →  %.3f beats"),p.source,p.beat);
    }
    text(details.end(485),data,13,pal.gold,Mono,Right);
    auto info=b.sub(0,397,b.w,40);
    if(!warp.warning.empty())paragraph(info,warp.warning,13,pal.red);
    else paragraph(info,tr("Щелчок ставит метку. Потяните её по сетке, удерживая Alt для точности. Правая кнопка удаляет метку. Shift + щелчок задаёт начало прослушивания. Верхняя волна показывает исходник, нижняя — новое расположение звука.",
                          "Click to place a marker. Drag along the grid, hold Alt for precise positioning, or right-click to remove. Shift-click sets the preview start. The top waveform is the source. The lower waveform shows the new timing."),13,pal.muted);
    R foot=b.foot(34);
    if(button(foot.left(160),cuePlay?ic::Square:ic::Play,cuePlay?tr("Стоп","Stop"):tr("Прослушать","Preview"),cuePlay?Active:Fill,{},14)){
        if(cuePlay)stopCue();else renderWarp(true);
        return;
    }
    if(c->warp&&button(foot.sub(174,0,210,34),ic::Undo2,tr("Вернуть исходник","Restore original"),Fill,{},14)){
        auto restored=originalAudio(*c,m);close();editClip(restored.id,tr("Отменить Warp","Restore source"),[&](Clip& c){c=restored;});return;
    }
    if(button(foot.end(324).left(139),nullptr,tr("Отмена","Cancel"),Plain,{},14)){close();return;}
    if(button(foot.end(173),ic::Check,tr("Применить","Apply"),Primary,{},14))renderWarp(false);
}
}
