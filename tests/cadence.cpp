#include "check.hpp"
#include "ui/cadence.hpp"
#include <iostream>
using namespace ml::ui;
int main()try{
    for(int hz:{6,20,24,30,45,50,60,75,90,120,144,165,180,240}){
        Cadence schedule;
        double time=3;
        for(int i=0;i<2000;++i){
            auto done=time+(i%3+1)*.0007;
            schedule.sample(time,done);
            auto t=schedule.next(time,done,hz);
            time=done+std::ceil((t-done)*1000)/1000;
        }
        CHECK(std::abs(time-3.-2000./hz)<=.00101);
        auto s=schedule.latest();
        CHECK(std::abs(s.fps-hz)<.05*hz&&std::abs(s.median-1.4)<.02&&std::abs(s.p95-2.1)<.02);
        CHECK(schedule.next(time,time+.52,hz)==time+.52);
        CHECK(schedule.next(time+.52,time+.521,hz)>=time+.52+1./hz-.00001);
    }
    Cadence clock;
    CHECK(clock.budget(1,90,false,true,true,.2f,0)==90);
    CHECK(clock.budget(1.1,90,false,true,true,.9f,0)==90);
    CHECK(clock.budget(1.5,90,false,true,true,.91f,0)==30&&clock.protectedAudio);
    CHECK(clock.budget(3,90,false,true,true,.3f,0)==30);
    CHECK(clock.budget(5.5,90,false,true,true,.3f,0)==90);
    CHECK(clock.budget(6,90,false,true,true,.3f,1)==30);
    CHECK(clock.budget(6.1,90,false,false,true,.3f,1)==90&&!clock.protectedAudio);
    CHECK(clock.budget(7,240,true,true,false,0,0)==30);
    for(int i=0;i<120;++i)clock.sample(8+i*.031,8+i*.031+.018);
    CHECK(clock.budget(12,60,false,true,true,0,0)==30&&clock.limited);
    for(int i=0;i<120;++i)clock.sample(12+i*.031,12+i*.031+.002);
    CHECK(clock.budget(16,60,false,true,true,0,0)==60&&!clock.limited);
    std::cout<<"Cadence, bounded startup drift, missed frames, adaptive graphics and underrun response OK\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
