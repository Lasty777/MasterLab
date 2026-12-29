#include "check.hpp"
#include "audio/arrangement.hpp"
#include "storage.hpp"
using namespace ml;
constexpr int sr=48000;
static Project fixture(){
    Project p;p.rate=sr;p.bpm=120;p.master.fx.clear();
    vector<Frame> buf(4*sr);
    for(int i=0;i<int(buf.size());++i)buf[i]={float(.25*std::sin(.057*i)),float(.14*std::cos(.12*i))};
    auto src=Source::fromPCM(std::move(buf),sr);
    for(int i=0;i<4;++i){
        auto& t=p.addTrack(std::to_string(i));
        auto first=Clip::audio(src,0);first.fadeIn=1.5;first.fadeOut=.25;
        auto second=Clip::audio(src,3.8);second.gain=-7;second.reverse=true;
        first.scene=0;second.scene=1;
        t.clips={first,second};
        auto* l=t.lane(Target::Volume,0,0,true);
        l->set(0,-12);l->set(2,0);l->set(8,-6);
    }
    p.markers={{1.5,"A"},{2.5,"B"},{6,"C"}};
    p.loop=true;p.loopStart=2;p.loopEnd=4;
    auto* l=p.master.lane(Target::Volume,0,0,true);
    l->set(0,-6);l->set(2,0);l->set(8,-12);
    return p;
}
static void checkTimeline(){
    auto p=fixture();
    auto& t=p.tracks[0];
    auto original=t.clips[0].id;
    t.takes.push_back(Clip::pattern(3,3,120));
    auto scene=Clip::pattern(1,3,120);scene.sessionOnly=true;scene.scene=2;t.clips.push_back(scene);t.sort();
    Edit e;e.track=p.tracks[2].id;e.through=p.tracks[1].id;e.a=1;e.b=3;
    auto material=selectedMaterial(p,e);
    CHECK(material.first==1&&material.rows==2&&material.length==2&&material.clips.size()==2);
    CHECK(material.lanes.size()==2&&material.clips[0].clip.start==0&&material.clips[1].clip.offset==1);
    editTime(p,e,TimeEdit::Repeat);
    CHECK(e.allRows&&e.a==3&&e.b==5&&p.markers.size()==5);
    CHECK(t.takes[0].start==5&&t.sceneAt(2)->id==scene.id&&t.sceneAt(2)->start==1&&t.find(original));
    CHECK(p.markers[2].time==3.5&&p.markers[4].time==8&&p.loopEnd==6);
    CHECK(t.end()==9.8&&t.lanes[0].at(4,0)==0&&p.master.lanes[0].at(4,-9)==0);
    editTime(p,e,TimeEdit::Erase);
    CHECK(t.end()==7.8&&t.takes[0].start==3&&p.loopEnd==4&&p.markers.size()==3);
    CHECK(t.lanes[0].at(5,0)==-3&&p.master.lanes[0].at(5,0)==-6);
    p.tracks[2].frozen=p.tracks[2].clips[0].src;
    e.a=.5;e.b=1.5;
    bool caught=false;
    try{editTime(p,e,TimeEdit::Insert);}catch(const Error&){caught=true;}
    CHECK(caught&&t.end()==7.8&&p.markers[0].time==1.5);
    p.tracks[2].frozen.reset();
    editTime(p,e,TimeEdit::Paste,&material);
    CHECK(p.tracks[2].end()==9.8&&p.tracks[3].end()==9.8);
    CHECK(e.a==3&&e.b==5);
    std::cout<<"Selection spans, transport loop, takes, markers and master automation OK\n";
}
static void checkMoving(){
    auto p=fixture();Edit e;
    e.track=p.tracks[1].id;e.clip=p.tracks[1].clips[0].id;
    auto one=p.tracks[0].clips[0].id;
    e.clips={e.clip,one};auto old=e.clip;
    auto orig=beginMove(p,e,true);
    CHECK(orig.size()==2&&e.multi()&&old!=e.clip&&!e.selected(one));
    moveGroup(p,e,orig,2.,1,true);
    CHECK(p.tracks[1].clips.size()==3&&p.tracks[2].clips.size()==3&&p.tracks[0].clips.size()==2);
    CHECK(e.track==p.tracks[2].id&&p.tracks[2].find(e.clip)->start==2);
    auto copied=selectedMaterial(p,e);
    CHECK(copied.rows==2&&copied.first==1&&copied.origin==2.);
    removeMaterial(p,e,false);
    CHECK(p.tracks[1].clips.size()==2&&p.tracks[2].clips.size()==2);
    pasteMaterial(p,e,copied,8,2);
    CHECK(e.multi()&&e.cursor==12&&p.tracks[2].end()==12&&p.tracks[3].end()==12);
    removeMaterial(p,e,true);
    CHECK(p.tracks[2].end()==7.8&&p.tracks[3].end()==7.8);
    std::cout<<"Constrained group move, duplicate, delete, copy and paste OK\n";
}
static void checkConsolidation(){
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    auto p=fixture();Edit e;
    p.tracks[0].fx={Fx::Saturate,Fx::Tilt};
    auto midi=Clip::pattern(1,10,120);midi.notes.push_back({1,.25,60,90});
    setController(midi.controllers,1,1.25,43);p.tracks[1].clips={midi};
    e.track=p.tracks[0].id;e.through=p.tracks[1].id;e.a=.5;e.b=5;
    Project clean;
    clean.master.fx.clear();clean.rate=p.rate;clean.addTrack("in").clips=p.tracks[0].clips;
    MixGraph before(clean,{},true);AudioBlock block;
    auto old=p.tracks[0].clips.size();
    bool interrupted=false;
    try{consolidate(p,e,dirs,[](float f){if(f>.1)throw Cancelled();});}catch(const Cancelled&){interrupted=true;}
    CHECK(interrupted&&e.a==.5&&p.tracks[0].clips.size()==old);
    consolidate(p,e,dirs);
    CHECK(e.multi()&&p.tracks[0].fx.size()==2&&p.tracks[0].lanes[0].points.size()==3);
    auto* result=p.tracks[0].find(e.clip);
    CHECK(result&&result->start==.5&&result->src&&result->src->count==frames(4.5,sr));
    float diff=0;
    for(int at=0;at<result->src->count;){
        int n=int(std::min<int64_t>(result->src->count-at,249));
        before.render(sr/2+at,n,block);
        for(int i=0;i<n;++i)diff=std::max(diff,((*result->src)[at+i]-block.master[i]).peak());
        at+=n;
    }
    auto& merged=p.tracks[1].clips[0];
    CHECK(merged.midi&&merged.notes.size()==1&&merged.notes[0].beat==2&&merged.controllers[1][0].beat==2.25);
    std::cout<<"Consolidation including a partial fade, gain, reverse and overlap error "<<diff<<"\n";
    CHECK(diff<.000001f);
}
int main()try{
    checkTimeline();checkMoving();checkConsolidation();return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
