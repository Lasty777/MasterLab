#include "capture.hpp"
namespace ml {
bool MidiCapture::available(double clock)const{
    return !notes.empty()&&clock-notes.back().clock<=window;
}
void MidiCapture::clear(){notes.clear();id=0;onTimeline=false;}
void MidiCapture::begin(Id track,int key,int velocity,double clock,double position,bool running,int member){
    if(!track||key<0||key>=128||velocity<1||velocity>127)return;
    if(track!=id||running!=onTimeline||!available(clock))clear();
    if(!notes.empty()){
        const auto& last=notes.back();
        const double elapsed=clock-last.clock;
        if(elapsed<0||(!running&&elapsed>7.5&&last.release>=0&&clock-last.release>6)||
           (running&&(position<last.position-.01||std::abs(position-last.position-elapsed)>.45)))clear();
    }
    id=track;onTimeline=running;
    while(!notes.empty()&&(clock-notes.front().clock>window||notes.size()>=limit))notes.pop_front();
    end(key,clock,0,member);
    notes.push_back({clock,position,-1,key,velocity,0,member});
}
void MidiCapture::end(int key,double clock,uint8_t releaseVelocity,int member,shared_ptr<const mpe::Gesture> gesture){
    for(auto it=notes.rbegin();it!=notes.rend();++it)if(it->key==key&&it->member==member){
        if(it->release<0){it->release=std::max(it->clock,clock);it->releaseVelocity=releaseVelocity;it->gesture=std::move(gesture);}
        break;
    }
}
void MidiCapture::releaseAll(double clock){
    for(auto& n:notes)if(n.release<0)n.release=std::max(n.clock,clock);
}
double MidiCapture::estimatedTempo(double fallback)const{
    if(onTimeline||notes.size()<4)return fallback;
    // Chords count as one attack. Prefer simple pulse ratios near the current tempo.
    vector<double> attacks;
    for(const auto& n:notes)if(attacks.empty()||n.clock-attacks.back()>.065)attacks.push_back(n.clock);
    if(attacks.size()<4||attacks.back()-attacks.front()<.75)return fallback;
    double best=1.e10,tempo=fallback;
    for(int k=100;k<=440;++k){
        double bpm=k*.5;
        double score=.032*std::abs(std::log2(bpm/fallback));
        double err=0;
        for(size_t i=1;i<attacks.size();++i){
            auto beats=(attacks[i]-attacks[i-1])*bpm/60.;
            double delta=std::abs(beats-std::round(beats));
            double half=std::abs(beats*2-std::round(beats*2))/2+.027;
            double quarter=std::abs(beats*4-std::round(beats*4))/4+.048;
            double d=std::min({delta,half,quarter});
            if(beats<.20)d+=.075;
            if(beats>1.5)d+=std::min(.06,(beats-1.5)*.032);
            err+=d+std::min(.045,.15*std::abs(std::remainder((attacks[i]-attacks.front())*bpm/60.,.5)));
        }
        score+=err/(attacks.size()-1);
        if(score<best){best=score;tempo=bpm;}
    }
    return best<.16?tempo:fallback;
}
Clip MidiCapture::clip(double clock,double cursor,const Timebase& timing)const{
    if(!available(clock))throw Error(tr("Сначала сыграйте на MIDI-клавиатуре","Play a MIDI keyboard first"));
    auto first=std::find_if(notes.begin(),notes.end(),[&](const Played& n){return clock-n.clock<=window;});
    auto bar=timing.barAt(timing.quarter(first->position));
    double start=onTimeline?timing.seconds(bar.start):std::max(0.,cursor);
    auto lengthQ=timing.meterAt(start).quarters();
    auto result=Clip::pattern(start,lengthQ,timing);
    result.name=tr("Захват MIDI","MIDI capture");
    double total=0;
    for(auto i=first;i!=notes.end();++i){
        double pos=std::max(0.,onTimeline?i->position-start:i->clock-first->clock);
        double length=std::max(.015,(i->release<0?clock:i->release)-i->clock);
        result.notes.push_back({timing.spanBeats(start,pos),timing.spanBeats(start+pos,length),i->key,i->velocity});
        result.notes.edit().back().release=i->releaseVelocity;
        result.notes.edit().back().gesture=i->gesture;
        total=std::max(total,pos+length);
    }
    if(onTimeline)result.duration=timing.nextBar(start+std::max(.0001,total-.0001))-start;
    else result.duration=timing.spanTime(start,std::max(lengthQ,std::ceil(timing.spanBeats(start,total-.0001)/lengthQ)*lengthQ));
    return result;
}
}
