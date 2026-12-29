#include "studio.hpp"
namespace ml::ui {
void Studio::stemDialog(){
    auto* c=current();auto* t=track();
    if(!c||!c->src||!t)return;
    if(t->frozen){message(tr("Сначала разморозьте дорожку","Unfreeze this track first"),true);return;}
    if(!modelInstalled(paths)&&usesModel(stemOptions.mode))stemOptions.mode=StemMode::Transients;
    show(Window::Stems);
}
void Studio::stemPanel(R r){
    auto* c=current();
    if(!c||!c->src){close();return;}
    bool model=modelInstalled(paths);
    auto& o=stemOptions;
    auto header=r.top(29);
    glyph(header.left(23),ic::AudioLines,pal.mint,17);
    text(header.sub(34,0,r.w-214,29),c->name,15,pal.ink,Strong);
    text(header.end(179),timecode(c->duration),13,pal.muted,Mono,Right);
    const Text name[]={{"Вокал и минус","Vocals and backing"},{"4 партии","4 stems"},{"6 партий","6 stems"},
                        {"Центр и стороны","Mid and side"},{"Атаки и тон","Percussive / tonal"},{"Частотные полосы","Frequency bands"}};
    float w=(r.w-18)/3;
    for(int i=0;i<6;++i){
        R b=r.sub((i%3)*(w+9),47+(i/3)*53,w,45);
        bool unavailable=i<3&&!model;
        auto col=unavailable?Disabled:o.mode==StemMode(i)?Active:Fill;
        if(button(b,i<3?ic::Sparkles:i==3?ic::Headphones:i==4?ic::Activity:ic::ChartSpline,name[i].get(),col,{},14))o.mode=StemMode(i);
    }
    bool ai=usesModel(o.mode);
    auto result=r.sub(0,164,r.w,88);
    box(result,pal.graph,7);
    auto names=stemNames(o.mode);
    float unit=(result.w-22)/int(names.size());
    for(size_t i=0;i<names.size();++i){
        auto label=result.sub(11+unit*i,8,unit,36);
        text(label,names[i],13.5f,colors[i],Strong,Center);
        box(label.foot(3).pad(6,0),colors[i],1.5f);
    }
    int rate=ai?44100:c->src->rate;
    auto disk=rate*c->duration*int(names.size())*8./1048576;
    auto about=fmt("WAV 32-bit float   ·   %.1f kHz   ·   %.1f MB   ·   %s",rate*.001,disk,ai?"HTDemucs 6S":"DSP");
    text(result.foot(40),about,12.5f,pal.muted,Mono,Center);
    R row=r.sub(0,264,r.w,34);
    if(ai){
        text(row.left(130),tr("Потоки ЦП","CPU threads"),14,pal.text);
        R amount=row.sub(133,2,101,30);
        if(select(amount,std::to_string(o.threads))){
            Choices list;
            for(int i:{1,2,3,4,6,8})list.emplace_back(std::to_string(i),[this,i]{stemOptions.threads=i;},nullptr,"",i==o.threads);
            pop(std::move(list),amount,92);
        }
        if(o.mode!=StemMode::Vocals)toggle(row.end(362),tr("Добавить остаток в «Остальное»","Add residual to Other"),o.reconstruct);
    }else if(o.mode==StemMode::Bands){
        text(row.left(164),tr("Границы полос","Crossovers"),14,pal.text);
        field(row.sub(246,1,196,32),o.low,valueParam("Hz",30,800,180,1,Unit::Hz,true),false);
        field(row.end(203).pad(0,1),o.high,valueParam("Hz",1600,16000,3500,1,Unit::Hz,true),false);
    }else{
        paragraph(row.shift(0,6),o.mode==StemMode::Transients?
            tr("Атаки выделяются по спектру. Подходит для ударных и ритмических звуков.","Spectral separation emphasizes attacks in drums and rhythmic material."):
            tr("Центр содержит общий сигнал каналов. Стороны содержат их разность.","Mid contains the shared signal. Side contains the difference between channels."),14,pal.muted);
    }
    toggle(r.sub(0,306,r.w,31),tr("Заглушить исходный клип после разделения","Mute the original clip after separation"),stemMute);
    auto note=ai?tr("Обработка локальная. Результат зависит от записи. На слабом ПК лучше начать с короткого фрагмента.",
                     "Runs locally. Results depend on the material. On slower computers try a short section first."):
        model?tr("Быстрый режим не загружает нейросеть. При суммировании дорожек получается сигнал клипа.",
                 "This fast mode leaves the neural model unloaded. Summing the stems restores the clip signal."):
              tr("Для разделения по инструментам добавьте модуль Demucs из установщика. Быстрые режимы доступны сразу.",
                 "Add the Demucs component in the installer for instrument separation. DSP modes are always available.");
    paragraph(r.sub(0,351,r.w,42),note,14,pal.muted);
    auto foot=r.foot(35);
    box(foot.top(1).shift(0,-12),pal.line);
    text(foot.left(foot.w-230),tr("Исходный файл сохранится без изменений","The original file remains intact"),13,pal.muted);
    if(button(foot.end(217),ic::Split,tr("Создать дорожки","Create tracks"),Primary,{},14))separate();
}
void Studio::separate(){
    if(!current()||!current()->src||busy())return;
    if(recordMidi||recorder.active()||recordingSession){message(tr("Остановите запись","Stop recording first"),true);return;}
    auto input=*current();
    if(doc.tracks.size()+stemNames(stemOptions.mode).size()>maxTracks)throw Error(tr("Недостаточно свободных дорожек","Not enough free tracks"));
    if(transport.playing())pause();
    job(tr("Разделение клипа на дорожки","Separating clip into tracks"),[this,input,o=stemOptions,mute=stemMute](const Progress& cb){
        auto result=separateClip(input,paths,o,cb);
        return [this,input,mute,result=std::move(result)]{
            rememberChange(tr("Разделение на партии","Separate stems"));
            if(auto* c=doc.find(input.id).second;c&&mute)c->muted=true;
            size_t first=doc.tracks.size();
            for(auto& part:result){
                auto& dest=doc.addTrack(part.name);
                auto clip=Clip::audio(part.src,input.start);
                clip.name=input.name+" · "+part.name;clip.gain=input.gain;
                clip.fadeIn=input.fadeIn;clip.fadeOut=input.fadeOut;clip.curve=input.curve;clip.inShape=input.inShape;clip.outShape=input.outShape;
                clip.scene=input.scene>=0?input.scene:0;clip.sessionOnly=input.sessionOnly;
                dest.clips.push_back(clip);
            }
            laneScroll=int(first);
            selectClip(doc.tracks[first].clips.front().id);tabId=Tab::Mixer;mixerScroll=int(first);
            message(fmt(tr("Создано дорожек · %d","Tracks created · %d"),int(result.size())));
        };
    });
}
}
