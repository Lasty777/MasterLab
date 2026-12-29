#include "clip_envelopes.hpp"
#include "render.hpp"

namespace ml {
Clip printClipEnvelopes(const Clip& current,const Timebase& timing,int rate,const Paths& paths,const Path& folder,const Progress& cb){
    if(!current.envelopes||!current.envelopes->count(true))
        throw Error(tr("Сначала включите огибающую","Enable at least one clip envelope"));
    auto result=current;
    if(current.midi){
        double beats=timing.spanBeats(current.start,current.duration);
        for(auto& note:result.notes.edit())note=clipNote(current,note,beats);
    }else{
        if(!current.src||current.duration<.001)throw Error(tr("Нет исходника","Missing audio source"));
        auto file=availableName(folder,current.name+tr(" - Огибающие"," - Envelopes"),".wav");
        Project only;
        static_cast<Timebase&>(only)=timing;
        only.rate=rate;only.master.fx.clear();
        auto& copy=only.addTrack("Clip").clips.emplace_back(current);
        copy.muted=copy.sessionOnly=false;
        MixGraph graph(only,{},true);
        AudioBlock block;
        auto at=frames(copy.start,rate),count=frames(copy.end(),rate)-at;
        Writer writer(file,{Format::Float32,rate,false},uint64_t(count));
        for(int64_t start=0;start<count;){
            auto n=int(std::min<int64_t>(blockMax,count-start));
            graph.render(at+start,n,block);
            writer.write({block.master.data(),size_t(n)});
            start+=n;
            if(start%16384==0||start==count)progress(cb,.9f*float(double(start)/count));
        }
        writer.finish();
        try{
            auto src=Source::read(file,paths.cache,[&](float v){progress(cb,.9f+v*.1f);});
            result=Clip::audio(std::move(src),current.start);
            result.name=current.name;result.id=current.id;result.follow=current.follow;
            result.scene=current.scene;result.sessionOnly=current.sessionOnly;result.muted=current.muted;
        }catch(...){std::error_code ec;fs::remove(file,ec);throw;}
    }
    result.envelopes.reset();
    return result;
}
Param clipRange(bool midi,int target){
    static constexpr Param audio[]={
        {{"Уровень","Gain"},-100,18,0,.1f,Unit::dB},
        {{"Баланс","Balance"},-1,1,0,.01f},
        {{"Ширина","Width"},0,2,1,.01f},
        {{"Центр","Mid"},-100,18,0,.1f,Unit::dB},
        {{"Стороны","Side"},-100,18,0,.1f,Unit::dB},
        {{"Смещение","Sample offset"},-16,16,0,1.f/16}
    };
    static constexpr Param notes[]={
        {{"Сила удара","Velocity"},0,200,100,1,Unit::Percent},
        {{"Транспозиция","Transpose"},-48,48,0,1,Unit::Semitone},
        {{"Вероятность","Probability"},0,100,100,1,Unit::Percent},
        {{"Длина ноты","Gate length"},1,100,100,1,Unit::Percent},
        {{"Разброс","Deviation"},-126,126,0,1},
        {{"Отпускание","Release velocity"},0,127,0,1}
    };
    static_assert(std::size(audio)==clipTargets&&std::size(notes)==clipTargets);
    int index=clamp(target,0,clipTargets-1);
    if(midi)return notes[index];
    return audio[index];
}
void Clip::trimEnvelopes(double first,double length){
    if(!envelopes||length<=0)return;
    auto layers=ClipEnvelopes::get(*this);
    for(auto& line:layers.lanes)if(!line.curve.points.empty()){
        if(!line.period){
            line.period=length;line.restart=true;line.loop=false;
        }
        line.offset+=first;
        if(line.loop)line.offset-=std::floor(line.offset/line.period)*line.period;
    }
    layers.assign(*this);
}
namespace {
uint32_t draw(Id id,int64_t cycle,uint32_t salt=0){
    uint32_t x=uint32_t(id)^(uint32_t(cycle)*0x85ebca6bU)^salt;
    x^=x>>16;x*=0x7feb352d;x^=x>>15;
    return x;
}
}
bool noteTriggered(const Note& n,int64_t cycle){
    return !n.muted&&(n.chance>=1||draw(n.id,cycle)/4294967296.<n.chance);
}
Note clipNote(const Clip& c,const Note& raw,double quarters,int64_t iteration,double elapsed){
    auto note=raw;
    float scale=1.f;
    if(c.envelopes){
        int i=-1;
        for(auto& line:c.envelopes->lanes){
            ++i;if(!line.active())continue;
            auto v=line.curve.rawAt(line.phase(note.beat,quarters,elapsed));
            switch(i){
            case 0:scale=v*.01f;break;
            case 1:note.key=clamp(note.key+int(std::lround(v)),0,127);break;
            case 2:note.chance=clamp(note.chance*.01f*v,0.f,1.f);break;
            case 3:note.length=std::max(.0001,note.length*v*.01);break;
            case 4:note.deviation=int8_t(clamp(int(std::lround(v)),-126,126));break;
            case 5:note.release=uint8_t(clamp(int(std::lround(v)),0,127));break;
            }
        }
    }
    if(note.deviation){
        auto r=draw(note.id,iteration,0x93d84751U)/4294967295.;
        note.velocity+=int(std::lround(r*note.deviation));note.deviation=0;
    }
    if(scale<=0)note.muted=true;
    note.velocity=clamp(int(std::lround(note.velocity*scale)),1,127);
    return note;
}
}
