#include "recording.hpp"

namespace ml {
string InputTake::name()const{
    int n=route.channel+1;
    return route.stereo?fmt(tr("Входы %d–%d","Inputs %d–%d"),n,n+1):fmt(tr("Вход %d","Input %d"),n);
}
void InputTake::validate(int channels)const{
    if(channels<1||channels>maxInputs||route.channel<0||route.channel+int(route.stereo)>=channels)
        throw Error(name()+fmt(tr(" недоступен. Устройство сообщает каналов — %d."," unavailable. Device reports %d channels."),channels));
    if(!std::isfinite(route.gain)||route.gain< -36||route.gain>24)
        throw Error(tr("Недопустимый уровень входа","Invalid input gain"));
}
float InputTake::extract(std::span<const float> input,int channels,std::span<Frame> dest)const{
    validate(channels);
    if(input.size()<dest.size()*channels)throw Error(tr("Неполный блок входа","Incomplete input block"));
    float gain=toGain(route.gain),peak=0;
    size_t i=route.channel;
    for(auto& x:dest){
        x={finite(input[i])*gain,finite(input[i+int(route.stereo)])*gain};
        peak=std::max(peak,x.peak());i+=channels;
    }
    return peak;
}
vector<InputTake> planInputs(const Project& p,const ListenInputs& listen,int block,bool loop){
    vector<InputTake> plan;
    size_t needed=p.tracks.size();
    std::set<Id> tracks;
    for(int i=0;i<maxInputs;++i){
        auto& row=p.inputs[i];
        if(!row.armed)continue;
        InputTake n{i,row};n.validate(maxInputs);
        if(auto* t=p.track(row.track)){
            if(t->frozen)throw Error(t->name+tr(" — сначала разморозьте дорожку"," — unfreeze this track first"));
            if(!tracks.insert(t->id).second)
                throw Error(t->name+tr(" — выберите разные дорожки для записи"," — use separate destination tracks"));
            if(loop&&t->takes.size()>=takeLimit)throw Error(t->name+tr(" — нет свободных дублей"," — take lane limit reached"));
        }else{
            if(++needed>maxTracks)throw Error(tr("Недостаточно свободных дорожек","Not enough free tracks"));
            n.create=true;n.route.track=newId();
        }
        if(listen[i])n.monitor=make_shared<RecordFeed>(std::max(8192,8*block));
        plan.push_back(std::move(n));
    }
    if(plan.empty())throw Error(tr("Включите хотя бы один вход для записи","Arm at least one input to record"));
    return plan;
}
void attachInputs(Project& project,const vector<InputTake>& plan){
    for(auto& n:plan)if(n.create){
        auto& track=project.addTrack(n.name());track.id=n.route.track;
        project.inputs[n.index].track=track.id;
    }
}
RecordFeed::RecordFeed(size_t capacity):data(std::max<size_t>(1,capacity)){}
size_t RecordFeed::available()const{
    auto r=tail.load(std::memory_order_relaxed);
    return size_t(head.load(std::memory_order_acquire)-r);
}
size_t RecordFeed::push(std::span<const Frame> in){
    auto w=head.load(std::memory_order_relaxed);
    auto r=tail.load(std::memory_order_acquire);
    auto n=std::min(in.size(),data.size()-size_t(w-r));
    size_t at=size_t(w%data.size()),first=std::min(n,data.size()-at);
    std::copy_n(in.data(),first,data.data()+at);
    if(n>first)std::copy_n(in.data()+first,n-first,data.data());
    head.store(w+n,std::memory_order_release);
    if(n!=in.size())overflow=true;
    return n;
}
size_t RecordFeed::pop(std::span<Frame> out,bool mix){
    auto r=tail.load(std::memory_order_relaxed);
    auto n=std::min(out.size(),size_t(head.load(std::memory_order_acquire)-r));
    size_t at=size_t(r%data.size()),first=std::min(n,data.size()-at);
    if(mix){
        for(size_t i=0;i<first;++i)out[i]+=data[at+i];
        for(size_t i=first;i<n;++i)out[i]+=data[i-first];
    }else{
        std::copy_n(data.data()+at,first,out.data());
        if(n>first)std::copy_n(data.data(),n-first,out.data()+first);
    }
    tail.store(r+n,std::memory_order_release);
    return n;
}
void RecordRun::tap(int64_t at,int rate,std::span<const Frame> samples)const{
    if(!print||!feed)return;
    auto lo=std::max(at,frames(start,rate)),hi=at+int64_t(samples.size());
    if(!loop&&end>start)hi=std::min(hi,frames(end,rate));
    if(hi>lo)feed->push(samples.subspan(size_t(lo-at),size_t(hi-lo)));
}
float inputStage(std::span<Frame> in,RecordChannels channels,float gain){
    float peak=0;
    for(auto& x:in){
        switch(channels){
            case RecordChannels::Left:x.r=x.l;break;
            case RecordChannels::Right:x.l=x.r;break;
            case RecordChannels::Mono:x={x.mid(),x.mid()};break;
            case RecordChannels::Stereo:break;
        }
        x=x*gain;
        peak=std::max(peak,x.peak());
    }
    return peak;
}
void addTake(Track& t,Clip take){
    if(t.takes.size()>=takeLimit)throw Error(tr("Достигнут предел дублей","Take lane limit reached"));
    take.id=newId();take.scene=-1;take.sessionOnly=false;take.muted=false;take.follow={};
    t.takes.push_back(std::move(take));
}
Id promoteTake(Track& t,const Clip& take,double from,double to,const Timebase& bpm,double crossfade){
    auto a=std::max(from,take.start),b=std::min(to,take.end());
    if(b-a<minSpan)return 0;
    auto clip=take.section(a,b,bpm);
    clip.scene=-1;clip.sessionOnly=false;clip.muted=false;
    t.remove(a,b,bpm,false,false);
    // Take enough material from both original performances for the overlap.
    // The fades are created only where both clips have audio to contribute.
    if(!clip.midi&&clip.src&&crossfade>0){
        auto w=std::min(crossfade,(b-a)*.25);
        for(auto& c:t.clips){
            if(c.sessionOnly||c.midi||!c.src||c.muted)continue;
            if(std::abs(c.end()-a)<.000001){
                double width=std::min({w,a-take.start,c.duration*.5});
                if(width>minSpan){
                    clip=take.section(a-width,b,bpm);
                    clip.fade(true,float(width),Curve::EqualPower);
                    c.fade(false,float(width),Curve::EqualPower);
                }
            }
        }
        for(auto& c:t.clips){
            if(c.sessionOnly||c.midi||!c.src||c.muted)continue;
            if(std::abs(c.start-b)<.000001){
                double width=std::min({w,take.end()-b,c.duration*.5});
                if(width>minSpan){
                    auto next=take.section(clip.start,b+width,bpm);
                    next.fadeIn=clip.fadeIn;next.inShape=clip.inShape;
                    next.fade(false,float(width),Curve::EqualPower);
                    c.fade(true,float(width),Curve::EqualPower);
                    clip=std::move(next);
                }
            }
        }
    }
    auto id=clip.id;clip.scene=-1;clip.sessionOnly=false;clip.muted=false;
    t.clips.push_back(std::move(clip));t.sort();return id;
}
AddedTakes placeRecording(Track& t,Clip clip,const RecordRun& run,const Timebase& bpm,int sr,bool replace){
    AddedTakes result;
    if(clip.duration<minSpan)return result;
    const auto period=run.length(sr);
    if(run.loop&&period>0){
        // Keep the entire underlying performance in one file. A partial last
        // take is available even when a previous, full pass is selected.
        const auto limit=frames(clip.duration,sr);
        const auto delta=frames(clip.start-run.start,sr);
        size_t selected=t.takes.size();
        for(int64_t start=0;start<limit+delta;start+=period){
            int64_t first=std::max(start-delta,int64_t(0)),end=std::min(limit,start+period-delta);
            if(end-first<frames(minSpan,sr))continue;
            if(t.takes.size()>=takeLimit){result.truncated=true;break;}
            auto pass=clip.section(clip.start+double(first)/sr,clip.start+double(end)/sr,bpm);
            if(pass.midi&&pass.notes.empty()&&pass.controllers.empty())continue;
            double target=run.start+double(first+delta-start)/sr;
            if(pass.midi&&bpm.tempoMap&&target!=pass.start){
                // The input clock is continuous through a loop wrap. Preserve
                // wall time within the pass before converting back to quarters.
                auto remap=[&](double q){return bpm.spanBeats(target,bpm.spanTime(pass.start,q));};
                for(auto& note:pass.notes.edit()){
                    double end=remap(note.beat+note.length);
                    note.beat=remap(note.beat);note.length=end-note.beat;
                }
                for(auto& [key,points]:pass.controllers)for(auto& pt:points.edit())pt.beat=remap(pt.beat);
            }
            pass.start=target;
            pass.name=fmt(tr("Дубль %d","Take %d"),int(t.takes.size()+1));
            if(end-first==period||!result.passes)selected=t.takes.size();
            addTake(t,std::move(pass));++result.passes;
        }
        if(!result.passes)return result;
        clip=t.takes[selected];clip.id=newId();
    }else if(run.end>run.start&&clip.end()>run.end){
        if(clip.start+minSpan>run.end)return result;
        clip=clip.section(clip.start,run.end,bpm);
    }
    if(replace||run.loop){
        auto prior=t.portion(clip.start,clip.end(),bpm);
        for(auto& old:prior)if(t.takes.size()<takeLimit){old.moveTo(old.start+clip.start,bpm);addTake(t,std::move(old));}
        t.remove(clip.start,clip.end(),bpm,false,false);
    }
    result.selected=clip.id;clip.scene=t.freeScene();
    t.clips.push_back(std::move(clip));t.sort();
    return result;
}
}
