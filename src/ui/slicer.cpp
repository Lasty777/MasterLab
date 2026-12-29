#include "studio.hpp"
namespace ml::ui {
void Studio::openSlicer(){
    auto* c=current();
    if(!c||!c->src||c->midi||c->duration<.01||!track()||track()->frozen){
        message(tr("Выберите аудиоклип на незамороженной дорожке","Select audio on an unfrozen track"));return;
    }
    if(recorder.active()||recordMidi||recordingSession)return;
    if(transport.playing())pause();
    sliceSelected=sliceDivider=0;
    job(tr("Ищу атаки для пэдов","Finding transients for the pads"),[this,c=*c](const Progress& cb){
        auto rhythm=detectRhythm(c,cb);
        return [this,id=c.id,found=std::move(rhythm.hits)]()mutable{
            if(!current()||current()->id!=id)return;
            sliceHits=std::move(found);
            slices=slicePoints(*current(),sliceHits,0,sliceGap*.001);
            if(slices.size()==1){sliceDivider=8;slices=slicePoints(*current(),{},8,0);}
            show(Window::Slice);
        };
    });
}
void Studio::slicePreview(){
    auto* c=current();if(!c||!c->src||slices.empty())return;
    stopCue();
    auto i=clamp(sliceSelected,0,int(slices.size())-1);
    auto a=c->start+slices[i],b=i+1<int(slices.size())?c->start+slices[i+1]:c->end();
    auto clip=c->section(a,b,doc);clip.start=0;clip.muted=clip.sessionOnly=false;
    clip.fadeIn=clip.fadeOut=std::min(.001,clip.duration*.1);
    Project sample;sample.rate=doc.rate;sample.master.fx.clear();sample.addTrack("Slice").clips.push_back(std::move(clip));
    Monitor listen;listen.gainDb=monitor.gainDb;listen.dim=monitor.dim;listen.mute=monitor.mute;
    transport.publish(sample,listen);graphDirty=true;pauseAt=edit.cursor;cuePlay=true;
    transport.play(0);
}
void Studio::commitSlices(){
    auto* c=current();if(!c||!c->src||slices.empty())return;
    if(doc.tracks.size()>=maxTracks){message(tr("Достигнут предел дорожек","Track limit reached"),true);return;}
    auto dest=sliceToPads(*c,doc,slices);
    dest.color=(track()->color+1)%8;dest.output=track()->output;
    if(c->sessionOnly)dest.clips.front().scene=c->scene;
    rememberChange(tr("Нарезка на пэды","Slice to pads"));
    if(muteSliced)c->muted=true;
    doc.tracks.push_back(std::move(dest));close();
    auto& t=doc.tracks.back();
    selectClip(t.clips.front().id,true);focusBus(t.id);monitor.armed=t.id;keyboard=true;
    baseKey=34;stepBank=36;
    laneScroll=std::max(0,int(doc.tracks.size())-std::max(1,int(laneArea.h/laneH)));
    openSampler(t.id,36);
}
void Studio::slicerPanel(R b){
    auto* c=current();if(!c||!c->src||slices.empty()){close();return;}
    auto nav=b.top(31);
    auto reset=[&]{
        stopCue();sliceSelected=0;slices=slicePoints(*c,sliceHits,sliceDivider,sliceGap*.001);
    };
    float x0=0;
    for(int count:{0,4,8,16,24,32,48,64}){
        float w=count?48:123;
        auto name=count?std::to_string(count):tr("По атакам","Transients");
        if(button(nav.sub(x0,0,w,31),nullptr,name,sliceDivider==count?Active:Fill)){
            sliceDivider=count;reset();
        }
        x0+=w+5;
    }
    if(!sliceDivider){
        text(nav.end(257).left(139),tr("Мин. интервал","Minimum interval"),13,pal.text);
        if(field(nav.end(112),sliceGap,valueParam("ms",15,1000,70,1,Unit::Ms,true),false,{},pal.gold,false))reset();
    }else text(nav.end(214),sliceDivider<0?tr("Своя нарезка","Manual slices"):tr("Равные части","Equal slices"),13,pal.muted,Regular,Right);
    float h=b.h-223;
    auto chart=b.sub(0,51,b.w,h);
    box(chart,pal.graph,7);outline(chart,pal.line,7);
    auto wave=chart.pad(8,7);
    int near=-1;float minDist=7;
    auto x=[&](double v){return wave.x+wave.w*float(v/c->duration);};
    auto indexAt=[&](double time){
        return clamp(int(std::upper_bound(slices.begin(),slices.end(),time)-slices.begin())-1,0,int(slices.size())-1);
    };
    auto end=[&](int i){return i+1<int(slices.size())?slices[i+1]:c->duration;};
    sliceSelected=clamp(sliceSelected,0,int(slices.size())-1);
    for(int i=0;i<int(slices.size());++i){
        auto a=x(slices[i]),z=x(end(i));bool on=i==sliceSelected;
        box({a,wave.y,z-a,wave.h},alpha(on?pal.mint:colors[i%8],on?43:13));
        if(i>0&&std::abs(mouse.x-a)<minDist){near=i;minDist=std::abs(mouse.x-a);}
    }
    waveform(wave,*c,pal.mint,true);
    for(int i=0;i<int(slices.size());++i){
        auto px=x(slices[i]);
        C color=i==near||i==sliceSelected?pal.gold:alpha(pal.ink,135);
        line(px,wave.y,px,wave.bottom(),color);
        dl->AddTriangleFilled({px,wave.y},{px+8,wave.y},{px,wave.y+9},color);
        float w=x(end(i))-px;
        if(w>=29)text({px+4,wave.y,w-5,20},fmt("%02d",i+1),11,pal.text,Mono);
    }
    double v=c->duration*wave.nx(mouse.x);
    if(hot(wave)){
        pointer(near>=0?ImGuiMouseCursor_ResizeEW:ImGuiMouseCursor_Hand);
        if(near>0&&rightClick){
            stopCue();slices.erase(slices.begin()+near);sliceSelected=near-1;sliceDivider=-1;
        }else if(near>0&&pressed){
            stopCue();sliceSelected=near;startDrag(4542,float(near));
        }else if(pressed){
            sliceSelected=indexAt(v);
            if((shift||dbl)&&int(slices.size())<maxSlices&&v-slices[sliceSelected]>.002&&end(sliceSelected)-v>.002){
                slices.insert(slices.begin()+sliceSelected+1,v);++sliceSelected;sliceDivider=-1;
            }
            slicePreview();
        }
    }
    if(down&&active(4542)){
        auto n=int(drag.value);
        if(n>0&&n<int(slices.size())){
            auto lo=slices[n-1]+.002,hi=end(n)-.002;
            if(hi>lo){slices[n]=clamp(v,lo,hi);sliceDivider=-1;}
        }
    }
    if(cuePlay&&transport.playing()){
        float px=x(std::min(end(sliceSelected),slices[sliceSelected]+transport.position()));
        line(px,wave.y,px,wave.bottom(),pal.ink,2);
    }
    auto row=b.sub(0,chart.bottom()-b.y+9,b.w,29);
    text(row.left(256),fmt(tr("Пэд %02d из %02d    ·    %s","Pad %02d of %02d    ·    %s"),sliceSelected+1,int(slices.size()),noteName(36+sliceSelected).c_str()),14,pal.mint,Strong);
    text(row.end(357),timecode(slices[sliceSelected])+"   –   "+timecode(end(sliceSelected)),13,pal.text,Mono,Right);
    paragraph(row.shift(0,37),tr("Щелчок — прослушать. Потяните границу для уточнения. Shift + щелчок добавляет срез, правая кнопка убирает его. До 92 пэдов, начиная с ноты MIDI 36.",
        "Click to audition. Drag a marker to refine it. Shift-click to insert a slice and right click a marker to remove it. Up to 92 pads starting at MIDI note 36."),13.5f,pal.muted);
    auto footer=b.foot(37);
    toggle(footer.left(296),tr("Заглушить исходный клип","Mute original clip"),muteSliced);
    if(button(footer.end(337).left(125),cuePlay?ic::Square:ic::Play,cuePlay?tr("Стоп","Stop"):tr("Слушать","Listen"),Fill)){
        if(cuePlay)stopCue();else slicePreview();
    }
    if(button(footer.end(202),ic::Grid2x2,tr("Создать пэды","Create pads"),Primary))commitSlices();
}
}
