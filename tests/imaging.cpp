#include "check.hpp"
#include "audio/imaging.hpp"
#include <numeric>
using namespace ml;
int main()try{
    for(int rate:{8000,11025,44100,48000,88200,96000,192000,384000}){
        StereoMeter m;m.reset(rate);
        CHECK(m.available()==0&&!m.window(400).valid());
        vector<Frame> data(rate);
        for(int i=0;i<rate;++i){
            float x=.5f*float(std::sin(i*2.*pi*100/rate));
            data[i]={x,x};
        }
        m.push(data);
        CHECK(m.saved()==50&&m.available()==rate/2+1&&m.history(51).count==0);
        auto s=m.window(1000);
        CHECK(s.count==rate&&std::abs(s.mid()-std::sqrt(.125))<1e-5&&s.side()==0&&s.sidePercent()==0);
        CHECK(s.correlation()==1&&s.balance()==0&&s.validPair());
        auto polar=m.polar(400);
        CHECK(polar[StereoMeter::bins/2]>1&&std::accumulate(polar.begin(),polar.end(),0.f)==polar[StereoMeter::bins/2]);
        int n=m.trigger(rate/50,false);
        CHECK(m.sample(n).l<=0&&m.sample(n-1).l>0);
        for(auto& x:data)x.r=-x.l;
        m.push(data);
        s=m.window(1000);
        CHECK(s.mid()==0&&s.correlation()==-1&&s.sidePercent()==100&&s.balance()==0);
        auto longTerm=m.window(2000);CHECK(std::abs(longTerm.correlation())<.00001);
        for(auto& x:data)x.r=0;
        m.push(data);s=m.window(1000);
        CHECK(!s.validPair()&&s.balance()==-1&&s.sidePercent()==50&&s.correlation()==0);
        for(auto& x:data)x={0,x.l};
        m.push(data);s=m.window(1000);
        CHECK(!s.validPair()&&s.balance()==1&&s.sidePercent()==50&&s.peakL==0&&s.peakR>.49f);
        CHECK(!m.sample(-1).r&&!m.sample(-1).l&&!m.sample(rate).r);
        CHECK(StereoMeter::bin({1,0})==30&&StereoMeter::bin({-1,0})==30);
        CHECK(StereoMeter::bin({0,1})==90&&StereoMeter::bin({0,-1})==90);
        for(auto& x:data)x={NAN,INFINITY};
        m.push(data);CHECK(!m.window(400).valid());
    }
    StereoMeter m;m.reset(44100);
    vector<Frame> data(44100*13);
    for(int i=0;i<int(data.size());++i)data[i]={float(i/44100)*.01f,.17f};
    for(size_t i=0;i<data.size();i+=187)m.push({data.data()+i,std::min<size_t>(187,data.size()-i)});
    CHECK(m.saved()==600&&m.window(12000).count==44100*12);
    CHECK(m.history(0).count==882&&m.history(599).peakL==.01f&&m.history(0).peakL==.12f);
    CHECK(m.window(400).count==17640);
    std::cout<<"Polar image, stereo energy, zero trigger and 12 s history passed at eight sample rates.\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
