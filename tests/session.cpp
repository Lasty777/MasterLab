#include "check.hpp"
#include "storage.hpp"
#include "audio/session.hpp"
using namespace ml;
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    Project p;
    auto& t=p.addTrack("Sequence");
    p.master.fx.clear();
    for(int i=0;i<3;++i){
        vector<Frame> values(2400,Frame{float(i+1)*.025f,0});
        auto file=temp.dir/path(fmt("s%d.wav",i));
        Writer w(file,{Format::Float32,48000,false});w.write(values);w.finish();
        auto c=Clip::audio(Source::read(file,dirs.cache));
        c.sessionOnly=true;c.scene=i*2;
        t.clips.emplace_back(c);
    }
    t.clips[0].follow={FollowKind::Next,2};
    t.clips[1].follow={FollowKind::Last};
    t.clips[2].follow={FollowKind::Stop};
    const Id track=t.id;
    SessionPlan plan;Monitor m;vector<Launch> log;
    CHECK(plan.start(p,0,track,false,0,0,m.session,&log)==1);
    CHECK(!plan.advance(p,0,.099,m.session,&log));
    CHECK(plan.advance(p,0,.21,m.session,&log));
    CHECK(log.size()==4&&log[1].clip==t.clips[1].id&&log[3].stop);
    CHECK(plan.empty()&&std::abs(log[0].until-.1)<1e-8);
    MixGraph graph(p,m,true);AudioBlock block;
    for(int i=0;i<12000;i+=173){
        graph.render(i,173,block);
        for(int j=0;j<173;++j){
            int pos=i+j;
            float expected=pos<4800?.025f:pos<7200?.05f:pos<9600?.075f:0;
            CHECK(std::abs(block.master[j].l-expected)<1e-6);
        }
    }
    for(auto& c:t.clips)c.follow={};
    p.scenes[0].name="Сцена";p.scenes[0].color=3;p.scenes[0].follow={FollowKind::Jump,1,4,100,.25};
    p.scenes[4].follow={FollowKind::Previous,1,0,100,.125};
    m.session.clear();log.clear();
    plan.start(p,0,0,false,0,0,m.session,&log);
    CHECK(plan.advance(p,0,.2,m.session,&log));
    CHECK(log.size()==3&&log[1].clip==t.clips[2].id&&log[2].clip==t.clips[1].id);
    CHECK(log[1].start==.125&&log[2].start==.1875);
    plan.start(p,4,track,true,.11,0,m.session,&log);
    CHECK(log.size()==2&&log.back().stop&&log[0].until==.11);
    p.scenes[3].stopEmpty=false;
    CHECK(!plan.start(p,3,0,false,.21,0,m.session,&log));
    t.clips[1].follow={FollowKind::Other,4,0,55};
    const auto dest=temp.dir/"scenes.mlab";saveProject(p,dest);
    auto loaded=loadProject(dest,dirs,Preferences{});
    CHECK(loaded.warnings.empty()&&loaded.project.scenes[0].name=="Сцена");
    CHECK(loaded.project.scenes[0].follow.target==4&&!loaded.project.scenes[3].stopEmpty);
    CHECK(loaded.project.tracks[0].sceneAt(2)->follow.chance==55);
    std::cout<<"Timed clip and scene follow actions, interruption and restore OK\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
