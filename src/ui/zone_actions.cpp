#include "studio.hpp"
namespace ml::ui {
void Studio::openZones(Id id){
    if(recording()){message(tr("Сначала завершите запись","End recording first"),true);return;}
    if(!id)if(auto* t=track();t&&(t->instrument==Instrument::Multi||!t->layers.empty()||(current()&&current()->midi)))id=t->id;
    auto* t=doc.track(id);
    if(t&&t->frozen){message(tr("Сначала разморозьте дорожку","Unfreeze this track first"),true);return;}
    if(!t&&doc.tracks.size()>=maxTracks){message(tr("Достигнут предел дорожек","Track limit reached"),true);return;}
    if(transport.playing())pause();else panic();
    closeWriting();stopCue();
    zones={};auto& d=zones;
    d.voice.name=tr("Мультисэмплер","Multisampler");d.voice.activate(Instrument::Multi);
    d.voice.volume=0;
    if(t){
        d.voice.name=t->name;d.target=t->id;d.voice.tune=t->tune;
        d.bank=t->layers.read();
    }
    zoneChoose(0);show(Window::Zones);
}
void Studio::zoneChoose(int index,bool reveal){
    auto& d=zones;
    samplerZoom=1;samplerScroll=0;
    if(d.bank.empty()){d.choice=d.scroll=0;zoneStop();return;}
    d.choice=clamp(index,0,int(d.bank.size())-1);
    auto& row=d.bank[d.choice];d.lastSettings=row.zone;
    if(reveal)d.scroll=clamp(d.scroll,std::max(0,d.choice-5),d.choice);
    d.previewKey=clamp(int(row.zone.root),row.keys.lo,row.keys.hi);
    if(row.keys.weight(d.previewKey)<=0)d.previewKey=(row.keys.lo+row.keys.hi)/2;
    if(!row.vel.contains(int(d.velocity))||row.vel.weight(int(d.velocity))<=0)
        d.velocity=float((row.vel.lo+row.vel.hi+1)/2);
    if(d.solo)d.refresh=true;
    d.warning.clear();
}
void Studio::zoneLoad(Files files,bool replace){
    if(files.empty()||busy()||recording())return;
    if(!prefs.videoImport&&std::any_of(files.begin(),files.end(),[](auto& f){return isVideo(f);})){
        message(tr("Извлечение аудио из видео отключено в настройках","Video import is disabled in preferences"),true);return;
    }
    bool sfz=files.size()==1&&ext(files[0])==".sfz";
    auto& s=zones;
    if(replace&&(files.size()!=1||sfz||s.bank.empty())){
        message(tr("Для замены зоны выберите один аудиофайл","Choose one audio file to replace a zone"),true);return;
    }
    zoneStop();
    auto work=std::move(s);
    job(sfz?tr("Загружаю инструмент SFZ","Loading an SFZ instrument"):tr("Загружаю зоны","Loading samples"),
        [this,d=std::move(work),files=std::move(files),replace,sfz](const Progress& cb)mutable->Action{
        try{
            int base=int(d.bank.size());
            auto bank=multisample::import(files,multisample::Layout(d.layout),int(d.first),paths,cb);
            if(!replace&&base+bank.layers.size()>maxLayers)throw Error(tr("Предел инструмента — 1024 зоны","Limit of 1024 zones per instrument"));
            if(replace){
                auto& row=d.bank.at(d.choice);auto& next=bank.layers.front();
                row.src=next.src;row.file=next.file;row.name=next.name;row.token=newId();row.zone.stream=next.zone.stream;
            }else{
                if(!base&&!d.target)d.voice.name=sfz?utf8(files[0].stem()):files.size()==1?bank.layers.front().name:tr("Мультисэмплер","Multisampler");
                for(auto& row:bank.layers)d.bank.push_back(std::move(row));
                d.choice=base;
                d.view=0;
            }
            d.messages=std::move(bank.messages);d.showNotes=false;d.warning.clear();
        }catch(const Cancelled&){}
        catch(const std::exception& e){d.warning=e.what();}
        return [this,d=std::move(d),folder=files.front().parent_path()]()mutable{
            zones=std::move(d);
            if(zones.warning.empty()){prefs.mediaPath=folder;zoneChoose(zones.choice);}
            show(Window::Zones);
        };
    });
}
void Studio::zoneArrange(bool overlap){
    auto& d=zones;
    if(d.bank.empty())return;
    try{
        auto rows=d.bank;
        if(!overlap)multisample::arrange(rows,multisample::Layout(d.layout),int(d.first));
        else multisample::spread(rows,int(d.fade),d.view==1);
        d.bank=std::move(rows);d.refresh=true;
        if(!overlap)d.view=d.layout==int(multisample::Layout::Velocity)?1:0;
        zoneChoose(d.choice);
    }catch(const std::exception& e){d.warning=e.what();}
}
void Studio::zoneStop(){
    auto& d=zones;
    d.held=-1;d.notes={};d.sustain=false;
    stopCue();
}
void Studio::zonePublish(){
    auto& d=zones;
    if(d.bank.empty())return;
    Project sample;sample.rate=doc.rate;sample.master.fx.clear();
    auto& voice=sample.tracks.emplace_back(d.voice);
    if(d.solo){
        auto row=d.bank[d.choice];row.muted=false;row.sequence=row.step=1;
        voice.layers.push_back(std::move(row));
    }else voice.layers=d.bank;
    Monitor m;m.armed=voice.id;m.audition=true;
    m.gainDb=monitor.gainDb;m.mute=monitor.mute;m.dim=monitor.dim;
    transport.publish(sample,m);
    graphDirty=true;d.published=clock;d.refresh=false;
}
void Studio::zonePreview(MidiEvent e){
    auto& d=zones;int type=e.status&240;
    if(d.bank.empty()||e.key>127||e.value>127)return;
    if(type==144&&e.value){
        d.notes[e.key]=true;d.previewKey=e.key;d.velocity=float(e.value);
    }else if(type==144||type==128)d.notes[e.key]=false;
    else if(type==176){
        if(e.key==64)d.sustain=e.value>=64;
        if(e.key==120||e.key==123){zoneStop();return;}
    }
    if(!cuePlay||!transport.playing()){
        if(type!=144||!e.value)return;
        zonePublish();pauseAt=edit.cursor;cuePlay=true;transport.play(0,true);wasPlaying=true;
        if(d.sustain)transport.midi({0,176,64,127});
    }else if(d.refresh)zonePublish();
    d.last=clock;transport.midi(e);
}
void Studio::zoneApply(){
    auto& d=zones;
    if(d.bank.empty())return;
    auto* t=doc.track(d.target);
    bool creating=!d.target;
    if((!creating&&(!t||t->frozen))||(creating&&doc.tracks.size()>=maxTracks)){
        message(tr("Канал недоступен","Track is unavailable"),true);return;
    }
    zoneStop();
    rememberChange(tr("Мультисэмплер","Multisampler"));
    if(creating){
        edit.clear();
        t=&doc.addTrack(d.voice.name);
        double start=snap(cursor);
        auto c=Clip::pattern(start,doc.meterAt(start).quarters()*4,doc);
        c.scene=0;t->clips.push_back(std::move(c));
        laneScroll=std::max(0,int(doc.tracks.size())-std::max(1,int(laneArea.h/laneH)));
    }
    t->tune=d.voice.tune;
    t->layers=std::move(d.bank);t->activate(Instrument::Multi);
    auto id=t->id;int root=d.previewKey;
    close();monitor.armed=id;keyboard=true;edit.track=id;focusBus(id);
    if(creating){
        selectClip(t->clips.front().id,true);
        baseKey=clamp(root-5,0,108);octave=clamp(root/12-1,-1,8);
        if(doc.duration()>viewStart+span||doc.tracks.size()==1)fit();
    }
    message(fmt(tr("Зон в инструменте  %d   ·   Ctrl + Z для отмены","%d zones saved   ·   Undo with Ctrl + Z"),int(t->layers.size())));
}
}
