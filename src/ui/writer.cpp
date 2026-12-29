#include "studio.hpp"
namespace ml::ui {
namespace {
bool sameTarget(const Automation& a,const Automation& b){
    return a.target==b.target&&a.slot==b.slot&&a.arg==b.arg;
}
Lane* writable(Bus& b,const Automation& a,bool create=false){
    if(a.target==Target::Parameter&&!findSlot(b.fx,a.slot))return nullptr;
    return b.lane(a.target,a.slot,a.arg,create);
}
}
bool Studio::writeReady()const{
    if(writer.settings.mode==WriteMode::Read||busy()||picker||!transport.playing()||monitor.audition||cuePlay)return false;
    if(modal!=Window::None&&modal!=Window::Macros&&modal!=Window::Parallel&&modal!=Window::Motion&&modal!=Window::Sends)return false;
    if((recordMidi||recorder.active())&&transport.timeline()<recordStart)return false;
    if(writer.settings.punch){
        auto t=transport.position();
        if(!edit.range()||t<edit.a||t>=edit.b)return false;
    }
    return true;
}
void Studio::setWriteMode(WriteMode mode){
    closeWriting();
    writer.settings.mode=mode;
}
void Studio::closeWriting(){
    if(!writer.active.empty())writeTick(true);
    writer.checking=false;
}
void Studio::writeOverride(Project& copy){
    for(auto& stream:writer.active)if(auto* b=copy.bus(stream.bus)){
        if(auto* l=writable(*b,stream.target);l&&stream.take.owns(*l)){
            // The producer renders ahead of the visible playhead. Override
            // only the live graph until the touch is released.
            l->points={{0,stream.take.value()}};
        }
    }
}
void Studio::writeTick(bool finish){
    auto& w=writer;
    if(w.active.empty())return;
    bool running=transport.playing()&&!monitor.audition&&!cuePlay;
    bool ready=writeReady();
    double nowAt=running?transport.position():cursor;
    bool changed=false,replace=false;
    std::erase_if(w.active,[&](WriterState::Pass& pass){
        auto* b=doc.bus(pass.bus);
        auto* l=b?writable(*b,pass.target):nullptr;
        if(!l||!pass.take.owns(*l)){graphDirty=true;return true;}
        bool wrap=nowAt+.002<pass.through;
        bool held=pass.hardware?clock-pass.touched<w.settings.releaseMs*.001:down||clock-pass.touched<.034;
        if(pass.editor){
            auto* slot=findSlot(b->fx,pass.target.slot);
            held=slot&&slot->plugin&&slot->plugin->editorOpen()&&!pass.ended&&
                (pass.grabbed||clock-pass.touched<w.settings.releaseMs*.001);
        }
        bool done=finish||!ready||wrap||nowAt>=pass.take.end()||(w.settings.mode==WriteMode::Touch&&!held);
        double at=wrap?pass.through:std::max(nowAt,pass.through);
        if(wrap&&doc.loop&&pass.through<=doc.loopEnd&&pass.through>=doc.loopEnd-.25)at=doc.loopEnd;
        at=std::min(at,pass.take.end());
        if(!done&&at-pass.through<.032)return false;
        if(!pass.take.render(*l,at,done)){graphDirty=true;return true;}
        pass.through=at;
        if(w.lastBus==b->id&&sameTarget(w.last,pass.target))w.after=at;
        changed=true;replace|=done;
        return done;
    });
    if(changed){bool publish=graphDirty||replace;updateProject();graphDirty=publish;}
}
bool Studio::writeGesture(Bus& b,Automation target,float from,float to,bool hardware,const plug::Parameter* plugin,double timestamp){
    if(!writeReady()||!std::isfinite(to))return false;
    auto& w=writer;
    auto& options=w.settings;
    if(hardware&&!options.hardware)return false;
    bool device=target.target==Target::Macro||target.target==Target::Parameter;
    if(device?!options.devices:!options.mixer)return false;
    double at=timestamp>=0?timestamp:transport.position();
    double a=options.punch?edit.a:0.,z=options.punch?edit.b:86400.;
    if(doc.loop&&monitor.session.empty()&&doc.loopEnd>doc.loopStart&&at>=doc.loopStart&&at<doc.loopEnd){
        a=std::max(a,doc.loopStart);z=std::min(z,doc.loopEnd);
    }
    if(at<a||at>=z||z-a<.00001)return false;
    auto* l=writable(b,target,true);
    if(!l)return false;
    if(plugin){
        if(!l->points.empty()&&l->pluginId!=plugin->id)l->points.clear();
        l->pluginId=plugin->id;l->pluginName=plug::str(plugin->name);
    }
    auto it=std::find_if(w.active.begin(),w.active.end(),[&](const auto& pass){
        return pass.bus==b.id&&sameTarget(pass.target,target);
    });
    if(it!=w.active.end()&&(!it->take.owns(*l)||it->through>at+(timestamp>=0?.3:.002)||it->take.last()>at+.002)){
        w.active.erase(it);it=w.active.end();
    }
    if(it==w.active.end()){
        auto& next=w.active.emplace_back();
        next.bus=b.id;next.target=target;
        auto range=target.range(b);
        float epsilon=options.thin?std::min((range.max-range.min)*.0002f,.25f):0.f;
        next.take.start(*l,from,a,z,options.returnMs*.001,epsilon);
        it=std::prev(w.active.end());
        ++w.count;
    }
    auto& pass=*it;
    pass.hardware=hardware;pass.touched=clock;pass.through=std::max(at,pass.take.last());
    pass.editor=pass.grabbed=pass.ended=false;
    // If a fader pauses while touched, hold it until the next movement.
    if(pass.take.size()&&at-pass.take.last()>.06)
        pass.take.write(at-.012,pass.take.value());
    if(!pass.take.write(pass.through,to)||!pass.take.render(*l,pass.through)){
        w.active.erase(it);return false;
    }
    w.lastBus=b.id;w.last=target;w.before=pass.take.first();w.after=pass.through;
    envelopes[b.id]=target;updateProject();
    return true;
}
void Studio::writeWatch(){
    auto& w=writer;
    w.checking=false;
    liveValues.clear();
    if((automation||transport.playing())&&!busy()&&!picker&&!monitor.audition&&!cuePlay&&
       (modal==Window::None||modal==Window::Macros||modal==Window::Sends||modal==Window::Parallel||modal==Window::Writer)){
        doc.eachBus([&](Bus& b){
            for(auto& line:b.lanes){
                if(!line.enabled||line.points.empty())continue;
                auto add=[&](const float& value){
                    liveValues.emplace(&value,LiveValue{line.at(cursor,value),value});
                };
                switch(line.target){
                    case Target::Volume:add(b.volume);break;
                    case Target::Trim:add(b.trim);break;
                    case Target::Pan:add(b.pan);break;
                    case Target::Width:add(b.width);break;
                    case Target::Crossfade:add(b.crossfade);break;
                    case Target::Macro:if(line.param>=0&&line.param<macroCount)add(b.macros.dials[line.param].value);break;
                    case Target::Parameter:
                        if(line.slot==selectedSlot&&line.param>=0&&line.param<maxParams)
                            if(auto* fx=findSlot(b.fx,line.slot);fx&&fx->type!=Fx::Plugin)add(fx->p[line.param]);
                        break;
                    default:if(isSend(line.target))add(b.sends[sendIndex(line.target)].amount);break;
                }
            }
        });
    }
    bool manual=w.settings.mode==WriteMode::Read&&!liveValues.empty()&&modal==Window::None;
    if((!down&&!wheel)||(!manual&&!writeReady())||menuOpen())return;
    w.previous.clear();w.device=0;w.bus=0;w.held=down;
    w.checking=true;
    if(manual||w.settings.mixer||w.settings.devices){
        doc.eachBus([&](Bus& b){
            auto& prev=w.previous.emplace_back();
            prev.id=b.id;
            prev.volume=b.volume;prev.pan=b.pan;prev.width=b.width;prev.trim=b.trim;
            for(int i=0;i<maxReturns;++i)prev.sends[i]=b.sends[i].amount;
            for(int i=0;i<macroCount;++i)prev.macros[i]=b.macros.dials[i].value;
        });
    }
    if((manual||w.settings.devices)&&tabId==Tab::Devices&&(modal==Window::None||modal==Window::Parallel)){
        if(auto* slot=effect();slot&&slot->type!=Fx::Plugin){
            w.device=slot->id;w.bus=bus().id;w.values=slot->p;
        }
    }
}
void Studio::writeChanges(){
    auto& w=writer;
    bool manual=w.settings.mode==WriteMode::Read&&modal==Window::None;
    if(!std::exchange(w.checking,false)||(!manual&&!writeReady())||menuOpen()||busy()||picker)return;
    if(w.held&&pressed&&!drag.key&&!dbl)return;
    auto move=[&](Bus& b,Automation target,float before,float now){
        if(!manual){writeGesture(b,target,before,now);return;}
        if(auto* lane=writable(b,target);lane&&lane->enabled&&!lane->points.empty()){
            lane->enabled=false;envelopes[b.id]=target;updateProject();
            message(target.name(b)+tr("   ·   Огибающая приостановлена. A — управление","   ·   Envelope paused. Press A to edit"),false,1.8);
        }
    };
    for(auto& s:w.previous){
        auto* b=doc.bus(s.id);if(!b)continue;
        if(manual||w.settings.mixer){
            if(b->volume!=s.volume)move(*b,{Target::Volume},s.volume,b->volume);
            if(b->pan!=s.pan)move(*b,{Target::Pan},s.pan,b->pan);
            if(b->width!=s.width)move(*b,{Target::Width},s.width,b->width);
            if(b->trim!=s.trim)move(*b,{Target::Trim},s.trim,b->trim);
            for(size_t i=0;i<doc.returns.size();++i)if(b->sends[i].amount!=s.sends[i])
                move(*b,{sendTarget(int(i))},s.sends[i],b->sends[i].amount);
        }
        if(manual||w.settings.devices)for(int i=0;i<macroCount;++i){
            auto value=b->macros.dials[i].value;
            if(value!=s.macros[i])move(*b,{Target::Macro,0,i},s.macros[i],value);
        }
    }
    if(w.device==0||w.bus!=bus().id)return;
    auto& b=bus();
    auto* slot=findSlot(b.fx,w.device);
    if(!slot||slot->type==Fx::Plugin||slot->id!=selectedSlot)return;
    auto& args=device(slot->type).args;
    for(int i=0;i<int(args.size())&&i<maxParams;++i){
        if(w.values[i]==slot->p[i])continue;
        auto* link=b.macros.find(slot->id,i);
        if(link&&link->on&&!b.directLane(slot->id,i))continue;
        move(b,{Target::Parameter,slot->id,i},w.values[i],slot->p[i]);
    }
}
}
