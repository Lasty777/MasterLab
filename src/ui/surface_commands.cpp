#include "studio.hpp"

namespace ml::ui {
using surface::Command;
using surface::Kind;
using surface::Place;
using surface::Input;
void Studio::tapTempo(){
    if(doc.tempoMap||recording())return;
    if(tapTime<=0||clock-tapTime>2.1||tapCount>=16){tapStart=clock;tapCount=0;}
    else if(clock-tapStart>.15){
        ++tapCount;tempoPreview=clamp(float(std::round(600*tapCount/(clock-tapStart))*.1),30.f,320.f);commitTempoAt=clock+1.15;
    }
    tapTime=clock;
}
void Studio::deskPage(int value){
    desk.page=clamp(value,0,surface::pages-1);
    int start=desk.page*surface::bankSize;
    if(modal!=Window::Surface)message(fmt(tr("Дорожки %d–%d","Tracks %d–%d"),start+1,start+surface::bankSize),false,1.3);
}
bool Studio::deskConflict(Input input){
    if(input.kind==Kind::Key)return false;
    if(prefs.midiChannel==17&&input.channel>1)return true;
    if(input.kind!=Kind::CC)return false;
    if(input.number==64&&prefs.midiSustain)return true;
    bool conflict=false;
    doc.eachBus([&](const Bus& b){
        for(const auto& lane:b.lanes)
            if(lane.midiCC==input.number&&(!lane.midiChannel||input.channel==lane.midiChannel))
                conflict=true;
    });
    return conflict;
}
void Studio::deskInput(Input input,int value){
    desk.event=input;desk.value=value;desk.signal=clock;
    if(!desk.learn||(!value&&input.kind==Kind::Note))return;
    if(!input.valid()){
        desk.hint=tr("Эта клавиша зарезервирована","This key is reserved");
        return;
    }
    desk.draft.source=input;
    if(desk.draft.continuous()&&input.kind!=Kind::CC){
        desk.draft.command=Command::PlayPause;desk.draft.index=desk.draft.argument=0;desk.count=1;
    }
    desk.received=true;desk.learn=false;desk.hint.clear();
}
bool Studio::deskMidi(MidiEvent e){
    int type=e.status&240,channel=(e.status&15)+1;
    if(type!=144&&type!=128&&type!=176)return modal==Window::Surface;
    Input input{type==176?Kind::CC:Kind::Note,int(e.key),channel};
    int value=type==128?0:int(e.value);
    if(modal==Window::Surface){
        if(input.valid()&&value<128)deskInput(input,value);
        return true;
    }
    if(!prefs.controls.enabled||!input.valid()||value>=128)return false;
    int index=prefs.controls.find(input);
    if(index<0)return false;
    // A project-specific CC assignment or MPE voice takes priority over
    // the local surface. Keep note-off and panic messages available.
    if((learnBus&&input.kind==Kind::CC)||deskConflict(input))return false;
    if(busy()||picker||menuOpen()||modal!=Window::None||down){
        desk.trackers[index]={};return true;
    }
    deskTrigger(index,value);
    return true;
}
bool Studio::deskKeys(bool learn){
    if(learn){
        if(!desk.learn||!live||ctrl||alt||menuOpen()||ImGui::GetIO().WantTextInput)return false;
    }else if(!prefs.controls.enabled||prefs.controls.items.empty())return false;
    auto key=[](int n){return ImGuiKey(n<10?ImGuiKey_0+n:n<36?ImGuiKey_A+n-10:n<46?ImGuiKey_Keypad0+n-36:ImGuiKey_F13+n-46);};
    if(learn){
        for(int i=0;i<surface::keyCount;++i)if(ImGui::IsKeyPressed(key(i),false)){
            deskInput({Kind::Key,i,shift?1:0},127);
            return true;
        }
        return false;
    }
    bool used=false;
    for(int i=0;i<int(prefs.controls.items.size());++i){
        auto src=prefs.controls.items[i].source;
        if(src.kind!=Kind::Key||src.channel!=int(shift)||!ImGui::IsKeyPressed(key(src.number),false))continue;
        deskTrigger(i,127);
        desk.trackers[i].down=false;
        used=true;
    }
    return used;
}
void Studio::deskTrigger(int index,int value){
    const auto& bind=prefs.controls.items[index];
    auto& tracker=desk.trackers[index];
    auto id=bind.resolve(doc,edit.track,desk.page);
    auto* b=id?doc.bus(id):nullptr;
    deskInput(bind.source,value);
    if(!b){tracker={};return;}
    auto* t=doc.track(id);
    Command cmd=bind.command;
    if(bind.continuous()){
        if(writer.settings.mode!=WriteMode::Read&&writer.settings.punch&&transport.playing()&&!writeReady())return;
        Automation a;
        float* dest=nullptr;
        switch(cmd){
            case Command::Volume:a.target=Target::Volume;dest=&b->volume;break;
            case Command::Pan:a.target=Target::Pan;dest=&b->pan;break;
            case Command::Width:a.target=Target::Width;dest=&b->width;break;
            case Command::Trim:a.target=Target::Trim;dest=&b->trim;break;
            case Command::Macro:a.target=Target::Macro;a.arg=bind.argument;dest=&b->macros.dials[a.arg].value;break;
            case Command::Cross:a.target=Target::Crossfade;dest=&b->crossfade;break;
            case Command::Send:
                if(bind.argument>=int(doc.returns.size()))return;
                a.target=sendTarget(bind.argument);dest=&b->sends[bind.argument].amount;break;
            default:return;
        }
        if(t&&t->frozen&&cmd==Command::Macro)return;
        auto range=a.param();
        auto* prior=b->lane(a.target,0,a.arg);
        float current=prior?prior->at(transport.playing()?transport.position():cursor,*dest):*dest;
        auto move=tracker.feed(bind,id,value,range.normalized(current));
        if(move.waiting){
            if(clock>=desk.waitUntil){
                message(b->name+"   ·   "+tr("Подхват","Pickup")+"   "+range.value(range.actual(move.value))+"   →   "+range.value(*dest),false,.85f);
                desk.waitUntil=clock+.12;
            }
            return;
        }
        if(!move.trigger)return;
        float v=range.actual(move.value);
        if(bind.mode==surface::Mode::Direct||bind.mode==surface::Mode::Pickup){
            if((cmd==Command::Pan||cmd==Command::Cross||cmd==Command::Width||cmd==Command::Trim)&&
               std::abs(move.value-.5f)<=.004f)v=range.actual(.5f);
        }else v=std::lerp(range.min,range.max,move.value);
        tracker.last=range.normalized(v);
        if(*dest==v&&current==v)return;
        if(recentCC!=8192+index||clock-lastCC>.75)rememberChange(a.name(*b));
        recentCC=8192+index;lastCC=clock;
        auto before=*dest;*dest=v;
        if(cmd==Command::Macro)b->applyMacros();
        if(writeGesture(*b,a,before,v,true))return;
        if(writer.settings.mode!=WriteMode::Read&&transport.playing()){updateProject();return;}
        bool write=prefs.midiWrite&&recording()&&(recordingSession||transport.timeline()>=recordStart);
        if(auto* l=b->lane(a.target,0,a.arg,write)){
            if(write){l->set(transport.position(),v,.012);l->enabled=true;}
            else if(!l->points.empty())l->enabled=false;
        }
        updateProject();return;
    }
    if(!tracker.feed(bind,id,value,0).trigger)return;
    bool locked=recordMidi||recorder.active();
    auto change=[&](bool& state){rememberChange(surface::title(cmd));state=!state;};
    switch(cmd){
        case Command::PlayPause:if(transport.playing()&&!monitor.audition)pause();else play();break;
        case Command::Play:if(!transport.playing()||monitor.audition)play();break;
        case Command::Stop:stop(!transport.playing());break;
        case Command::Home:seek(0);break;
        case Command::Loop:if(!recording())toggleLoop();break;
        case Command::Click:monitor.metronome=!monitor.metronome;graphDirty=true;break;
        case Command::Tap:tapTempo();break;
        case Command::Marker:if(bind.argument<int(doc.markers.size()))seek(doc.markers[bind.argument].time);break;
        case Command::Previous:{
            double best=0;
            for(auto& marker:doc.markers)if(marker.time<cursor-.02)best=std::max(best,marker.time);
            seek(best);break;
        }
        case Command::Next:{
            double best=doc.duration();
            for(auto& marker:doc.markers)if(marker.time>cursor+.02)best=std::min(best,marker.time);
            seek(best);break;
        }
        case Command::Scene:if(!locked)launch(bind.argument);break;
        case Command::Slot:if(!locked&&t)launch(bind.argument,t->id);break;
        case Command::StopTrack:if(!locked&&t)launch(0,t->id,true);break;
        case Command::StopAll:if(!locked&&!monitor.session.empty())launch(0,0,true);break;
        case Command::Arrange:if(!locked&&!monitor.session.empty())arrangementReturn();break;
        case Command::Back:deskPage(desk.page-1);break;
        case Command::Forward:deskPage(desk.page+1);break;
        case Command::Select:
            if(t){
                edit.track=t->id;edit.clip=0;selectedNotes.clear();focusBus(id,false);
                int number=int(t-doc.tracks.data());
                int visible=std::max(1,int(laneArea.h/laneH));
                laneScroll=clamp(laneScroll,std::max(0,number-visible+1),number);
            }
            break;
        case Command::Mute:change(b->mute);break;
        case Command::Solo:change(b->solo);break;
        case Command::Bypass:if(!t||!t->frozen)change(b->bypass);break;
        case Command::Mono:change(b->mono);break;
        case Command::Dim:monitor.dim=!monitor.dim;graphDirty=true;break;
        case Command::ListenMono:
            monitor.channel=monitor.channel==Monitor::Channel::Mono?Monitor::Channel::Stereo:Monitor::Channel::Mono;
            graphDirty=true;break;
        case Command::Swap:
            monitor.mode=monitor.mode==Monitor::Mode::Bypass?Monitor::Mode::Master:Monitor::Mode::Bypass;
            graphDirty=true;break;
        default:break;
    }
}
}
