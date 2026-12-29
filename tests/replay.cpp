#include "check.hpp"
#include "audio/replay.hpp"
#include <iostream>
using namespace ml;
int main()try{
    for(int rate:{8000,44100,48000,88200,96000,192000,384000}){
        CHECK(Replay::limit(rate)>=15&&int64_t(Replay::limit(rate))*rate*sizeof(Frame)<=48*1024*1024);
    }
    Replay r;
    vector<Frame> a(32203),b(a.size());
    for(size_t i=0;i<a.size();++i){
        a[i]={float(i),-float(i)};b[i]={float(i)+1,float(i)+.5f};
    }
    CHECK(!r.armed()&&!r.framesReady());
    r.push(8000,1,0,false,a,b);CHECK(!r.framesReady());
    r.arm(8000,1,true);
    CHECK(r.rate()==8000&&r.armed()&&r.preMaster()&&r.seconds()==1);
    r.push(48000,1,0,false,a,b);
    CHECK(!r.framesReady());
    r.push(8000,2,43,false,a,b);
    auto x=r.snapshot();
    CHECK(r.framesReady()==8000&&x.parts.size()==1&&x.timeline(0,8000)==24246);
    CHECK(x.samples[0].l==24203&&x.samples.back().r==-32202&&x.rate==8000&&x.pre&&!x.missing);
    CHECK(x.timeline(-1,4)==-1&&x.timeline(100,100)==-1);
    r.clear();
    CHECK(!r.armed()&&!r.framesReady()&&r.snapshot().samples.empty());
    r.arm(8000,1,false);
    r.push(8000,3,-50,false,{a.data(),100},{b.data(),100});
    x=r.snapshot();CHECK(x.samples.size()==50&&x.samples[0].l==51&&x.timeline(9,43)==9);
    r.push(8000,3,50,false,{a.data(),50},{b.data(),50});
    r.push(8000,4,100,true,{a.data(),50},{b.data(),50});
    r.push(8000,5,333,false,{a.data(),99},{b.data(),99},300,350);
    x=r.snapshot();
    CHECK(x.parts.size()==5&&x.parts[0].first==0&&x.parts[1].first==100&&x.parts[1].keys);
    CHECK(x.timeline(0,100)==0&&x.timeline(0,101)<0&&x.timeline(101,143)<0);
    CHECK(x.timeline(150,167)==333&&x.timeline(166,170)<0&&x.timeline(167,217)==300&&x.timeline(217,249)==300);
    CHECK(x.locate(248)==4&&x.locate(216)==3);
    r.arm(8000,1,false);
    for(int i=0;i<10000;++i)r.push(8000,7,i,false,{a.data(),1},{b.data(),1},0,1);
    auto y=r.snapshot();CHECK(y.parts.size()==4096&&y.locate(0)<0&&y.timeline(0,10)<0&&y.timeline(7999,8000)==0);
    CHECK(x.samples[2].l==53&&x.parts.size()==5);
    bool invalid=false;
    try{r.arm(384000,120,false);}catch(const Error&){invalid=true;}
    CHECK(invalid&&r.rate()==8000);
    std::cout<<"Audio history, exact offsets, ring wrap, keyboard and discontinuity guards passed\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
