#include "studio.hpp"

namespace ml::ui {
void Studio::djReset(){
    stopCue();dj.prepared.reset();dj.options.reset();dj.choice=0;dj.cue=0;dj.warning.clear();
}
void Studio::djPair(int which){
    djReset();dj.set.syncLinks();dj.pair=clamp(which,0,std::max(0,int(dj.set.decks.size())-2));
}
void Studio::openDJ(){
    if(recording()){message(tr("Сначала завершите запись","End recording first"));return;}
    if(transport.playing())pause();
    if(dj.options)djReset();
    if(dj.set.decks.empty()){
        vector<Clip> selected;
        for(auto& track:doc.tracks)if(!track.frozen)for(auto& c:track.clips)
            if(c.src&&!c.midi&&edit.selected(c.id))selected.push_back(c);
        if(selected.size()>=2&&selected.size()<=maxDecks){djFiles({},std::move(selected));return;}
    }
    show(Window::AutoMix);
}
void Studio::djSource(R pos){
    Choices list;
    vector<Clip> all;
    for(auto& t:doc.tracks)if(!t.frozen)for(auto& c:t.clips)if(c.src&&!c.midi&&!c.sessionOnly){
        list.emplace_back(t.name+"   /   "+c.name,[this,id=c.id]{
            if(auto* clip=doc.find(id).second)djFiles({},{*clip});
        },ic::AudioLines,timecode(c.duration,false));
        all.push_back(c);
    }
    if(all.empty()){message(tr("В проекте ещё нет аудиоклипов","There are no audio clips in the project"));return;}
    if(all.size()>1&&all.size()+dj.set.decks.size()<=maxDecks){
        list.insert(list.begin(),Choice{});
        list.insert(list.begin(),Choice{tr("Добавить все клипы","Add all clips"),[this,all=std::move(all)]{djFiles({},all);},ic::ListPlus});
    }
    pop(std::move(list),pos,324);
}
void Studio::djFiles(Files files,vector<Clip> clips){
    if(files.empty()&&clips.empty())return;
    if(files.size()==1&&isDJList(files[0])){djOpen(files.front());return;}
    if(files.size()+clips.size()+dj.set.decks.size()>maxDecks){
        message(tr("В одном сете можно использовать до 64 треков","A set can contain up to 64 tracks"),true);
        return;
    }
    djReset();if(!files.empty())prefs.mediaPath=files.front().parent_path();
    job(tr("Автомикс · Измеряю темп, тональность и громкость","AutoMix · Reading beats, key and loudness"),
        [this,files=std::move(files),clips=std::move(clips),allowVideo=prefs.videoImport](const Progress& cb)mutable->Action{
        vector<DJDeck> decks;
        string warning;
        try{
            size_t n=clips.size()+files.size();
            for(size_t i=0;i<n;++i){
                try{
                    auto sub=[&](float v){progress(cb,(i+v*.45f)/n);};
                    Clip c;
                    if(i>=clips.size()){
                        auto file=fs::absolute(files[i-clips.size()]);
                        if(!supported(file)||(isVideo(file)&&!allowVideo))
                            throw Error(tr("Проверьте формат файла и настройки видео","Check the format and the video import setting"));
                        c=Clip::audio(importMedia(file,paths,sub));
                    }else c=clips[i];
                    auto deck=scanDeck(c,[&](float v){progress(cb,(i+.45f+.55f*v)/n);});
                    decks.push_back(std::move(deck));
                }catch(const Cancelled&){throw;}
                catch(const std::exception& e){warning=e.what();}
            }
        }catch(const Cancelled&){return [this]{show(Window::AutoMix);};}
        return [this,decks=std::move(decks),warning=std::move(warning)]()mutable{
            bool wasEmpty=dj.set.decks.empty();
            if(!decks.empty())dj.undo=dj.set;
            for(auto& d:decks)dj.set.decks.push_back(std::move(d));
            djPair(wasEmpty?0:dj.pair);dj.warning=std::move(warning);
            show(Window::AutoMix);
        };
    });
}
void Studio::djPreview(){
    if(!dj.prepared){djBuild(true);return;}
    Project test;test.rate=doc.rate;
    test.tracks=dj.prepared->tracks;
    test.master.fx={Fx::Limiter};
    test.master.fx[0].p[1]=-1;
    test.loop=true;test.loopEnd=test.duration();
    Monitor listen;
    listen.gainDb=monitor.gainDb;listen.dim=monitor.dim;listen.mute=monitor.mute;
    transport.publish(test,listen);graphDirty=true;
    pauseAt=edit.cursor;cuePlay=true;transport.play(clamp(dj.cue,0.,test.loopEnd));
}
void Studio::djBuild(bool preview){
    if(dj.set.decks.size()<2)return;
    if(!preview&&dj.set.decks.size()+doc.tracks.size()>maxTracks){
        dj.warning=tr("Слишком много дорожек в проекте","Track limit exceeded");return;
    }
    stopCue();
    auto settings=dj.set;
    if(preview&&dj.options&&dj.choice>0)dj.options->best.at(dj.choice-1).assign(settings.links[dj.pair]);
    double at=dj.place==1?edit.cursor:dj.place==2?doc.duration():0.;
    job(preview?tr("Готовлю фрагмент перехода","Preparing transition preview"):tr("Создаю дорожки и огибающие","Building tracks and envelopes"),
        [this,preview,set=std::move(settings),at,pair=dj.pair](const Progress& cb)->Action{
        try{
            auto result=mixDJ(set,paths,preview?paths.cache:paths.data/"AutoMix",cb,preview?pair:-1);
            return [this,preview,at,result=std::move(result)]()mutable{
                if(preview){dj.prepared=std::move(result);show(Window::AutoMix);djPreview();return;}
                auto size=doc.tracks.size();
                bool empty=doc.duration()==0;
                auto start=result.start;
                rememberChange(tr("Автомикс","AutoMix"));
                insertDJ(doc,std::move(result),dj.set,at);
                if(empty&&document.empty())doc.title="AutoMix";
                session=expand=false;automation=true;tool=Tool::Select;tabId=Tab::Devices;
                monitor.session.clear();scenePlan.clear();
                edit.clear();edit.track=doc.tracks[size].id;edit.clip=doc.tracks[size].clips.front().id;
                laneScroll=int(size);laneH=94;focusBus(edit.track);fit();
                seek(at+std::max(0.,start-2));
                if(doc.loop&&empty)doc.loop=false;
                message(fmt(tr("Автомикс · %d дорожек. Кривые можно редактировать.","AutoMix · %d tracks. Edit the envelopes in the timeline."),int(dj.set.decks.size())));
                djReset();
            };
        }catch(const Cancelled&){return [this]{show(Window::AutoMix);};}
        catch(const std::exception& e){return [this,s=string(e.what())]{dj.warning=s;show(Window::AutoMix);};}
    });
}
}
