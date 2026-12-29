#include "studio.hpp"
#include "audio/expression.hpp"
namespace ml::ui {
bool Studio::memberHeld(int key)const{
    return std::any_of(fingers.begin()+1,fingers.end(),[&](const MemberKey& finger){
        return finger.key>=0&&(key<0||finger.key==key);
    });
}
void Studio::releaseMember(int channel,int velocity){
    auto& held=fingers[channel];if(held.key<0)return;
    auto time=now();
    auto recording=recordMidi&&held.recording;
    auto duration=std::max(.015,recording?transport.timeline()-recordStart-held.start:time-held.began);
    Note note;note.key=held.key;note.velocity=held.velocity;note.release=uint8_t(velocity);
    note.beat=recording?doc.spanBeats(recordStart,held.start):0.;
    note.length=recording?doc.spanBeats(recordStart+held.start,duration):duration;
    mpe::fromMidi(note,held.controls,0.,note.length);
    if(recording){
        if(transport.timeline()>recordStart)recorded.notes.push_back(note);
    }else if(!held.recording)captured.end(note.key,time,note.release,channel,note.gesture);
    transport.midi({0,uint8_t(128|channel),uint8_t(held.key),note.release,MidiEvent::Member});
    held.key=held.raw=-1;held.controls.clear();held.recording=false;
    previewUntil=time+1.5;
}
void Studio::releaseMembers(){
    for(int channel=1;channel<16;++channel)releaseMember(channel);
    if(memberPedal)transport.midi({0,176,64,0});
    memberPedal=false;fingers={};
}
void Studio::memberEvent(MidiEvent e){
    int channel=e.status&15,status=e.status&240;
    if(e.key>127||e.value>127)return;
    if(!channel){
        if(e.key==64&&prefs.midiSustain){
            memberPedal=e.value>=64;
            if(transport.playing()&&monitor.armed)transport.midi(e);
            if(recordMidi&&monitor.armed==recordTrack&&transport.timeline()>=recordStart)
                setController(recorded.controllers,64,doc.between(recordStart,transport.timeline()),e.value,.001);
        }
        return;
    }
    auto& held=fingers[channel];
    midiSignal=clock;
    if(status==128||(status==144&&!e.value)){
        if(held.raw==e.key)releaseMember(channel,status==128?e.value:0);
        return;
    }
    if(status==176&&(e.key==120||e.key==123)){
        releaseMember(channel);return;
    }
    if(status==144){
        auto* t=doc.track(monitor.armed);
        if(!t||t->frozen||busy()||picker||recorder.active())return;
        int key=e.key+prefs.midiTranspose;
        if(key<0||key>127)return;
        if(held.key>=0)releaseMember(channel);
        int vel=e.value;
        if(prefs.midiCurve==1)vel=int(std::round(127*std::sqrt(vel/127.f)));
        else if(prefs.midiCurve==2)vel=std::max(1,int(std::round(vel*(vel/127.f))));
        else if(prefs.midiCurve==3)vel=clamp(int(noteVelocity),1,127);
        held.raw=e.key;held.key=key;held.velocity=vel;held.began=now();
        held.recording=recordMidi&&monitor.armed==recordTrack;
        held.start=held.recording?std::max(0.,transport.timeline()-recordStart):0.;
        held.controls.clear();
        if(!recordMidi&&!recordingSession){
            bool timed=transport.playing()&&!monitor.audition&&!cuePlay;
            captured.begin(t->id,key,vel,held.began,timed?transport.position():edit.cursor,timed,channel);
        }
        if(!transport.playing()){
            monitor.audition=true;publish(true);transport.play(0,true);
            if(memberPedal)transport.midi({0,176,64,127});
        }
        for(int k=0;k<mpe::Count;++k){
            int cc=mpe::control(k);
            auto first=controllerEvent(cc,held.values[k],0,channel);
            first.flags=MidiEvent::Member|MidiEvent::Initial;
            transport.midi(first);setController(held.controls,cc,0,held.values[k]);
        }
        transport.midi({0,e.status,uint8_t(key),uint8_t(vel),MidiEvent::Member});
        lastMidi=fmt("MPE %02d   %s   Vel %d",channel+1,noteName(key).c_str(),vel);
        return;
    }
    int axis=status==224?mpe::Pitch:status==176&&e.key==74?mpe::Slide:
             status==208||(status==160&&e.key==held.raw)?mpe::Pressure:-1;
    if(axis<0){
        if(status==176)midiController(channel+1,e.key,e.value);
        return;
    }
    int value=axis==mpe::Pitch?(e.value<<7)|e.key:status==208?e.key:e.value;
    held.values[axis]=value;
    lastMidi=fmt("MPE %02d   %s  %.2f",channel+1,mpe::title(axis),mpe::decode(axis,value));
    if(held.key<0)return;
    int cc=mpe::control(axis);
    auto msg=controllerEvent(cc,value,0,channel);msg.flags=MidiEvent::Member;transport.midi(msg);
    double stamp=held.recording?doc.between(recordStart+held.start,transport.timeline()):now()-held.began;
    auto& data=held.controls[cc];
    if(data.size()>=2*mpe::maxPoints){
        auto& line=data.edit();
        for(size_t i=0;i<line.size()/2;++i)line[i]=line[2*i];
        line.resize(line.size()/2);
    }
    setController(held.controls,cc,std::max(0.,stamp),value,.001);
}
}
