#include "editing.hpp"
#include "expression.hpp"
#include <map>
#include <SDL3/SDL_stdinc.h>

namespace ml {
namespace {
struct Cursor {
    string_view data;size_t pos{};
    int byte(){if(pos>=data.size())throw Error(tr("Неполный файл MIDI","Truncated MIDI file"));return uint8_t(data[pos++]);}
    uint32_t number(int n) {uint32_t x=0;for(int i=0;i<n;++i)x=(x<<8)|byte();return x;}
    uint32_t delta(){
        uint32_t v=0;
        for(int i=0;i<4;++i){
            int b=byte();v=(v<<7)|(b&127);
            if(!(b&128))return v;
        }
        throw Error(tr("Повреждён интервал MIDI","Bad MIDI delta"));
    }
    string_view take(size_t n) {
        if(n>data.size()-pos)throw Error(tr("Неполный блок MIDI","Truncated MIDI chunk"));
        auto v=data.substr(pos,n);pos+=n;return v;
    }
};
void word(string& data,uint32_t v,int n){for(int i=n-1;i>=0;--i)data+=char(v>>(8*i));}
void delta(string& out,uint32_t tick) {
    uint8_t buf[5]{};int n=0;buf[n++]=uint8_t(tick&127);
    while((tick>>=7))buf[n++]=uint8_t(tick&127)|128;
    while(n)out+=char(buf[--n]);
}
void chunk(string& out,const string& data) {
    out+="MTrk";word(out,uint32_t(data.size()),4);out+=data;
}
}
MidiEvent controllerEvent(int type,int value,int position,int channel){
    int status=176,a=type,b=value;
    if(type==pitchBend){status=224;a=value&127;b=(value>>7)&127;}
    else if(type==channelPressure){status=208;a=value;b=0;}
    else if(type==programChange){status=192;a=value;b=0;}
    else if(type>=polyPressure){status=160;a=type-polyPressure;}
    return {position,uint8_t(status|clamp(channel,0,15)),uint8_t(a&127),uint8_t(b&127)};
}
void setController(Controllers& all,int kind,double beat,int value,double tol){
    if(kind<0||kind>polyPressure+127)return;
    auto& line=all[kind].edit();
    MidiPoint pt{std::max(0.,beat),clamp(value,0,controlMax(kind))};
    auto next=std::lower_bound(line.begin(),line.end(),pt.beat,[](auto x,double t){return x.beat<t;});
    if(next!=line.end()&&next->beat-pt.beat<=tol)*next=pt;
    else if(next!=line.begin()&&pt.beat-(next-1)->beat<=tol)*(next-1)=pt;
    else line.insert(next,pt);
}
void appendControls(MidiBuffer& out,const Controllers& all,int64_t start,int64_t stop,int64_t at,int size,int rate,const Timebase& tempo,bool seek,int channel){
    auto first=std::max(at,start),last=std::min(at+size,stop);
    if(first>=last)return;
    double firstBeat=tempo.quarter(double(start)/rate);
    auto position=[&](MidiPoint x)->int64_t{
        if(!tempo.tempoMap)return start+std::llround(x.beat*60.*rate/tempo.bpm);
        return frames(tempo.seconds(firstBeat+x.beat),rate);
    };
    for(auto& [kind,points]:all){
        if(points.empty())continue;
        auto it=std::lower_bound(points.begin(),points.end(),first,
            [&](MidiPoint x,int64_t time){return position(x)<time;});
        auto send=[&](int pos,int value){
            auto e=controllerEvent(kind,value,pos,channel);
            out.add(e.sample,e.status,e.key,e.value);
        };
        // Chase the value active before a seek without walking the earlier song.
        if(seek&&it!=points.begin()&&(it==points.end()||position(*it)>first))send(int(first-at),(it-1)->value);
        for(;it!=points.end()&&position(*it)<last;++it)send(int(position(*it)-at),it->value);
        // Keep sustain and pitch bend from carrying into the next clip.
        if(last==stop&&(kind==64||kind==pitchBend)&&it!=points.begin()&&(it-1)->value!=controlBase(kind))
            send(int(stop-1-at),controlBase(kind));
    }
}
MidiFile readMidi(const Path& file,const Timebase& session,bool timingOnly){
    auto bytes=readText(file,32*1024*1024);Cursor src{bytes};
    if(src.take(4)!="MThd")throw Error(tr("Это не MIDI-файл","Invalid MIDI file"));
    Cursor header{src.take(src.number(4))};
    int format=header.number(2),tracks=header.number(2),ppq=header.number(2);
    if(format>1||tracks>512||ppq<=0||ppq>=32768)throw Error(tr("Неподдерживаемое разрешение времени MIDI","Unsupported MIDI time base"));
    MidiFile result;int color=0;
    struct Change {double bpm{};Signature meter{0,0};};
    std::map<uint64_t,Change> guide;guide.emplace(0,Change{});
    vector<double> lengths;
    for(int i=0;i<tracks;++i) {
        if(src.take(4)!="MTrk")throw Error(tr("Повреждена дорожка MIDI","Invalid MIDI track"));
        Cursor c{src.take(src.number(4))};
        uint64_t ticks=0;
        int last=0;
        struct Held{double beat;int vel;};
        std::map<int,Held> held;
        std::map<int,vector<Note>> byChannel;
        std::map<int,Controllers> controls;
        // An MPE Configuration Message distinguishes member channels from
        // unrelated multitimbral parts. A regular multichannel file stays split.
        std::array<int,16> msb{},lsb{},ranges{},zone{};
        msb.fill(127);lsb.fill(127);ranges.fill(48);
        string name;
        while(c.pos<c.data.size()){
            ticks+=c.delta();
            if(ticks>uint64_t(ppq)*864000)throw Error(tr("Слишком длинная дорожка MIDI","MIDI track is too long"));
            double beat=double(ticks)/ppq;
            int status=c.byte();
            if(status<128){if(last<128)throw Error(tr("В MIDI пропущен статус события","Invalid MIDI running status"));status=last;--c.pos;}
            if(status==255){
                int type=c.byte();auto content=c.take(c.delta());
                if(type==0x2f)break;
                if(type==3&&content.size()<128){
                    bool plain=true;
                    const char* text=content.data();size_t len=content.size();
                    while(len){auto cp=SDL_StepUTF8(&text,&len);if(cp<32||cp==0xfffd){plain=false;break;}}
                    if(plain)name=content;
                }
                if(type==0x58&&content.size()==4&&uint8_t(content[1])<=5){
                    Signature signature{uint8_t(content[0]),1<<uint8_t(content[1])};
                    if(signature.valid())guide[ticks].meter=signature;
                }
                if(type==0x51&&content.size()==3){
                    auto us=Cursor{content}.number(3);
                    if(us>0){guide[ticks].bpm=clamp(60000000./us,30.,320.);result.explicitTempo=true;}
                }
                if(guide.size()>Timebase::maxTempoPoints)throw Error(tr("Слишком много изменений темпа в MIDI","Too many MIDI tempo changes"));
                continue;
            }
            if(status==0xf0||status==0xf7){c.take(c.delta());continue;}
            if(status>=0xf0)throw Error(tr("Неподдерживаемое системное событие MIDI","Unsupported system MIDI event"));
            last=status;
            int ch=status&15,type=status&240;
            int a=c.byte()&127,b=(type==192||type==208)?0:c.byte()&127;
            if(timingOnly)continue;
            if(!ticks&&type==176){
                if(a==101)msb[ch]=b;
                if(a==100)lsb[ch]=b;
                if(a==6&&!msb[ch]){
                    if(lsb[ch]==6&&(ch==0||ch==15)&&b<=15)zone[ch]=b;
                    else if(!lsb[ch]&&b>=1&&b<=96)ranges[ch]=b;
                }
            }
            if(type!=144&&type!=128){
                int kind=type==224?pitchBend:type==208?channelPressure:type==192?programChange:type==160?polyPressure+a:a;
                int value=type==224?(b<<7)|a:type==208||type==192?a:b;
                setController(controls[ch],kind,beat,value,0.);
                byChannel.try_emplace(ch);
                continue;
            }
            int key=ch*128+a;
            auto it=held.find(key);
            if(it!=held.end()){
                if(beat>it->second.beat){
                    auto& note=byChannel[ch].emplace_back(Note{it->second.beat,beat-it->second.beat,a,it->second.vel});
                    if(type==128)note.release=uint8_t(b);
                }
                held.erase(it);
            }
            if(type==144&&b)held[key]={beat,b};
        }
        for(auto& [key,start]:held)byChannel[key/128].push_back({start.beat,std::max(.125,double(ticks)/ppq-start.beat),key%128,start.vel});
        if(zone[0]&&zone[15]&&zone[0]+zone[15]>14)zone.fill(0);
        for(int manager:{0,15})if(zone[manager]){
            auto& target=byChannel[manager];
            for(int k=1;k<=zone[manager];++k){
                int ch=manager?15-k:k;
                if(auto found=byChannel.find(ch);found!=byChannel.end()){
                    for(auto& note:found->second){
                        mpe::fromMidi(note,controls[ch],note.beat,note.beat+note.length,ranges[ch]);
                        target.push_back(std::move(note));
                    }
                    byChannel.erase(found);
                }
                controls.erase(ch);
            }
            for(int cc:{6,100,101}){
                auto& map=controls[manager];
                auto it=map.find(cc);
                if(it!=map.end()){
                    std::erase_if(it->second.edit(),[](auto& pt){return pt.beat==0;});
                    if(it->second.empty())map.erase(it);
                }
            }
        }
        for(auto& [ch,notes]:byChannel) {
            if(notes.empty()&&controls[ch].empty())continue;
            if(result.tracks.size()>=maxTracks)throw Error(tr("Слишком много каналов MIDI","Too many MIDI channels"));
            std::sort(notes.begin(),notes.end(),[](auto& a,auto& b){return a.beat<b.beat;});
            double beats=1;
            for(auto& n:notes)beats=std::max(beats,n.beat+n.length);
            for(auto& [kind,points]:controls[ch])if(!points.empty())beats=std::max(beats,points.back().beat+1./ppq);
            auto& t=result.tracks.emplace_back();t.color=color++%8;t.midiChannel=ch;
            t.mpeMode=zone[ch]>0;
            if(t.mpeMode)t.midiChannel=0;
            t.name=(name.empty()?utf8(file.stem()):name)+(t.mpeMode?string(" · MPE"):fmt(" · %02d",ch+1));
            t.instrument=ch==9?Instrument::Drums:Instrument::Keys;
            lengths.push_back(beats);
            auto clip=Clip::pattern(0,beats,120);
            clip.name=t.name;clip.notes=std::move(notes);clip.controllers=std::move(controls[ch]);clip.scene=0;t.clips.push_back(std::move(clip));
        }
    }
    if(!timingOnly&&result.tracks.empty())throw Error(tr("MIDI не содержит нот","No notes in MIDI file"));
    vector<TempoPoint> points;
    double bpm=120;
    for(auto& [tick,event]:guide){
        if(event.bpm>0)bpm=event.bpm;
        points.push_back({double(tick)/ppq,bpm,event.meter});
    }
    static_cast<Timebase&>(result)=Timebase::build(std::move(points));
    const auto& clock=session.bpm>0?session:static_cast<const Timebase&>(result);
    for(size_t i=0;i<result.tracks.size();++i){
        double q=result.barAt(std::max(0.,lengths[i]-1.e-7)).next;
        result.tracks[i].clips[0].duration=clock.seconds(q);
    }
    return result;
}
void writeMidi(const Project& p,const Path& dest) {
    constexpr int ppq=960;
    struct Event{uint32_t tick;int kind,key,value;};
    vector<string> chunks;
    int index=0,expressivePort=1;
    for(auto& t:p.tracks){
        vector<Event> events;
        mpe::Plan plan;plan.build(t,p);
        int channel=plan.active?0:t.midiChannel;
        if(channel<0){
            bool percussion=t.instrument==Instrument::Drums||t.instrument==Instrument::Pads;
            channel=percussion?9:index++%15;
            if(!percussion&&channel>=9)++channel;
        }
        for(auto& c:t.clips)if(c.midi&&!c.muted&&!c.sessionOnly){
            for(auto& [control,line]:c.controllers)for(auto& pt:line)if(pt.beat<p.spanBeats(c.start,c.duration)){
                auto e=controllerEvent(control,pt.value,0,channel);
                events.push_back({uint32_t(std::llround((p.quarter(c.start)+pt.beat)*ppq)),e.status,e.key,e.value});
            }
        }
        for(auto& c:t.clips)if(c.midi&&!c.muted&&!c.sessionOnly)for(auto& raw:c.notes)if(!raw.muted){
            auto n=clipNote(c,raw,p.spanBeats(c.start,c.duration));
            if(n.muted||n.chance<=0)continue;
            double at=p.quarter(c.start)+n.beat;
            auto on=uint32_t(std::llround(at*ppq));
            if(n.beat>=p.spanBeats(c.start,c.duration))continue;
            auto off=uint32_t(std::llround(std::min(at+n.length,p.quarter(c.end()))*ppq));
            int ch=plan.active?plan.channel(raw.id):channel;
            off=std::max(off,on+1);
            events.push_back({on,144+ch,n.key,n.velocity});
            events.push_back({off,128+ch,n.key,n.release});
            if(plan.active&&ch){
                for(int axis=0;axis<mpe::Count;++axis){
                    int last=-1;
                    auto send=[&](uint32_t tick,double phase){
                        int val=mpe::encode(axis,n.gesture?n.gesture->at(axis,phase):mpe::centre(axis));
                        if(last==val)return;
                        last=val;
                        auto e=controllerEvent(mpe::control(axis),val,0,ch);
                        events.push_back({tick,e.status,e.key,e.value});
                    };
                    send(on,0.);
                    if(n.gesture&&n.gesture->lines[axis].size()>1){
                        double ticks=std::max(n.length*ppq,1.);
                        uint32_t step=std::max(5u,(off-on)/16384);
                        for(uint32_t x=step;x<off-on;x+=step)send(on+x,x/ticks);
                        if(off>on+1)send(off-1,std::min(1.,(off-on)/ticks));
                    }
                }
            }
            if(events.size()>6000000)throw Error(tr("Слишком много событий MIDI","Too many MIDI events"));
        }
        if(events.empty())continue;
        std::stable_sort(events.begin(),events.end(),[](auto& a,auto& b){
            auto order=[](int status){return (status&240)==128?0:(status&240)==144?2:1;};
            return a.tick==b.tick?order(a.kind)<order(b.kind):a.tick<b.tick;
        });
        string chunk;chunk.append("\0\xff\x03",3);delta(chunk,uint32_t(t.name.size()));chunk+=t.name;
        if(plan.active){
            // Give each full lower zone its own SMF port and declare it with RPN 6.
            chunk.append("\0\xff\x21\x01",4);chunk+=char(expressivePort++%128);
            auto cc=[&](int a,int b){chunk+=char(0);chunk+=char(176);chunk+=char(a);chunk+=char(b);};
            cc(101,0);cc(100,6);cc(6,15);cc(101,127);cc(100,127);
        }
        uint32_t last=0;
        for(auto& e:events){
            if(e.tick-last>0x0fffffff)throw Error(tr("Превышен допустимый интервал MIDI","MIDI gap exceeds limit"));
            delta(chunk,e.tick-last);last=e.tick;chunk+=char(e.kind);chunk+=char(e.key);
            if((e.kind&240)!=192&&(e.kind&240)!=208)chunk+=char(e.value);
        }
        chunk.append("\0\xff\x2f\0",4);chunks.push_back(chunk);
    }
    if(chunks.empty())throw Error(tr("В проекте нет MIDI-нот","The project has no MIDI notes"));
    string data="MThd";word(data,6,4);word(data,1,2);word(data,uint32_t(chunks.size()+1),2);word(data,ppq,2);
    // SMF is step-based. Split ramps until the midpoint timing error is
    // below 0.1 ms, then use the exact mean microseconds per quarter for
    // each tick interval. Signature markers remain independent of tempo.
    std::map<uint32_t,Signature> ticks;
    auto marks=p.tempoPoints();
    for(auto& m:marks){
        auto at=uint32_t(std::llround(m.beat*ppq));
        if(ticks.contains(at))throw Error(tr("Соседние точки темпа ближе одного тика MIDI","Two tempo points fall on the same MIDI tick"));
        ticks.emplace(at,m.meter);
    }
    auto refine=[&](auto&& self,uint32_t a,uint32_t b)->void{
        if(b-a<2)return;
        auto mid=a+(b-a)/2;
        double start=p.seconds(double(a)/ppq),end=p.seconds(double(b)/ppq);
        if(std::abs(p.seconds(double(mid)/ppq)-std::lerp(start,end,double(mid-a)/(b-a)))<.0001)return;
        if(ticks.size()>=Timebase::maxTempoPoints)throw Error(tr("Для MIDI слишком много точек темпа","Too many tempo events for MIDI export"));
        ticks.emplace(mid,Signature{0,0});self(self,a,mid);self(self,mid,b);
    };
    for(size_t i=0;i+1<marks.size();++i)if(marks[i].ramp)
        refine(refine,uint32_t(std::llround(marks[i].beat*ppq)),uint32_t(std::llround(marks[i+1].beat*ppq)));
    string meta;uint32_t last=0;
    double elapsed=0;
    for(auto it=ticks.begin();it!=ticks.end();++it){
        auto [tick,sig]=*it;
        if(tick-last>0x0fffffff)throw Error(tr("Превышен допустимый интервал MIDI","MIDI gap exceeds limit"));
        delta(meta,tick-last);last=tick;
        double us=60000000./marks.back().bpm;
        if(auto next=std::next(it);next!=ticks.end()){
            double beats=double(next->first-tick)/ppq;
            us=std::round(1.e6*(p.seconds(double(next->first)/ppq)-elapsed)/beats);
            us=clamp(us,187500.,2000000.);
            elapsed+=us*beats/1.e6;
        }
        meta.append("\xff\x51\x03",3);word(meta,uint32_t(std::llround(us)),3);
        if(sig.valid()){
            meta.append("\0\xff\x58\x04",4);meta.push_back(char(sig.numerator));
            int log=0;while(log<5&&(1<<log)<sig.denominator)++log;
            meta.push_back(char(log));meta.push_back(24);meta.push_back(8);
        }
    }
    meta.append("\0\xff\x2f\0",4);
    chunk(data,meta);for(auto& t:chunks)chunk(data,t);
    saveText(dest,data);
}
}
