#include "replay.hpp"
namespace ml {
int Replay::limit(int rate){
    if(rate<8000||rate>384000)return 0;
    // Keep the armed ring below 48 MiB, also on high sample rate sessions.
    return std::min(120,int((48*1024*1024)/(sizeof(Frame)*rate)));
}
void Replay::arm(int rate,int seconds,bool pre){
    if(seconds<1||seconds>limit(rate))throw Error(tr("Недопустимый размер памяти аудио","Invalid audio history length"));
    vector<Frame> next(size_t(rate)*seconds);
    vector<Part> start(maxParts);
    std::lock_guard lock(guard);
    buffer.swap(next);parts.swap(start);
    written=mark=used=0;missed=0;gap=false;
    dry=pre;length=seconds;count=0;hz=rate;
}
void Replay::clear(){
    vector<Frame> old;
    vector<Part> indexes;
    std::lock_guard lock(guard);
    hz=0;length=0;count=0;dry=false;missed=0;gap=false;
    written=mark=used=0;
    buffer.swap(old);parts.swap(indexes);
}
void Replay::push(int rate,int serial,int64_t position,bool keys,std::span<const Frame> before,
                  std::span<const Frame> master,int64_t loopStart,int64_t loopEnd){
    if(!armed()||master.empty()||master.size()!=before.size())return;
    std::unique_lock lock(guard,std::try_to_lock);
    if(!lock){missed.fetch_add(master.size(),std::memory_order_relaxed);gap=true;return;}
    if(hz!=rate||buffer.empty())return;
    auto input=preMaster()?before:master;
    auto capacity=int64_t(buffer.size());
    if(position<0){
        auto skip=size_t(std::min<int64_t>(-position,input.size()));
        input=input.subspan(skip);position+=skip;
    }
    bool looping=!keys&&loopEnd>loopStart&&loopStart>=0;
    while(!input.empty()){
        if(looping&&position>=loopEnd)position=loopStart+(position-loopEnd)%(loopEnd-loopStart);
        int64_t n=input.size();
        if(looping)n=std::min(n,loopEnd-position);
        n=std::min(n,capacity-written%capacity);
        auto& prev=parts[(mark+maxParts-1)%maxParts];
        if(gap.exchange(false)||!used||prev.serial!=serial||prev.keys!=keys||prev.position+written-prev.first!=position){
            parts[mark]={written,position,serial,keys};
            mark=(mark+1)%maxParts;
            used=std::min(used+1,maxParts);
        }
        std::copy_n(input.data(),n,buffer.data()+written%capacity);
        written+=n;position+=n;
        input=input.subspan(size_t(n));
    }
    count.store(int(std::min(written,capacity)),std::memory_order_relaxed);
}
Replay::Snapshot Replay::snapshot(){
    Snapshot result;
    std::lock_guard lock(guard);
    result.pre=preMaster();result.rate=rate();result.missing=missed;
    const int size=framesReady();
    if(size<=0||buffer.empty())return result;
    result.samples.resize(size);
    const auto start=written-size;
    int from=int(start%buffer.size());
    int head=std::min(size,int(buffer.size())-from);
    std::copy_n(buffer.data()+from,head,result.samples.data());
    std::copy_n(buffer.data(),size-head,result.samples.data()+head);
    for(int i=used;i>0;--i){
        auto p=parts[(mark-i+maxParts)%maxParts];
        auto end=i==1?written:parts[(mark-i+1+maxParts)%maxParts].first;
        if(end<=start)continue;
        if(p.first<start){p.position+=start-p.first;p.first=start;}
        p.first-=start;
        result.parts.push_back(p);
    }
    return result;
}
int Replay::Snapshot::locate(int64_t first)const{
    auto found=std::upper_bound(parts.begin(),parts.end(),first,[](int64_t key,auto& part){return key<part.first;});
    return int(found-parts.begin())-1;
}
int64_t Replay::Snapshot::timeline(int64_t first,int64_t last)const{
    int i=locate(first);
    if(first<0||last<=first||i<0||parts[i].keys||(i+1<int(parts.size())&&last>parts[i+1].first))return -1;
    return parts[i].position+first-parts[i].first;
}
}
