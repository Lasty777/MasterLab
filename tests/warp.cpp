#include "check.hpp"
#include "storage.hpp"
#include "audio/editing.hpp"
using namespace ml;
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    const int rate=48000;
    vector<Frame> tone(rate*3);
    for(int i=0;i<int(tone.size());++i){
        double t=double(i)/rate;
        float x=float(std::sin(t*400*2*pi)*(.06+.55*std::exp(-std::pow((t-1)*32,2))));
        tone[i]={x,x*.7f};
    }
    auto file=temp.dir/path("Импульс.wav");
    Writer w(file,{Format::Float32,rate,false});w.write(tone);w.finish();
    auto source=Source::read(file,dirs.cache);
    auto c=Clip::audio(source,1.5);
    auto m=makeWarp(c,120);
    CHECK(m.beats==6&&m.duration==3&&m.valid());
    CHECK(m.insert(1)==0&&m.insert(2)==1&&m.insert(1.002)==0);
    m.move(0,2.7);m.move(1,4.1);
    for(int i=0;i<=300;++i){
        double sec=i*.01;
        CHECK(std::abs(m.sourceAtBeat(m.beatAtSource(sec))-sec)<.00001);
    }
    auto warped=applyWarp(c,m,120,dirs,temp.dir);
    CHECK(warped.src->count==3*rate&&warped.warp->markers.size()==2);
    auto verify=[&](const Clip& clip,double expected){
        int count=0;double sum=0,weight=0;
        for(int i=1;i<clip.src->count;++i){
            auto a=(*clip.src)[i].l;
            if(i>rate*.2&&i<=rate*.8&&a>=0&&(*clip.src)[i-1].l<0)++count;
            double power=std::max(0.,double(a*a)-.01);
            weight+=power;sum+=power*i/rate;
        }
        std::cout<<"Warped anchor "<<sum/weight<<", expected "<<expected<<", tone "<<count/.6<<" Hz\n";
        CHECK(std::abs(count/.6-400)<4&&weight>.1&&std::abs(sum/weight-expected)<.045);
    };
    verify(warped,1.35);
    auto left=warped.section(1.5,2.85,120);
    auto right=warped.section(2.85,4.5,120);
    auto a=makeWarp(left,120),b=makeWarp(right,120);
    CHECK(std::abs(a.duration-1)<.00001&&std::abs(b.offset-1)<.00001&&b.markers.size()==1);
    right.reverse=true;
    auto reverse=makeWarp(right,120);
    CHECK(reverse.reverse&&std::abs(reverse.markers[0].beat-1.9)<.00001&&std::abs(reverse.markers[0].source-1)<.00001);
    Project p;
    p.addTrack("Linked").clips={warped};c.id=newId();p.addTrack("Unlinked").clips={c};
    p.addTrack("MIDI").clips.push_back(Clip::pattern(3,8,120));
    CHECK(hasTempoAudio(p));
    retimeAudio(p,90,dirs,temp.dir);
    auto& linked=p.tracks[0].clips[0];
    CHECK(p.bpm==90&&linked.start==2&&std::abs(linked.duration-4)<1e-5);
    CHECK(linked.warp->src==source&&p.tracks[1].clips[0].start==1.5&&p.tracks[2].clips[0].start==4);
    verify(linked,1.8);
    auto project=temp.dir/"collected"/"tempo.mlab";
    collectProject(p,project);
    auto result=loadProject(project,dirs,Preferences{});
    CHECK(result.warnings.empty());
    auto& fresh=result.project.tracks[0].clips[0];
    auto map=makeWarp(fresh,90);
    CHECK(map.valid()&&map.src&&map.file.parent_path()==project.parent_path()/"Media");
    CHECK(map.markers.size()==2&&std::abs(map.beats-6)<.00001);
    auto restored=originalAudio(fresh,map);
    CHECK(!restored.warp&&restored.src->count==source->count);
    quantizeWarp(map,{.52,1.01,1.55,2.01},1,1);
    CHECK(map.valid()&&map.markers.size()==4&&map.markers[0].beat==1);
    bool interrupted=false;
    try{retimeAudio(p,110,dirs,temp.dir,[](float v){if(v>.2f)throw Cancelled();});}
    catch(const Cancelled&){interrupted=true;}
    CHECK(interrupted&&p.bpm==90&&linked.duration==4);
    std::cout<<"Warp, clip edits, tempo sync, collect and cancel OK\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
