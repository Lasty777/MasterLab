#include "studio.hpp"
namespace ml::ui {
void Studio::selectMidi(const string& device){
    panic();desk.trackers={};
    try{
        midi.open(device);
        prefs.midiInput=device;lastMidi.clear();
    }catch(const std::exception& e){message(e.what(),true);}
}
void Studio::learnCC(Bus& b,Automation target,bool remove){
    if(remove){
        if(auto* l=b.lane(target.target,target.slot,target.arg);l&&l->midiCC>=0){
            rememberChange("MIDI Learn");l->midiCC=-1;l->midiChannel=0;
        }
        learnBus=0;return;
    }
    if(learnBus==b.id&&learn.target==target.target&&learn.slot==target.slot&&learn.arg==target.arg){
        learnBus=0;message(tr("Назначение отменено","Mapping cancelled"));return;
    }
    if(!midi.active()&&!testing){settingsPage=5;show(Window::Settings);return;}
    learnBus=b.id;learn=target;
    message(target.name(b)+tr(" · Поверните ручку MIDI или нажмите Esc"," · Move a MIDI control or press Esc"),false,7);
}
void Studio::midiController(int channel,int index,int value){
    if(index>=120){if(index==120||index==123)panic();return;}
    if(index==64&&prefs.midiSustain){
        pedal=value>=64;
        if(!pedal)for(int i=0;i<128;++i)if(std::exchange(sustained[i],false))key(i,0,true,pedalRelease[i]);
        return;
    }
    if(busy()||picker||(modal!=Window::None&&modal!=Window::Macros&&modal!=Window::Motion))return;
    if(learnBus){
        auto* b=doc.bus(learnBus);learnBus=0;
        if(!b||(learn.slot&&!findSlot(b->fx,learn.slot)))return;
        rememberChange("MIDI Learn");
        doc.eachBus([&](Bus& bus){
            for(auto& l:bus.lanes)if(l.midiCC==index&&l.midiChannel==channel)l.midiCC=-1;
        });
        auto* l=b->lane(learn.target,learn.slot,learn.arg,true);
        l->midiCC=index;l->midiChannel=channel;
        message(learn.name(*b)+fmt("  ·  MIDI %d  ·  CC %d",channel,index));
        recentCC=-1;
        return;
    }
    bool mapped=false;
    doc.eachBus([&](Bus& b){
        for(auto& l:b.lanes){
            if(l.midiCC!=index||(l.midiChannel&&l.midiChannel!=channel))continue;
            if(auto* t=doc.track(b.id);t&&t->frozen)continue;
            if(writer.settings.mode!=WriteMode::Read&&writer.settings.punch&&transport.playing()&&!writeReady()){
                mapped=true;continue;
            }
            Automation a{l.target,l.slot,l.param};
            float v=a.range(b).actual(float(value)/127.f);
            float original=0;
            switch(l.target){
                case Target::Volume:original=b.volume;break;
                case Target::Trim:original=b.trim;break;
                case Target::Pan:original=b.pan;break;
                case Target::Width:original=b.width;break;
                case Target::Crossfade:original=b.crossfade;break;
                case Target::Macro:if(l.param>=0&&l.param<macroCount)original=b.macros.dials[l.param].value;break;
                case Target::Parameter:
                    if(auto* fx=findSlot(b.fx,l.slot)){
                        if(fx->type==Fx::Plugin)original=l.at(transport.position(),v);
                        else if(l.param>=0&&l.param<int(device(fx->type).args.size()))original=fx->p[l.param];
                    }
                    break;
                default:if(isSend(l.target))original=b.sends[sendIndex(l.target)].amount;break;
            }
            int capture=index+128*channel;
            if(capture!=recentCC||clock-lastCC>.75)rememberChange(a.name(b));
            recentCC=capture;lastCC=clock;mapped=true;
            switch(l.target){
                case Target::Volume:b.volume=v;break;
                case Target::Trim:b.trim=v;break;
                case Target::Macro:
                    if(l.param>=0&&l.param<macroCount){b.macros.dials[l.param].value=v;b.applyMacros();}
                    break;
                case Target::Pan:b.pan=v;break;
                case Target::Width:b.width=v;break;
                default:if(isSend(l.target))b.sends[sendIndex(l.target)].amount=v;break;
                case Target::Crossfade:b.crossfade=v;break;
                case Target::Parameter:
                    if(auto* fx=findSlot(b.fx,l.slot)){
                        if(fx->type==Fx::Plugin&&fx->plugin&&!fx->missing()){
                            fx->plugin->set(l.param,v);refreshParams=true;
                        }else if(l.param>=0&&l.param<int(device(fx->type).args.size()))fx->p[l.param]=v;
                    }
                    break;
            }
            if(writeGesture(b,a,original,v,true))continue;
            if(writer.settings.mode!=WriteMode::Read&&transport.playing()){updateProject();continue;}
            if(prefs.midiWrite&&recording()&&(recordingSession||transport.timeline()>=recordStart)){
                l.set(transport.position(),v,.012);
                l.enabled=true;
            }else if(!l.points.empty())l.enabled=false;
            updateProject();
        }
    });
    if(!mapped&&monitor.armed&&transport.playing()){
        transport.midi({0,176,uint8_t(index),uint8_t(value)});
        if(recordMidi&&monitor.armed==recordTrack&&transport.timeline()>=recordStart)
            setController(recorded.controllers,index,doc.between(recordStart,transport.timeline()),value,.002);
    }
}
void Studio::midiEvent(MidiEvent e){
    if(modal==Window::Replay)return;
    if(modal==Window::Zones){
        if(!busy()&&!picker&&(!prefs.midiChannel||prefs.midiChannel==17||prefs.midiChannel==(e.status&15)+1)){
            int type=e.status&240;
            if(type==144||type==128){
                int note=int(e.key)+prefs.midiTranspose;
                if(note<0||note>127)return;
                e.key=uint8_t(note);
            }
            if(prefs.midiChannel==17&&(e.status&15))e.flags|=MidiEvent::Member;
            zonePreview(e);
        }
        return;
    }
    if(deskMidi(e))return;
    int channel=(e.status&15)+1,type=e.status&240;
    if(prefs.midiChannel==17){
        if(channel!=1||(type==176&&e.key==64)){memberEvent(e);return;}
    }else if(prefs.midiChannel&&channel!=prefs.midiChannel)return;
    int index=e.key,velocity=e.value;
    if(index>=128||velocity>=128)return;
    if(type==144||type==128){
        auto& actual=hardwareKeys[index];
        if(type==128||!velocity){
            if(actual>=0){
                if(pedal){sustained[actual]=true;pedalRelease[actual]=uint8_t(velocity);}
                else key(actual,0,true,uint8_t(velocity));
                actual=-1;
            }
            return;
        }
        int note=index+prefs.midiTranspose;
        if(note<0||note>127)return;
        if(prefs.midiCurve==1)velocity=int(std::round(127*std::sqrt(velocity/127.f)));
        else if(prefs.midiCurve==2)velocity=std::max(1,int(std::round(velocity*(velocity/127.f))));
        else if(prefs.midiCurve==3)velocity=int(noteVelocity);
        lastMidi=fmt("CH %d   %s   Vel %d",channel,noteName(note).c_str(),velocity);
        midiSignal=clock;
        if(busy()||picker||!monitor.armed||!doc.track(monitor.armed)||recorder.active())return;
        if(actual>=0&&actual!=note)key(actual,0);
        if(std::exchange(sustained[note],false))key(note,0,true,pedalRelease[note]);
        actual=note;
        key(note,velocity,true);
    }else if(type==176){
        lastMidi=fmt("CH %d   CC %d   %d",channel,index,velocity);midiSignal=clock;
        midiController(channel,index,velocity);
    }else if(type==224||type==208||type==160||type==192){
        lastMidi=fmt("CH %d   %s",channel,type==224?"Pitch bend":type==192?"Program":"Pressure");midiSignal=clock;
        if(transport.playing()&&monitor.armed){
            transport.midi({0,uint8_t(type),e.key,e.value});
            if(recordMidi&&monitor.armed==recordTrack&&transport.timeline()>=recordStart){
                int kind=type==224?pitchBend:type==208?channelPressure:type==192?programChange:polyPressure+e.key;
                int value=type==224?(int(e.value)<<7)|e.key:type==160?e.value:e.key;
                setController(recorded.controllers,kind,doc.between(recordStart,transport.timeline()),value,.002);
            }
        }
    }
}
void Studio::midiSettings(R r){
    R title=r.top(28);
    text(title.left(213),tr("Вход MIDI","MIDI input"),15,pal.ink,Strong);
    text(title.end(284).left(255),lastMidi,12.5f,pal.muted,Mono,Right);
    circ(title.right()-10,title.cy(),4,clock-midiSignal<.24?pal.gold:midi.active()?pal.mint:pal.faint);
    auto device=r.sub(0,39,r.w-46,34);
    auto off=tr("Отключено","Off");
    auto name=prefs.midiInput.empty()?string(off):prefs.midiInput;
    if(select(device,name,{},!prefs.midiInput.empty()&&!midi.active()?pal.gold:0)){
        Choices list;
        list.emplace_back(off,[this]{selectMidi("");},nullptr,"",prefs.midiInput.empty());
        for(auto& item:ports)
            list.emplace_back(item.name,[this,n=item.name]{selectMidi(n);},ic::Piano,"",item.name==prefs.midiInput);
        pop(std::move(list),device,device.w);
    }
    if(icon({device.right()+7,device.y,39,34},ic::RefreshCw,tr("Обновить список и подключиться заново","Refresh and reconnect"))){
        ports=MidiPort::list();
        if(!prefs.midiInput.empty())selectMidi(prefs.midiInput);
    }
    auto pair=[&](int i,const char* name){
        auto row=r.sub(0,88+i*43,r.w,40);
        text(row.left(row.w-233),name,14,pal.text);
        return row.end(218).pad(0,4);
    };
    R channel=pair(0,tr("Принимать канал","Receive channel"));
    auto all=tr("Все каналы","All channels");
    auto mpeTitle=tr("MPE · каналы 2–16","MPE · channels 2–16");
    if(select(channel,prefs.midiChannel==17?string(mpeTitle):prefs.midiChannel?std::to_string(prefs.midiChannel):string(all))){
        vector<string> names{all};
        for(int i=1;i<=16;++i)names.push_back(std::to_string(i));
        names.emplace_back(mpeTitle);
        options(channel,names,prefs.midiChannel,[this](int i){panic();prefs.midiChannel=i;});
    }
    R range=pair(1,tr("Транспонирование, полутоны","Transpose, semitones"));
    if(button(range,nullptr,fmt("%+d",prefs.midiTranspose),Fill)){
        prompt(tr("Сдвиг от −48 до +48","Transpose from −48 to +48"),std::to_string(prefs.midiTranspose),[this](string v){
            panic();prefs.midiTranspose=clamp(std::stoi(v),-48,48);show(Window::Settings);
        });
    }
    R velocity=pair(2,tr("Чувствительность клавиш","Velocity response"));
    vector<string> curves{tr("Линейная","Linear"),tr("Мягкая","Soft"),tr("Жёсткая","Hard"),tr("Фиксированная","Fixed")};
    if(select(velocity,curves[prefs.midiCurve]))options(velocity,curves,prefs.midiCurve,[this](int i){prefs.midiCurve=i;});
    if(toggle(r.sub(0,226,r.w,36),tr("Педаль сустейна (CC 64)","Sustain pedal (CC 64)"),prefs.midiSustain))panic();
    toggle(r.sub(0,264,r.w-213,36),tr("Запись движений контроллеров","Record mapped movements"),prefs.midiWrite);
    if(button(r.sub(r.w-198,264,198,33),ic::Cable,tr("Выходы и синхр.","Outputs and sync"),Fill,"Ctrl + Shift + O")){
        close();openMidiOut();return;
    }
    auto pane=r.sub(0,314,r.w,116);
    box(pane,pal.graph,7);glyph(pane.sub(14,11,26,24),ic::Cable,pal.accent,17);
    if(button(pane.sub(pane.w-232,6,222,31),ic::SlidersVertical,tr("Назначения MIDI и клавиш","MIDI & key mapping"),Fill,"Ctrl + Alt + K",12.5f)){
        close();openDesk();return;
    }
    if(prefs.midiChannel==17){
        text(pane.sub(47,9,pane.w-59,27),tr("MPE · нижняя зона","MPE · lower zone"),14,pal.ink,Strong);
        paragraph(pane.sub(16,43,pane.w-32,68),
            tr("Общий канал 1, ноты на 2–16. Диапазон высоты ±48 полутонов. Нажим и тембр CC 74 записываются с каждой нотой. Для редактирования выделите ноту и нажмите Ctrl + Alt + M.",
               "Manager channel 1, notes on channels 2–16. Set pitch to ±48 semitones. Pressure and CC 74 are captured per note. Select a note and press Ctrl + Alt + M to edit."),14,pal.muted);
        return;
    }
    text(pane.sub(47,9,pane.w-59,27),"MIDI Learn",14,pal.ink,Strong);
    paragraph(pane.sub(16,43,pane.w-32,68),
        tr("Включите дорожку для записи. Откройте автоматизацию клавишей A, выберите параметр и нажмите на значок кабеля. Поверните ручку контроллера. Правая кнопка по значку снимет назначение.",
           "Arm a track to play. Press A, choose an automation parameter, then click the cable icon and move a hardware control. Right-click the cable to remove a mapping."),14,pal.muted);
}
}
