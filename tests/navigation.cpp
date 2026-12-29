#include "ui/navigation.hpp"
#include <iostream>

int main(){
    using namespace ml::ui;
    ArrangementView a{100,10,3,111};
    auto eq=[](double a,double b){return std::isfinite(a)&&std::abs(a-b)<1.e-7;};
    ArrangementNavigator n;
    n.old=a;n.extent=280;n.from=103;
    auto b=n.move(125,-75);
    if(!eq(b.start,123.5)||!eq(b.length,5))return 1;
    n.part=ArrangementNavigator::Part::Start;
    b=n.move(240,0);
    if(!eq(b.start,109.995)||!eq(b.length,.005))return 2;
    n.part=ArrangementNavigator::Part::End;
    b=n.move(500,0);
    if(!eq(b.start,100)||!eq(b.length,180))return 3;
    n.part=ArrangementNavigator::Part::Region;
    b=n.move(66,0);
    if(!eq(b.start,66)||!eq(b.length,37))return 4;
    n.part=ArrangementNavigator::Part::Pan;
    for(double width:{.005,.008,2.,90.,130.,280.})for(double t:{0.,39.,280.})
    for(double delta:{-20000.,0.,120.,20000.}){
        n.old.window(t,width,280);n.from=t;
        b=n.move(280-t,delta);
        if(!std::isfinite(b.start+b.length)||b.start<0||b.length<.005||b.start+b.length>280.0000001)return 5;
    }
    n.history.save(a,1);n.history.save(b,1.1);n.history.save(a,1.3);
    if(n.history.back.size()!=1||!n.history.step(b,false).same(a)||!n.history.step(a,true).same(b))return 6;
    for(int i=0;i<80;i++){a.start=i;n.history.save(a);}
    if(n.history.back.size()!=32||n.history.back.front().start!=48)return 7;
    b=n.history.step(a,false);
    if(b.start!=78||n.history.next.size()!=1)return 8;
    n.history.save(b);
    if(!n.history.next.empty())return 9;
    LoopGesture g{LoopGesture::Part::Move,3.,5.,4.};
    if(g.range(-2)!=std::pair{0.,2.}||g.range(12)!=std::pair{12.,14.})return 10;
    g.part=LoopGesture::Part::Start;
    if(!eq(g.range(44).first,4.998))return 11;
    g.part=LoopGesture::Part::End;
    if(!eq(g.range(0).second,3.002))return 12;
    g.part=LoopGesture::Part::Create;
    if(g.range(1)!=std::pair{1.,4.})return 13;
    std::cout<<"Arrangement zoom, bookmarks, history and loop range OK\n";
}
