#include "instruments.hpp"

namespace ml {
const char* arp::style(int i){
    constexpr Text list[]={{"Вверх","Up"},{"Вниз","Down"},{"Вверх-вниз","Up-down"},{"Вниз-вверх","Down-up"},
        {"По порядку","As played"},{"Случайно","Random"},{"К центру","Converge"},{"От центра","Diverge"},{"Вместе","Together"}};
    return list[clamp(i,0,int(std::size(list))-1)].get();
}
const char* arp::harmony(int i){
    constexpr Text list[]={{"Как сыграно","As played"},{"Октава","Octave"},{"Квинта","Fifth"},{"Мажор","Major"},
        {"Минор","Minor"},{"Сус 2","Sus 2"},{"Сус 4","Sus 4"},{"Маж. 7","Major 7"},{"Мин. 7","Minor 7"},
        {"Домин. 7","Dominant 7"},{"Уменьш.","Diminished"},{"Увелич.","Augmented"}};
    return list[clamp(i,0,int(std::size(list))-1)].get();
}
namespace {
struct Key {
    int note{},velocity{},channel{},count{};
};
constexpr int harmonies[][4]={{0,-1},{0,12,-1},{0,7,-1},{0,4,7,-1},{0,3,7,-1},{0,2,7,-1},{0,5,7,-1},
    {0,4,7,11},{0,3,7,10},{0,4,7,10},{0,3,6,-1},{0,4,8,-1}};
struct Pool {
    std::array<Key,128> set{};
    int count{};
    void build(const Slot& m,std::span<const Key> input){
        auto& p=m.p;
        int chord=clamp(int(p[arp::Chord]),0,11);
        int octaves=clamp(int(p[arp::Octaves]),1,4);
        int shift=int(p[arp::Transpose]);
        bool used[128]{};count=0;
        for(int octave=0;octave<octaves;++octave)for(auto hit:input){
            for(int step:harmonies[chord]){
                if(step<0)break;
                int key=hit.note+shift+step+octave*12;
                if(key>=128||key<0||used[key])continue;
                used[key]=true;
                set[count++]={key,hit.velocity,hit.channel};
            }
        }
        if(int(p[arp::Pattern])!=4)
            std::sort(set.begin(),set.begin()+count,[](Key a,Key b){return a.note<b.note;});
    }
    int pick(int64_t index,int mode,uint32_t& seed)const{
        if(count<=1)return 0;
        int j=int(index%count);
        if(mode==1)return count-1-j;
        if(mode==2||mode==3){
            int cycle=2*(count-1),k=int(index%cycle);
            int i=k<count?k:cycle-k;
            return mode==2?i:count-i-1;
        }
        if(mode==5){
            seed=1664525u*seed+1013904223u;
            return int((uint64_t(seed)*count)>>32);
        }
        if(mode==6||mode==7){
            if(mode==7)j=count-j-1;
            return j%2?count-1-j/2:j/2;
        }
        return j;
    }
};
}
vector<int> arpOrder(const Slot& m,std::span<const int> keys,int count){
    vector<Key> notes;
    for(int key:keys)notes.push_back({key,100});
    Pool pool;pool.build(m,notes);
    if(!pool.count)return {};
    vector<int> out;
    uint32_t seed=173;
    for(int i=0;i<count;++i){
        auto index=(i+int(m.p[arp::Offset]))/std::max(1,int(m.p[arp::Repeats]));
        out.push_back(pool.set[pool.pick(index,int(m.p[arp::Pattern]),seed)].note);
    }
    return out;
}
struct Arpeggiator::State {
    int rate;
    std::array<Key,arp::maxHeld> held{},playing{};
    std::array<bool,16> sustain{};
    int heldCount{},playingCount{};
    Pool keys;
    double pulse{};
    int64_t release{},step{};
    uint32_t seed{173},probability{127};
    bool latched{};
    explicit State(int sampleRate):rate(sampleRate){}
    void remove(int i){
        std::move(held.begin()+i+1,held.begin()+heldCount,held.begin()+i);--heldCount;
    }
    void prune(){
        for(int i=heldCount-1;i>=0;--i)if(held[i].count<=0&&!sustain[held[i].channel])remove(i);
    }
    void off(MidiBuffer& out,int sample){
        for(int i=0;i<playingCount;++i){
            auto& note=playing[i];out.add(sample,uint8_t(128|note.channel),uint8_t(note.note),0);
        }
        playingCount=0;
    }
};
Arpeggiator::Arpeggiator(int rate):state(std::make_unique<State>(rate)){}
Arpeggiator::~Arpeggiator()=default;
void Arpeggiator::reset(){*state=State(state->rate);}
void Arpeggiator::play(const Slot& m,MidiBuffer& data,int64_t start,int frames,const Timebase& clock){
    using namespace arp;
    auto& p=m.p;auto& s=*state;
    if(!s.heldCount&&!s.playingCount&&!data.count)return;
    bool latch=p[Latch]>.5f;
    if(s.latched&&!latch)s.prune();
    s.latched=latch;
    MidiBuffer out;
    double length=synth::beats[clamp(int(p[Rate]),3,13)];
    auto frameFor=[&](double q){return clock.seconds(q)*s.rate;};
    auto nextPulse=[&](double frame,double beats){
        return clock.advance(frame/s.rate,beats)*s.rate;
    };
    double swing=p[Swing]*.005;
    int event=0;
    for(int offset=0;offset<frames;){
        int64_t frame=start+offset;
        bool startNotes=!s.heldCount;
        while(event<data.count&&data.events[event].sample<=offset){
            auto e=data.events[event++];
            int status=e.status&240,ch=e.status&15;
            if(status==144&&e.value){
                if(latch&&std::none_of(s.held.begin(),s.held.begin()+s.heldCount,[](auto x){return x.count>0;})){
                    s.heldCount=0;startNotes=true;
                }
                int j=0;
                for(;j<s.heldCount;++j)if(s.held[j].note==e.key&&s.held[j].channel==ch)break;
                if(j<s.heldCount){s.held[j].count++;s.held[j].velocity=e.value;}
                else if(s.heldCount<maxHeld)s.held[s.heldCount++]={e.key,e.value,ch,1};
            }else if(status==128||status==144){
                for(int j=0;j<s.heldCount;++j){
                    auto& h=s.held[j];
                    if(h.note!=e.key||h.channel!=ch)continue;
                    h.count=std::max(0,h.count-1);
                    if(!h.count&&!latch&&!s.sustain[ch])s.remove(j);
                    break;
                }
                if(!s.heldCount)startNotes=true;
            }else if(status==176&&e.key==64){
                s.sustain[ch]=e.value>=64;
                if(!latch)s.prune();
            }else{
                if(status==176&&(e.key==120||e.key==123)){
                    s.heldCount=0;s.sustain={};s.off(out,offset);
                }
                if(out.count<maxEvents-2*maxHeld)out.add(offset,e.status,e.key,e.value);
            }
        }
        if(s.playingCount&&(frame>=s.release||!s.heldCount||startNotes))s.off(out,offset);
        if(startNotes&&s.heldCount){
            if(p[Restart]>.5f){
                auto pair=std::floor(clock.quarter(double(frame)/s.rate)/(2*length));
                s.step=std::max<int64_t>(0,int64_t(pair)*2);
                s.pulse=frameFor(pair*length*2);
                while(std::llround(s.pulse)<frame){
                    s.pulse=nextPulse(s.pulse,length*(1+(s.step%2?-swing:swing)));++s.step;
                }
            }else{s.step=0;s.pulse=double(frame);}
        }
        if(s.heldCount&&frame>=std::llround(s.pulse)){
            if(s.playingCount)s.off(out,offset);
            s.keys.build(m,{s.held.data(),size_t(s.heldCount)});
            auto delta=length*(1+(s.step%2?-swing:swing));
            s.release=std::max<int64_t>(frame+1,std::llround(nextPulse(s.pulse,delta*p[Gate]*.01)));
            int mode=int(p[arp::Pattern]),repeats=std::max(1,int(p[Repeats]));
            int64_t rank=(s.step+int(p[Offset]))/repeats;
            s.probability=1664525u*s.probability+1013904223u;
            if(s.keys.count&&(s.probability>>8)/16777216.f<p[Chance]*.01f){
                float velocity=p[Velocity]*.01f*(s.step%4==0?1+p[Accent]*.01f:1);
                int number=mode==8?s.keys.count:1;
                for(int j=0;j<number&&out.count+2*(j+1)<maxEvents;++j){
                    auto hit=s.keys.set[mode==8?j:s.keys.pick(rank,mode,s.seed)];
                    s.playing[s.playingCount++]=hit;
                    out.add(offset,uint8_t(144|hit.channel),uint8_t(hit.note),uint8_t(clamp(int(std::round(hit.velocity*velocity)),1,127)));
                }
            }
            s.pulse=std::max(double(frame+1),nextPulse(s.pulse,delta));++s.step;
        }
        int64_t next=start+frames;
        if(event<data.count)next=std::min(next,start+data.events[event].sample);
        if(s.heldCount)next=std::min(next,int64_t(std::llround(s.pulse)));
        if(s.playingCount)next=std::min(next,s.release);
        offset=std::max(offset+1,int(next-start));
    }
    out.sort();data.count=out.count;
    std::copy_n(out.events.begin(),data.count,data.events.begin());
}
Clip bakeArp(const Clip& clip,const Slot& m,const Timebase& clock,double start){
    if(!clip.midi||m.type!=Fx::Arp||clock.bpm<30||clock.bpm>320)throw Error(tr("Выберите MIDI-клип","Select a MIDI clip"));
    constexpr int rate=48000;
    Arpeggiator arp(rate);
    struct Event {int64_t sample;uint8_t type,key,value;};
    vector<Event> input;
    auto relative=[&](double beats){return clock.spanTime(start,beats);};
    double length=clock.spanBeats(start,clip.duration);
    for(auto& raw:clip.notes)if(!raw.muted){
        auto note=clipNote(clip,raw,length);
        if(!noteTriggered(note))continue;
        input.push_back({frames(relative(note.beat),rate),144,uint8_t(note.key),uint8_t(note.velocity)});
        input.push_back({frames(relative(note.beat+note.length),rate),128,uint8_t(note.key),note.release});
    }
    if(auto it=clip.controllers.find(64);it!=clip.controllers.end())for(auto& pt:it->second)
        input.push_back({frames(relative(pt.beat),rate),176,64,uint8_t(pt.value)});
    std::stable_sort(input.begin(),input.end(),[](auto& a,auto& b){return a.sample!=b.sample?a.sample<b.sample:a.type<b.type;});
    auto dest=clip;dest.notes.clear();dest.envelopes.reset();dest.controllers.erase(64);
    size_t cursor=0;
    int64_t last=frames(clip.duration,rate),base=frames(start,rate);
    std::array<int,128> held;held.fill(-1);
    auto finish=[&](int key,int64_t end){
        if(held[key]<0)return;
        auto& note=dest.notes.edit()[held[key]];held[key]=-1;
        note.length=std::max(.0001,clock.spanBeats(start,double(end)/rate)-note.beat);
    };
    for(int64_t i=0;i<last;i+=4096){
        MidiBuffer notes;
        int duration=int(std::min<int64_t>(4096,last-i));
        while(cursor<input.size()&&input[cursor].sample<i+duration){
            auto& e=input[cursor++];
            if(notes.count==maxEvents)throw Error(tr("Слишком много одновременных нот","Too many simultaneous notes"));
            notes.add(int(e.sample-i),e.type,e.key,e.value);
        }
        notes.sort();
        arp.play(m,notes,base+i,duration,clock);
        for(int k=0;k<notes.count;++k){
            auto& e=notes.events[k];
            if(e.status==144){
                finish(e.key,i+e.sample);
                held[e.key]=int(dest.notes.size());
                dest.notes.push_back({clock.spanBeats(start,double(i+e.sample)/rate),.1,e.key,e.value});
            }else if(e.status==128)finish(e.key,i+e.sample);
        }
        if(dest.notes.size()>500000)throw Error(tr("Разделите длинный клип на части","Split the long clip into sections"));
    }
    for(int key=0;key<128;++key)finish(key,last);
    return dest;
}
}
