#include "check.hpp"
#include "storage.hpp"
#include "audio/linked.hpp"
#include "audio/arrangement.hpp"
using namespace ml;
namespace {
template<class F>static bool refused(F&& fn){
    try{fn();}catch(const std::exception&){return true;}return false;
}
void near(double actual,double value){CHECK(std::abs(actual-value)<.00001);}
}
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    Project doc;doc.master.fx.clear();doc.rate=48000;
    auto file=temp.dir/"Input.wav";
    vector<Frame> buf(4*doc.rate);
    for(size_t i=0;i<buf.size();++i){float v=.3f*std::sin(float(i*.093));buf[i]={v,-v*.4f};}
    {Writer w(file,{Format::Float32,doc.rate,false});w.write(buf);w.finish();}
    auto audio=Source::read(file,dirs.cache);
    for(int i=0;i<5;++i){
        auto& t=doc.addTrack("Track "+std::to_string(i+1));
        auto a=Clip::audio(audio,1);a.duration=1;a.offset=.2+i*.05;a.reverse=i==2;a.gain=float(-i);
        auto b=Clip::audio(audio,2);b.duration=1;b.offset=1+i*.05;
        t.clips={a,b};auto* lane=t.lane(Target::Volume,0,0,true);lane->set(1,-2);lane->set(2,-4);
    }
    auto& t=doc.tracks;
    auto first=t[0].id,second=t[2].id,third=t[4].id;
    int group=linked::assign(doc,{0,"Drums",{first,second,third}});
    CHECK(group==1&&doc.linkFor(first)->contains(third)&&!doc.linkFor(t[1].id));
    CHECK(!linked::group(doc,second,linked::Scope::Levels));
    CHECK(linked::group(doc,second,linked::Scope::Edges)->index==1);
    auto saved=temp.dir/"Linked.mlab";
    saveProject(doc,saved);auto read=loadProject(saved,dirs,{}).project;
    CHECK(read.editGroups.size()==1&&read.linkFor(third)&&read.linkFor(third)->name=="Drums"&&read.linkFor(third)->takes);
    CHECK(refused([&]{linked::assign(doc,{0,"Invalid",{first,first}});}));
    CHECK(doc.editGroups.size()==1);
    auto e=Edit{.track=second,.clip=t[2].clips[0].id};
    Edit region=e;region.a=1.2;region.b=1.4;
    auto mask=rowsFor(doc,region);
    CHECK(mask.first==0&&mask.last==4&&mask.count()==3&&!mask.contains(1)&&mask.contains(2));
    t[1].frozen=audio;
    auto data=selectedMaterial(doc,region);
    CHECK(data.clips.size()==3&&data.rows==5&&data.lanes.size()==3);
    CHECK(data.anchor==2&&data.anchoredTrack==second);
    auto cut=doc;
    removeMaterial(cut,region,false);
    CHECK(cut.tracks[0].clips.size()==3&&cut.tracks[1].clips.size()==2&&cut.tracks[4].clips.size()==3);
    pasteMaterial(cut,region,data,4,0);
    CHECK(cut.tracks[0].clips.size()==4&&cut.tracks[1].clips.size()==2&&cut.tracks[2].clips.size()==4);
    CHECK(cut.tracks[4].clips.back().start==4);
    auto moved=doc;auto moveSelection=e;
    auto list=beginMove(moved,moveSelection,true);
    CHECK(list.size()==3&&moveSelection.clips.size()==3);
    moveGroup(moved,moveSelection,list,5,1,true);
    CHECK(moved.tracks[1].clips.size()==2&&moved.tracks[4].clips.back().start==6&&moved.tracks[0].clips.back().start==6);
    auto clipped=doc;auto removeSelection=e;
    removeMaterial(clipped,removeSelection,false);
    CHECK(clipped.tracks[0].clips.size()==1&&clipped.tracks[1].clips.size()==2&&clipped.tracks[4].clips.size()==1);
    auto ripple=doc;removeSelection=e;
    removeMaterial(ripple,removeSelection,true);
    near(ripple.tracks[0].clips[0].start,1);near(ripple.tracks[4].clips[0].start,1);
    ripple=doc;removeSelection=e;
    auto layer=Clip::audio(audio,1.3);layer.duration=.18;
    ripple.tracks[4].clips.push_back(layer);ripple.tracks[4].sort();
    removeMaterial(ripple,removeSelection,true);
    near(ripple.tracks[0].clips[0].start,2);near(ripple.tracks[2].clips[0].start,2);
    near(ripple.tracks[4].clips.back().start,2);near(ripple.tracks[4].clips[0].start,1.3);
    CHECK(linked::expand(doc,e,linked::Scope::Levels).clips.empty());
    auto family=linked::family(doc,second,t[2].clips[0]);
    CHECK(family.size()==3);
    linked::adjust(doc,family,linked::Drag::Left,-.35);
    near(t[0].clips[0].start,.8);near(t[2].clips[0].start,.8);near(t[4].clips[0].start,.8);near(t[0].clips[0].offset,0);
    linked::adjust(doc,family,linked::Drag::Left,0.);
    linked::adjust(doc,family,linked::Drag::Slip,1.5);
    near(t[0].clips[0].offset,0);near(t[2].clips[0].offset,.5);near(t[4].clips[0].offset,.2);
    linked::adjust(doc,family,linked::Drag::Slip,0);
    linked::adjust(doc,family,linked::Drag::Gain,3.7);
    near(t[0].clips[0].gain,3.7);near(t[2].clips[0].gain,1.7);near(t[4].clips[0].gain,-.3);
    linked::adjust(doc,family,linked::Drag::BendIn,.5);
    linked::adjust(doc,family,linked::Drag::FadeIn,.2);
    CHECK(t[0].clips[0].fadeIn==.2f&&t[4].clips[0].inShape.bend==.5f&&t[3].clips[0].fadeIn==0);
    auto cross=doc;
    auto& speaker=cross.tracks[0];
    auto o=fade::initial(speaker.clips[0],speaker.clips[1],fade::Mode::Join,doc.rate);
    o.lengthMs=40;
    linked::commitFade(cross,first,speaker.clips[0],speaker.clips[1],o);
    CHECK(fade::paired(cross.tracks[2].clips[0],cross.tracks[2].clips[1],doc.rate)&&cross.tracks[1].clips[0].fadeOut==0);
    auto conflict=doc;
    conflict.tracks[4].clips[0].start+=.005;
    CHECK(refused([&]{linked::expand(conflict,e);}));
    auto old=conflict.tracks[0].clips[0];
    CHECK(refused([&]{linked::commitFade(conflict,first,old,conflict.tracks[0].clips[1],o);}));
    CHECK(conflict.tracks[0].clips[0].fadeOut==0);
    conflict=doc;conflict.tracks[2].frozen=audio;
    auto single=Edit{.track=first,.clip=doc.tracks[0].clips[0].id};
    CHECK(refused([&]{removeMaterial(conflict,single,false);}));
    CHECK(conflict.tracks[0].clips.size()==2&&doc.tracks[4].clips.size()==2);
    conflict.editGroups[0].enabled=false;
    CHECK(!linked::group(conflict,first));
    removeMaterial(conflict,single,false);
    CHECK(conflict.tracks[0].clips.size()==1&&conflict.tracks[4].clips.size()==2);
    std::cout<<"Sparse groups, selection, common bounds, reverse slip, level deltas and anchored fades OK\n";
    linked::storeTake(doc,second,e.clip);
    CHECK(t[0].takes.size()==1&&t[1].takes.empty()&&t[4].takes.size()==1);
    auto test=doc;
    linked::audition(test,first,0,false);
    CHECK(test.tracks.size()==3&&test.tracks[2].clips.size()==1&&!test.tracks[2].clips[0].muted);
    test=doc;test.tracks[4].takes[0].start+=.02;
    CHECK(refused([&]{linked::promote(test,first,0,1.15,1.52,.012);}));
    CHECK(test.tracks[0].clips.size()==2);
    auto id=linked::promote(doc,second,0,1.15,1.52,.012);
    CHECK(id&&t[0].clips.size()==4&&t[1].clips.size()==2&&t[4].clips.size()==4&&t[2].find(id));
    for(auto i:{0,2,4}){
        near(t[i].clips[1].start,1.138);near(t[i].clips[1].end(),1.532);
    }
    t[2].takes[0].src.reset(); // Removing a missing recording needs no audio data.
    linked::discardTake(doc,third,0);
    CHECK(t[0].takes.empty()&&t[4].takes.empty());
    linked::assign(doc,{0,"Second",{second,t[1].id}});
    CHECK(doc.editGroups.size()==2&&doc.linkFor(third)->tracks.size()==2);
    t.erase(t.begin());doc.pruneLinks();
    CHECK(doc.editGroups.size()==1&&!doc.linkFor(third));
    linked::release(doc,doc.editGroups[0].index);
    CHECK(doc.editGroups.empty());
    std::cout<<"Linked take audition, promote, discard, pause and serialization OK\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
