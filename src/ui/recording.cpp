#include "studio.hpp"

namespace ml::ui {
RecordSource Studio::recordSource()const{
    if(prefs.record.source!=RecordSource::Auto)return prefs.record.source;
    auto* a=doc.track(monitor.armed);
    if(keyboard||(midi.active()&&a&&(a->instrument==Instrument::External||a->instrument==Instrument::Poly||a->instrument==Instrument::Multi||
        std::any_of(a->clips.begin(),a->clips.end(),[](auto& c){return c.midi;}))))return RecordSource::Midi;
    return RecordSource::Audio;
}
void Studio::recordSettings(){
    if(recording()){message(tr("Сначала завершите запись","End recording first"));return;}
    show(Window::Record);
}
void Studio::recordingPanel(R r){
    auto& p=prefs.record;
    auto line=[&](int y,const char* name){
        R row=r.sub(0,float(y),r.w,34);
        text(row.left(154),name,14,pal.text,Strong);
        return row.sub(156,0,row.w-156,34);
    };
    auto options=[&](R row,int& v,const std::initializer_list<const char*> names){
        int i=0;
        auto w=(row.w+5)/names.size();
        for(auto* item:names){
            if(button(row.sub(i*w,0,w-5,row.h),nullptr,item,v==i?Active:Fill))v=i;
            ++i;
        }
    };
    int mode=int(p.source),channels=int(p.channels),range=int(p.range);
    options(line(0,tr("Источник","Source")),mode,{tr("Авто","Auto"),tr("Аудио","Audio"),"MIDI",tr("Мастер","Master"),tr("Мульти","Multi-in")});
    p.source=RecordSource(mode);
    auto src=recordSource();
    bool audio=src==RecordSource::Audio,print=src==RecordSource::Master;
    bool scenes=session&&!print,multi=src==RecordSource::Multi&&!scenes;
    int armed=0,listening=0;
    for(int i=0;i<maxInputs;++i)if(doc.inputs[i].armed){++armed;if(listenInputs[i])++listening;}
    auto destination=line(46,tr("Дорожка","Destination"));
    auto* t=doc.track(print?0:monitor.armed);
    if(!t&&src==RecordSource::Midi)t=track();
    if(print||scenes)text(destination,scenes?tr("Сцены → аранжировка","Scenes to arrangement"):tr("Новая дорожка с отключённым звуком","New muted track"),14,pal.mint,Strong);
    else if(multi){
        text(destination,fmt(tr("Дорожек · %d      С мониторингом · %d","Tracks · %d      Monitoring · %d"),armed,listening),14,armed?pal.mint:pal.gold,Strong);
    }
    else if(select(destination,t?t->name:tr("Новая дорожка","New track"))){
        Choices list;
        list.emplace_back(tr("Новая дорожка","New track"),[this]{
            if(monitor.armed)arm(monitor.armed);
            if(prefs.record.source==RecordSource::Midi)edit.track=edit.clip=0;
        },ic::Plus,"",!t);
        for(auto& channel:doc.tracks)list.emplace_back(channel.name,[this,id=channel.id]{
            if(monitor.armed!=id)arm(id);
            edit.track=id;
        },ic::AudioLines,"",t==&channel,bool(channel.frozen));
        popup(std::move(list),destination.b());
    }
    R card=r.sub(0,94,r.w,108);
    box(card,pal.graph,7);
    R body=card.pad(14,11);
    auto hint=[&](const char* title,const char* more,const char* symbol){
        glyph(body.left(51),symbol,pal.accent,24);
        text(body.sub(62,5,body.w-64,28),title,15,pal.ink,Strong);
        paragraph(body.sub(62,36,body.w-65,50),more,13,pal.muted);
    };
    if(scenes)hint(tr("Запись запуска сцен","Record scene launches"),
        tr("В режиме сцен клавиша F9 записывает выступление в аранжировку. Выберите мастер для записи аудио или нажмите Tab для выхода из сцен.",
           "F9 captures your performance in the arrangement. To record audio, select Master or leave Session with Tab."),ic::Grid2x2);
    else if(print)hint(tr("Ресэмплинг · WAV 32-bit float","Resample · WAV 32-bit float"),
        tr("Сохраняется звук после обработки на мастере. Метроном, референс и громкость наушников в запись не попадают.",
           "Records the processed master. The click, reference and headphone volume stay out of the recording."),ic::AudioWaveform);
    else if(multi){
        auto top=body.top(32);
        glyph(top.left(28),ic::Cable,pal.accent,18);
        text(top.sub(36,0,top.w-243,32),prefs.audio.inputName().empty()?tr("Вход по умолчанию","Default input"):prefs.audio.inputName(),14,pal.text,Strong);
        if(button(top.end(196),ic::Route,tr("Входы и дорожки","Recording inputs"),Active)){
            show(Window::InputMatrix);return;
        }
        paragraph(body.foot(44),tr("До восьми дорожек с одного устройства. Для каждой создаётся отдельный WAV 32-bit float. Эффекты дорожек остаются редактируемыми.",
            "Record up to eight tracks from one device. Each track gets a separate 32-bit float WAV. Track effects stay editable."),13,pal.muted);
    }
    else if(audio){
        auto top=body.top(32);
        glyph(top.left(28),ic::Mic,pal.accent,17);
        text(top.sub(35,0,top.w-221,32),prefs.audio.inputName().empty()?tr("Вход по умолчанию","Default input"):prefs.audio.inputName(),14,pal.text);
        text(top.end(188).left(70),tr("Уровень","Gain"),13,pal.muted);
        field(top.end(110),p.gain,valueParam("dB",-36,24,0,.1f,Unit::dB),false,{},pal.gold,false);
        options(body.foot(34),channels,{tr("Стерео","Stereo"),tr("Левый","Left"),tr("Правый","Right"),tr("Моно","Mono")});
        p.channels=RecordChannels(channels);
    }else hint(midi.active()?prefs.midiInput.c_str():tr("Компьютерная клавиатура","Computer keyboard"),
        tr("Записываются ноты, сила нажатия и MIDI-контроллеры. Для изменения октавы используйте Z и X.",
           "Records notes, velocity and MIDI controllers. Use Z and X to switch octaves."),ic::Piano);
    if(!scenes){
        options(line(218,tr("Диапазон","Range")),range,{tr("От курсора","From cursor"),tr("Врезка","Punch in/out"),tr("Дубли в цикле","Loop takes")});
        p.range=RecordSpan(range);
        auto limits=r.sub(156,256,r.w-156,23);
        if(!range)text(limits,tr("Нажмите F9 ещё раз, чтобы остановить запись","Press F9 again to stop recording"),12.5f,pal.muted);
        else if(edit.range()||(doc.loop&&doc.loopEnd>doc.loopStart)){
            auto a=edit.range()?edit.a:doc.loopStart,b=edit.range()?edit.b:doc.loopEnd;
            text(limits,string(edit.range()?tr("Выделение    ","Selection    "):tr("Цикл    ","Loop    "))+timecode(a)+"   —   "+timecode(b),13,pal.mint,Mono);
        }else text(limits,tr("Сначала выделите время или задайте цикл","First select time or set a loop"),13,pal.gold);
        auto count=line(289,tr("Отсчёт","Count-in"));
        options(count,p.bars,{tr("Выкл.","Off"),tr("1 такт","1 bar"),tr("2 такта","2 bars"),tr("3 такта","3 bars"),tr("4 такта","4 bars")});
        R toggles=r.sub(0,333,r.w,31);
        if(!print&&range!=2)toggle(toggles.left(303),tr("Заменять клипы в зоне записи","Replace clips in recording range"),p.replace);
        if(range==2)text(toggles.left(303),tr("Монтаж дублей · Ctrl + Shift + R","Comp takes · Ctrl + Shift + R"),13,pal.text,Strong);
        if(audio)toggle(toggles.end(369),tr("Слушать вход с эффектами","Monitor input through effects"),p.monitor);
        auto note=r.sub(0,365,r.w,25);
        if((audio&&p.monitor)||(multi&&listening))text(note,tr("Используйте наушники, чтобы избежать обратной связи.","Use headphones to avoid feedback."),13,pal.gold);
        else if(range==2||(!print&&p.replace))
            text(note,tr("Предыдущий материал сохранится в дублях. Автоматизация останется на месте.","Previous material is kept as takes. Automation stays in place."),13,pal.muted);
        else if(!print)text(note,tr("Новый клип накладывается на существующие клипы.","New recordings overlap existing clips."),13,pal.muted);
    }
    auto foot=r.foot(35);
    if(button(foot.left(162),ic::Settings2,tr("Устройства","Devices"),Fill)){
        close();settingsPage=src==RecordSource::Midi?5:1;show(Window::Settings);return;
    }
    if(button(foot.end(317).left(123),ic::Check,tr("Готово","Done"),Fill)){close();return;}
    const bool canRecord=!multi||armed>0;
    if(button(foot.end(182),ic::CircleDot,tr("Записать   F9","Record   F9"),canRecord?Primary:Disabled)||
       (canRecord&&live&&!nextFocus&&ImGui::IsKeyPressed(ImGuiKey_F9,false))){
        close();record();
    }
}
}

namespace ml::ui {
void Studio::recordingLane(R r,int lane){
    const auto& peaks=incoming[lane];
    const auto& run=monitor.recording;
    auto time=transport.timeline()-recordStart;
    if(time<0)return;
    const auto offset=run.loop?std::floor(time/(run.end-run.start))*(run.end-run.start):0.;
    const double position=recordStart+time-offset;
    float x0=std::max(r.x,xAt(recordStart)),x1=std::min(r.right(),xAt(position));
    if(x1<=x0)return;
    R dest{x0,r.y+3,x1-x0,r.h-6};
    box(dest,blend(pal.graph,pal.red,.17f),4);
    clip(dest);
    float h=std::min(19.f,r.h*.33f);
    box(dest.top(h),alpha(pal.red,51));
    circ(dest.x+10,dest.y+h*.5f,3.8f,pal.red);
    text(dest.top(h).sub(20,0,std::max(0.f,dest.w-20),h),recordMidi?"MIDI":timecode(time-offset),12,pal.ink,Mono);
    if(!recordMidi&&dest.w>215){
        auto level=recorder.peak(lane);
        auto meter=dest.top(h).end(101).left(91);
        meter.y+=h*.5f-2;meter.h=4;
        box(meter,pal.graph,2);
        box(meter.left(meter.w*clamp((toDb(level)+60)/60,0.f,1.f)),level>=1.f?pal.red:level>.77f?pal.gold:pal.mint,2);
    }
    auto wave=dest.foot(dest.h-h);
    if(recordMidi){
        auto paint=[&](double start,double end,int pitch){
            if(end<=offset||start>time)return;
            float a=xAt(recordStart+std::max(start-offset,0.)),b=xAt(recordStart+end-offset);
            float y=wave.y+clamp((92-pitch)/66.f,0.f,.92f)*(wave.h-3);
            box({a,y,std::max(1.5f,b-a),2.6f},pal.red,1.f);
        };
        for(auto& n:recorded.notes)paint(doc.spanTime(recordStart,n.beat),doc.spanTime(recordStart,n.beat+n.length),n.key);
        for(auto& [key,held]:noteStart)paint(held.start,time,key);
        for(auto& finger:fingers)if(finger.key>=0&&finger.recording)paint(finger.start,time,finger.key);
    }else if(!peaks.empty()){
        auto first=frames(offset+std::max(0.,viewStart-recordStart),doc.rate);
        auto it=std::lower_bound(peaks.begin(),peaks.end(),first,[](auto& p,int64_t frame){return p.first<frame;});
        const float width=std::max(1.f,xAt(.01)-xAt(0));
        line(x0,wave.cy(),x1,wave.cy(),alpha(pal.red,111));
        while(it!=peaks.end()){
            float x=xAt(recordStart+double(it->first)/doc.rate-offset);
            if(x>x1)break;
            float lo=wave.cy()-it->high*wave.h*.48f,hi=wave.cy()-it->low*wave.h*.48f;
            box({x,lo,width,std::max(1.f,hi-lo)},pal.red);
            ++it;
        }
    }
    unclip();
    outline(dest,pal.red,4);
}
}
