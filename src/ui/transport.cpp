#include "studio.hpp"
#include "audio/instruments.hpp"
namespace ml::ui {
void Studio::arm(Id id){
    if(recorder.active()||recordMidi)return;
    panic();monitor.armed=monitor.armed==id?0:id;graphDirty=true;
    if(monitor.armed){
        edit.track=id;
        auto* t=track();
        keyboard=t&&std::any_of(t->clips.begin(),t->clips.end(),[](auto& c){return c.midi;});
    }else keyboard=false;
}
void Studio::play(bool free){
    cuePlay=false;
    if(monitor.audition){transport.stop();monitor.audition=false;}
    bool looping=doc.loop&&doc.loopEnd>doc.loopStart;
    if(!free&&(recordMidi||recorder.active()))return;
    double length=doc.duration();
    if(!free&&length<=0&&doc.ref().src&&(modal==Window::Reference||monitor.mode==Monitor::Mode::Reference)){
        monitor.mode=Monitor::Mode::Reference;
        length=std::max(.01,doc.ref().length()-(doc.ref().region()?0.:doc.ref().offset));
    }
    if(!free&&monitor.session.empty()&&length<=0){
        message(tr("Добавьте аудио или MIDI для воспроизведения","Add audio or MIDI to start playback"));return;
    }
    if(!free&&(edit.cursor>=length||(looping&&edit.cursor>=doc.loopEnd)))edit.cursor=looping?doc.loopStart:0.;
    publish(true);
    pauseAt=edit.cursor;follow=prefs.follow;
    liveRun=free||!monitor.session.empty();
    transport.play(edit.cursor,liveRun);
}
void Studio::pause(){
    closeWriting();
    if(recorder.active()||recordMidi||recordingSession){stop();return;}
    if(!monitor.audition&&!cuePlay)edit.cursor=transport.position();
    cuePlay=false;
    transport.stop(false);panic();wasPlaying=false;monitor.audition=false;pauseAt=edit.cursor;
}
void Studio::stop(bool home){
    closeWriting();
    catalog.requestPlay=false;catalog.player.stop();
    if(recorder.active()||recordMidi){
        transport.stop();
        finishRecord();
    }
    if(recordingSession)printPerformance();
    transport.stop();panic();wasPlaying=liveRun=cuePlay=false;monitor.audition=false;
    scenePlan.clear();
    if(!monitor.session.empty()){monitor.session.clear();graphDirty=true;}
    edit.cursor=home?(doc.loop?doc.loopStart:0.):pauseAt;cursor=edit.cursor;
}
void Studio::seek(double at){
    if(recordMidi||recorder.active()||recordingSession)return;
    closeWriting();
    edit.cursor=cursor=clamp(finite(at),0.,86400.);
    if(transport.playing()&&!monitor.audition)transport.seek(edit.cursor);
    pauseAt=edit.cursor;
}
void Studio::toggleLoop(){
    rememberChange(tr("Цикл","Loop"));
    if(edit.range()&&(!doc.loop||edit.a!=doc.loopStart||edit.b!=doc.loopEnd)){
        doc.loopStart=edit.a;doc.loopEnd=edit.b;doc.loop=true;
    }else{
        doc.loop=!doc.loop;
        if(!edit.range()&&doc.loop){
            if(auto* c=current();c&&!c->sessionOnly){doc.loopStart=c->start;doc.loopEnd=c->end();}
            else{doc.loopStart=0;doc.loopEnd=doc.duration();}
        }
    }
    if(doc.loop)seek(doc.loopStart);
}
void Studio::record(){
    if(recorder.active()||recordMidi||recordingSession){stop();return;}
    if(monitor.audition)pause();
    if(session&&prefs.record.source!=RecordSource::Master){
        if(doc.tracks.empty()){message(tr("Сначала добавьте клипы","Add clips first"));return;}
        sessionLog.clear();recordingSession=true;
        sessionStart=transport.playing()?transport.position():edit.cursor;
        for(auto event:monitor.session)if(event.until>sessionStart)sessionLog.push_back(event);
        if(!transport.playing()||!liveRun){edit.cursor=sessionStart;play(true);}
        message(tr("Запись сцен в аранжировку · F9 для завершения","Recording scenes into the arrangement · F9 to finish"));return;
    }
    const auto source=recordSource();
    const auto& options=prefs.record;
    RecordRun run;
    run.active=true;run.print=source==RecordSource::Master;
    const bool multi=source==RecordSource::Multi;
    recordTrack=run.print||multi?0:monitor.armed;
    newInputRevision=-1;
    if(source==RecordSource::Midi&&!doc.track(recordTrack))recordTrack=edit.track;
    auto* armed=doc.track(recordTrack);
    if(armed&&armed->frozen){message(tr("Разморозьте дорожку","Unfreeze this track first"),true);return;}
    if(!multi&&!armed&&doc.tracks.size()>=maxTracks){message(tr("Нет свободной дорожки","Track limit reached"),true);return;}
    run.start=transport.playing()?transport.position():edit.cursor;
    if(options.range!=RecordSpan::Free){
        if(edit.range()){run.start=edit.a;run.end=edit.b;}
        else if(doc.loop&&doc.loopEnd>doc.loopStart){run.start=doc.loopStart;run.end=doc.loopEnd;}
        if(run.end-run.start<.05){
            message(tr("Выделите участок или включите цикл от 50 мс","Select a range or set a loop at least 50 ms long"),true);return;
        }
        run.loop=options.range==RecordSpan::Loop;
        if(run.loop&&armed&&armed->takes.size()>=takeLimit){message(tr("Нет свободных дублей","Take lane limit reached"),true);return;}
    }
    run.start=double(frames(std::max(0.,run.start),doc.rate))/doc.rate;
    run.end=double(frames(run.end,doc.rate))/doc.rate;
    catalog.player.stop();catalog.requestPlay=false;
    run.lead=options.bars*doc.meterAt(run.start).quarters()*60./doc.tempoAt(run.start);
    if(transport.playing())transport.stop();
    for(auto& channel:incoming)channel.clear();
    panic();
    if(source==RecordSource::Midi){
        if(!armed){
            rememberChange(tr("Новая дорожка MIDI","New MIDI track"));recordTrack=doc.addTrack("MIDI").id;
        }
        monitor.armed=edit.track=recordTrack;
        if(!midi.active())keyboard=true;
        recorded=Clip::pattern(run.start,4,doc);recordMidi=true;
    }else{
        run.feed=make_shared<RecordFeed>(run.print?std::max(65536,doc.rate*3):std::max(8192,8*prefs.audio.block));
        if(multi){
            run.inputs=planInputs(doc,listenInputs,prefs.audio.block,run.loop);
            for(auto& row:run.inputs)row.file=availableName(paths.data/"Recordings",fmt("%02d ",row.index+1)+row.name(),".wav");
            std::optional<Project> ready;
            if(std::any_of(run.inputs.begin(),run.inputs.end(),[](auto& row){return row.create;})){
                ready=doc;attachInputs(*ready,run.inputs);
            }
            recorder.start(run.inputs.front().file,doc.rate,prefs.audio,options,run);
            try{
                if(ready){
                    rememberChange(tr("Многоканальная запись","Multitrack recording"));
                    newInputRevision=revision;
                    doc=std::move(*ready);
                }
                monitor.armed=0;keyboard=false;
                edit.track=recordTrack=run.inputs.front().route.track;edit.clip=0;
                for(size_t i=0;i<doc.tracks.size();++i)if(doc.tracks[i].id==recordTrack)laneScroll=int(i);
            }catch(...){recorder.finish();throw;}
        }else{
        if(!run.print&&options.monitor)run.inputTrack=recordTrack?recordTrack:newId();
        auto file=availableName(paths.data/"Recordings",run.print?tr("Мастер","Master"):tr("Запись","Recording"),".wav");
        recorder.start(file,doc.rate,prefs.audio,options,run);
        if(!recordTrack&&!run.print){
            rememberChange(tr("Канал записи","Input channel"));
            auto& t=doc.addTrack(tr("Запись","Recording"));if(run.inputTrack)t.id=run.inputTrack;
            edit.track=recordTrack=monitor.armed=t.id;edit.clip=0;
        }
        }
    }
    if(!run.print&&(run.loop||options.replace))run.replaceTrack=recordTrack;
    monitor.recording=run;
    recordStart=run.start;edit.cursor=recordStart-run.lead;
    try{play(true);}
    catch(...){
        monitor.recording={};edit.cursor=recordStart;recordMidi=false;
        if(recorder.active())recorder.finish();
        throw;
    }
    edit.cursor=pauseAt=recordStart;
}
void Studio::commitRecording(Clip clip,const RecordRun& run,bool replace){
    if(clip.duration<minSpan)return;
    rememberChange(clip.midi?tr("Запись MIDI","Record MIDI"):run.print?tr("Ресэмплинг","Resample"):tr("Запись аудио","Record audio"));
    auto* t=doc.track(recordTrack);if(!t)t=&doc.addTrack(clip.name);
    if(run.print)t->mute=true; // avoid doubling the mix when playback resumes
    auto result=placeRecording(*t,std::move(clip),run,doc,doc.rate,replace);
    if(!result.selected){
        message(tr("Нет дублей. Проверьте диапазон и вход","No takes recorded. Check recording range and input"),true);
        return;
    }
    edit.track=t->id;edit.clip=result.selected;edit.clear();
    if(run.print)message(tr("Мастер записан на заглушённую дорожку","Master recorded to a muted track"));
    if(run.loop)message(fmt(tr("Дублей · %d    Монтаж · Ctrl + Shift + R","%d takes    Comp · Ctrl + Shift + R"),result.passes),false,7);
    if(result.truncated)message(tr("Достигнут предел дублей","Take lane limit reached"),true,7);
    if(current()&&current()->midi)tabId=Tab::Piano;
    fit();
}
void Studio::finishRecord(){
    auto run=std::exchange(monitor.recording,{});
    for(auto& channel:incoming)channel.clear();
    graphDirty=true;
    auto duration=std::max(0.,transport.timeline()-recordStart);
    if(!run.loop&&run.end>run.start)duration=std::min(duration,run.end-run.start);
    if(recordMidi){
        releaseMembers();
        while(!noteStart.empty())key(noteStart.begin()->first,0);
        recordMidi=false;
        if(!recorded.notes.empty()||!recorded.controllers.empty()){
            recorded.duration=std::max(.02,duration);
            auto copy=recorded.section(recorded.start,recorded.end(),doc);
            commitRecording(std::move(copy),run,prefs.record.replace);
        }else message(tr("Не получено нот MIDI","No MIDI notes received"));
    }
    if(recorder.active()){
        auto file=recorder.finish();
        if(file.empty()||duration<minSpan){
            message(tr("Запись остановлена до начала фрагмента","Stopped before the recorded region"));return;
        }
        double delay=run.print?0.:std::max(0.,prefs.audio.recordOffset*.001-run.lead-double(run.feed->graphLatency)/doc.rate);
        double at=recordStart+delay;
        bool replace=!run.print&&prefs.record.replace;
        run.feed.reset();
        if(!run.inputs.empty()){
            for(auto& row:run.inputs)row.monitor.reset();
            job(tr("Подготовка дорожек","Preparing tracks"),[this,at,run,duration,delay,replace](const Progress& cb){
                vector<shared_ptr<Source>> sources;
                for(auto& input:run.inputs){
                    auto src=Source::read(input.file,paths.cache,[&](float f){cb((sources.size()+f)/run.inputs.size());});
                    if(!sources.empty()&&src->count!=sources.front()->count)
                        throw Error(tr("Длина входов различается. Файлы сохранены в Recordings.","Capture lengths differ. Files were saved in Recordings."));
                    sources.push_back(std::move(src));
                }
                return [this,sources=std::move(sources),at,run,duration,delay,replace]{
                    Project ready=doc;
                    Edit selection=edit;selection.clear();selection.clip=0;
                    bool truncated=false;int passes=0;
                    for(size_t i=0;i<sources.size();++i){
                        auto* t=ready.track(run.inputs[i].route.track);
                        if(!t||t->frozen)throw Error(tr("Дорожка недоступна. Файлы сохранены в Recordings.","Track unavailable. Files were saved in Recordings."));
                        auto c=Clip::audio(sources[i],at);
                        c.duration=std::min(c.duration,std::max(0.,duration-delay));
                        if(c.duration<minSpan){message(tr("Слишком короткая запись","Recording is too short"),true);return;}
                        auto result=placeRecording(*t,std::move(c),run,doc,doc.rate,replace);
                        if(!result.selected)throw Error(tr("Не удалось вставить дубли. Файлы сохранены в Recordings.","Could not insert takes. Files were saved in Recordings."));
                        truncated|=result.truncated;passes=result.passes;
                        if(!i){selection.track=t->id;selection.clip=result.selected;}
                        selection.clips.insert(result.selected);
                    }
                    if(newInputRevision!=revision)rememberChange(tr("Многоканальная запись","Multitrack recording"));
                    else updateProject(); // Keep new tracks and their first takes in one undo step.
                    doc=std::move(ready);edit=std::move(selection);fit();
                    auto label=fmt(tr("Записано дорожек · %d","Tracks recorded · %d"),int(sources.size()));
                    if(run.loop)label+=fmt(tr("   Дублей · %d    Ctrl + Shift + R","   Takes · %d    Ctrl + Shift + R"),passes);
                    message(truncated?tr("Достигнут предел дублей","Take lane limit reached"):label,truncated,6);
                };
            },false);return;
        }
        job(tr("Подготовка записи","Preparing recording"),[this,file,at,run,duration,delay,replace](const Progress& cb){
            auto src=Source::read(file,paths.cache,cb);
            return [this,src,at,run,duration,delay,replace]{
                auto c=Clip::audio(src,at);
                c.duration=std::min(c.duration,std::max(0.,duration-delay));
                commitRecording(std::move(c),run,replace);
            };
        },false);
    }
}
void Studio::captureMidi(bool adapt){
    const auto t=now();
    if(recordMidi||recorder.active()||recordingSession){message(tr("Сначала завершите запись","End recording first"));return;}
    auto* dest=doc.track(captured.track());
    if(!dest||!captured.available(t)){
        message(tr("Сначала сыграйте партию на MIDI-клавиатуре · K","Play some notes on a MIDI keyboard first · K"));return;
    }
    if(dest->frozen){message(tr("Разморозьте дорожку","Unfreeze this track first"),true);return;}
    panic();
    double bpm=adapt&&!doc.tempoMap&&!hasTempoAudio(doc)?captured.estimatedTempo(doc.bpm):doc.bpm;
    Clip c=captured.clip(t,edit.cursor,doc.tempoMap?Timebase(doc):Timebase(bpm,doc.signature));
    c.scene=dest->freeScene();
    c.sessionOnly=session&&c.scene>=0;
    rememberChange(tr("Захват MIDI","Capture MIDI"));
    if(bpm!=doc.bpm)doc.changeTempo(bpm);
    Id selected=c.id;
    auto* empty=current();
    if(empty&&edit.track==dest->id&&empty->midi&&empty->notes.empty()&&
       std::abs(empty->start-c.start)<.00001&&empty->sessionOnly==c.sessionOnly){
        selected=c.id=empty->id;c.scene=empty->scene;*empty=std::move(c);
    }else dest->clips.push_back(std::move(c));
    dest->sort();selectClip(selected,true);focusBus(dest->id);
    message(fmt(tr("Захвачено нот · %d   /   %.1f BPM","Captured %d notes  /  %.1f BPM"),captured.size(),bpm));
    captured.clear();fit();
}
void Studio::key(int note,int velocity,bool liveKey,uint8_t releaseVelocity){
    if(note<0||note>127)return;
    if(velocity>0){
        if(!doc.track(monitor.armed))monitor.armed=edit.track;
        auto* t=doc.track(monitor.armed);if(!t||t->frozen)return;
        if(noteStart.contains(note))key(note,0);
        if(liveKey&&!recordMidi&&!recorder.active()&&!recordingSession){
            bool timed=transport.playing()&&!monitor.audition&&!cuePlay;
            captured.begin(t->id,note,velocity,now(),timed?transport.position():edit.cursor,timed);
        }
        if(!transport.playing()){
            monitor.audition=true;publish(true);transport.play(0,true);
        }
        noteStart[note]={recordMidi?std::max(0.,transport.timeline()-recordStart):0,velocity};
    }else{
        captured.end(note,now(),releaseVelocity);
        auto it=noteStart.find(note);
        if(it!=noteStart.end()){
            if(recordMidi&&transport.timeline()>recordStart){
                auto length=std::max(.015,transport.timeline()-recordStart-it->second.start);
                recorded.notes.push_back({doc.spanBeats(recordStart,it->second.start),doc.spanBeats(recordStart+it->second.start,length),note,it->second.velocity});
                recorded.notes.edit().back().release=releaseVelocity;
            }
            noteStart.erase(it);
        }
        double release=.72;
        if(auto* t=doc.track(monitor.armed)){
            if(t->instrument==Instrument::Sample)release=std::max(release,t->release*.001+.1);
            if(t->instrument==Instrument::Multi)for(auto& row:t->layers)if(row.keys.contains(note)&&!row.muted)
                release=std::max(release,row.zone.release*.001+.1);
            for(auto& m:t->fx)if(m.enabled&&m.type==Fx::Poly)release=std::max(release,m.p[synth::Release]*.001+.12);
        }
        previewUntil=now()+release;
    }
    if(velocity>0)transport.note(uint8_t(note),uint8_t(clamp(velocity,1,127)));
    else transport.midi({0,128,uint8_t(note),releaseVelocity});
}
void Studio::panic(){
    releaseMembers();
    if(recordMidi)while(!noteStart.empty())key(noteStart.begin()->first,0);
    captured.releaseAll(now());
    noteStart.clear();liveNotes.fill(-1);lastKey=-1;
    previewUntil=0;
    pedal=false;sustained.fill(false);hardwareKeys.fill(-1);learnBus=0;
    transport.panic();
}
}
