#include "check.hpp"
#include "automation_take.hpp"
#include "audio/graph.hpp"
#include "storage.hpp"
using namespace ml;
int main()try{
    for(bool hold:{false,true})for(float bend:{-.93f,-.5f,0.f,.85f}){
        Lane source;source.points={{0,-6,bend,hold},{2,-18,-bend},{3,6,bend},{6,-8,bend,hold},{12,0}};
        source.midiCC=16;source.pluginId=19;
        auto initial=source;
        AutomationTake pen;
        pen.start(source,-10,0,20,.16,.001f);
        CHECK(!pen.write(-1,1)&&!pen.write(2,INFINITY));
        CHECK(pen.write(.5,-9)&&pen.write(.5,0)&&pen.write(1,-12)&&!pen.write(.4,2));
        CHECK(pen.render(source,2));
        CHECK(pen.owns(source));
        CHECK(std::abs(source.at(.75,0)+6)<.00001);
        CHECK(std::abs(source.at(1.5,0)+12)<.00001);
        CHECK(source.midiCC==16&&source.pluginId==19&&source.enabled);
        CHECK(pen.write(3,-12)&&pen.write(3.2,-4)&&pen.render(source,3.8,true));
        CHECK(std::abs(source.at(3.1,0)+8)<.00001&&std::abs(source.at(3.8,0)+4)<.00001);
        for(int i=0;i<12001;++i){
            double t=i*.001;if(t>.492&&t<3.96)continue;
            CHECK(std::abs(source.at(t,0)-initial.at(t,0))<.00005);
        }
        auto isolated=source;
        source.set(4.5,-8);
        CHECK(pen.owns(isolated)&&!pen.owns(source)&&!pen.render(source,5,true));
        CHECK(std::abs(source.at(4.5,0)+8)<.000001);
    }
    {
        Lane l;l.enabled=false;
        AutomationTake pen;
        pen.start(l,-6,2,4,0,.005f);
        CHECK(!pen.write(1.99,1)&&!pen.write(4.1,-1));
        for(int i=0;i<=200;++i)CHECK(pen.write(2.+i*.01,float(i)*.1f));
        CHECK(pen.render(l,10,true)&&l.enabled);
        CHECK(l.points.size()<7&&l.at(1.999,0)==-6&&l.at(4.001,0)==-6);
        CHECK(std::abs(l.at(3.,0)-10)<.005);
        for(size_t i=1;i<l.points.size();++i)CHECK(l.points[i-1].t<l.points[i].t);
    }
    TestArea temp;
    Paths dirs{temp.dir,temp.dir,{},temp.dir};
    Project p;p.master.fx.clear();p.rate=48000;
    auto& t=p.addTrack("Fader");
    t.clips.push_back(Clip::audio(Source::fromPCM(vector<Frame>(p.rate*2,{.25f,.25f}),p.rate)));
    auto* l=t.lane(Target::Volume,0,0,true);
    AutomationTake pen;
    pen.start(*l,0,0,2,.15,0);
    CHECK(pen.write(.5,-20)&&pen.render(*l,.65));
    auto snapshot=p;
    CHECK(pen.render(*l,1.35,true));
    CHECK(snapshot.tracks[0].lanes.front().at(1,0)==0&&l->at(1,0)==-20);
    MixGraph g(p,{},true);AudioBlock audio;
    for(int i=0;i<180;++i){
        g.render(i*512,512,audio);
        if(i==80)CHECK(std::abs(audio.master[0].l-.025f)<.00001f);
        if(i==160)CHECK(std::abs(audio.master[0].l-.25f)<.00001f);
    }
    collectProject(p,temp.dir/"Fader.mlab");
    auto read=loadProject(temp.dir/"Fader.mlab",dirs,{}).project;
    CHECK(read.tracks[0].lanes[0].at(1,0)==-20);
    std::cout<<"Curved and stepped guards, punch, live preview isolation, latch tail, history conflict and mix playback passed\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
