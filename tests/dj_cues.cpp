#include "check.hpp"
#include "audio/automix.hpp"
#include "control/session.hpp"
using namespace ml;

static DJDeck deck(int samples,int rate,bool intro){
    vector<Frame> buf(samples);
    // Stationary calibration noise with a long dip on the selected edge.
    uint32_t seed=21871;
    for(int i=0;i<samples;++i){
        seed=1664525u*seed+1013904223u;
        auto y=float(int((seed>>12)&65535)-32768)/32768.f;
        bool dim=intro?i<rate*6:i>samples-rate*6;
        float g=(dim?.007f:.23f);
        buf[i]={y*g,-y*g};
    }
    auto d=scanDeck(Clip::audio(Source::fromPCM(std::move(buf),rate,{})));
    d.bpm=120;d.anchor=0;d.confidence=1;d.start=0;d.stop=d.clip.duration;
    return d;
}
int main()try{
    DJDeck::Map tab;
    tab.step=.04;tab.rows={{.25f,.2f,.15f},{.75f,.6f,.2f}};
    CHECK(std::abs(tab.read(.03,.05).full-.5f)<1e-5);
    CHECK(std::abs(tab.read(-1,.05).low-.28f)<1e-5);
    CHECK(tab.read(.1,.2).high==0&&tab.read(2,-1).full==0);
    DJSet set;
    set.decks.push_back(deck(48000*56,48000,false));
    set.decks.push_back(deck(44100*57+333,44100,true));
    set.syncLinks();
    auto& link=set.links[0];link.style=DJStyle::Blend;link.bars=2;link.out=52;link.in=0;
    CHECK(set.decks[0].map&&set.decks[0].map->rows.size()==1400);
    CHECK(set.decks[1].map->rows.back().full>.01);
    auto before=set.links;
    auto opts=suggestCues(set,0);
    CHECK(set.links==before);
    CHECK(opts.scanned>=80&&opts.best.size()==5);
    auto first=opts.best.front();
    std::cout<<"checked "<<opts.scanned<<" current "<<opts.current.score<<" best "<<first.score<<" "<<first.out<<", "<<first.in<<" s @"<<first.cross<<"%\n";
    CHECK(first.score>opts.current.score+12);
    CHECK(first.continuity>opts.current.continuity);
    // The handover itself, not necessarily the complete overlap, must avoid the quiet edges.
    CHECK(first.in+first.cross*.04>=6&&first.out+first.cross*.04<=50.0001);
    CHECK(*std::min_element(first.mix.begin(),first.mix.end())>-5);
    CHECK(!improveCues(set)&&set.links==before);
    CHECK(improveCues(set,false)==1);
    CHECK(set.plan(0).a==first.out&&set.plan(0).b==first.in);
    CHECK(set.plan(0).locked&&set.plan(0).duration==4);
    for(auto& q:opts.best){
        CHECK(std::abs(std::remainder(q.in,2.))<1e-6&&std::abs(std::remainder(q.out,2.))<1e-6);
        CHECK(q.score>=0&&q.score<=first.score);
        for(auto g:q.mix)CHECK(std::isfinite(g));
    }
    auto start=now();
    for(auto speed:{DJSpeed::Ramp,DJSpeed::Smart,DJSpeed::Free}){
        for(int style=0;style<6;++style){
            auto list=set;
            list.decks.push_back(list.decks[0]);list.syncLinks();
            list.decks[1].bpm=137.45f;
            for(auto& pair:list.links){
                pair.out=pair.in=-1;pair.style=DJStyle(style);pair.speed=speed;pair.cross=10;
                pair.bars=8;pair.seconds=14;
            }
            improveCues(list);
            auto a=list.plan(0),b=list.plan(1);
            CHECK(a.b+a.lenB<b.a&&a.b>=0&&b.a+b.lenA<=list.decks[1].clip.duration+.0001);
            if(speed==DJSpeed::Free)CHECK(a.duration==14&&!a.locked);
            if(speed==DJSpeed::Ramp)CHECK(a.locked&&a.bpmB>137);
            for(double u:{0.,.131,.5,.882,1.}){
                float x=djFader(a,false,u),y=djFader(a,true,u);
                CHECK(std::abs(x*x+y*y-1)<.00001);
            }
        }
    }
    std::cout<<"36 cue searches took "<<now()-start<<" s\n";
    DJSet brief;
    brief.decks.push_back(deck(8000,8000,false));brief.decks.push_back(deck(8001,8000,true));
    brief.syncLinks();
    auto tiny=suggestCues(brief,0);CHECK(tiny.best.size()>=3);
    for(auto& q:tiny.best){
        q.assign(brief.links[0]);auto plan=brief.plan(0);
        CHECK(plan.a+plan.lenA<=brief.decks[0].clip.duration+.00001&&plan.b>=0);
    }
    CHECK(brief.decks[0].map->rows.size()<=26);
    using namespace ml::ctl;
    Context env;env.version="test";env.access=Access::Read;
    Project doc;doc.master.fx.clear();doc.rate=48000;
    auto& t=doc.addTrack("Probe");
    t.clips={brief.decks[0].clip,brief.decks[1].clip};
    J details={{"clips",{uid(t.clips[0].id),uid(t.clips[1].id)}},{"speed","free"},{"seconds",.6},{"find",true}};
    J read={{"action","measure"},{"type","transitions"},{"automix",details}};
    auto study=run(doc,env,read);
    CHECK(!study.project&&study.data["measurements"]["decks"].size()==2&&env.folder.empty());
    auto pair=study.data["measurements"]["transitions"][0];
    CHECK(pair["options"].size()>=3&&pair["checked"].get<int>()>=5);
    auto option=pair["options"][1];
    CHECK(option["choice"]==2&&option["score"].get<double>()<=100);
    auto bad=read;
    bad["automix"]["pairs"]=J::array({J{{"choice",1},{"out",.1}}});
    bool denied=false;try{run(doc,env,bad);}catch(const Fault&){denied=true;}CHECK(denied);
    details["op"]="automix";details["pairs"]=J::array({J{{"choice",2}}});
    J edit={{"action","apply"},{"version","test"},{"ops",J::array({details})}};
    denied=false;try{run(doc,env,edit);}catch(const Fault&){denied=true;}CHECK(denied);
    TestArea temp;
    env.access=Access::Files;env.folder=temp.dir;
    auto built=run(doc,env,edit);
    CHECK(built.project&&built.project->tracks.size()==3&&doc.tracks.size()==1);
    auto planned=built.data["changes"][0]["transitions"][0];
    CHECK(planned["selected"]==2&&std::abs(planned["cross"].get<float>()-option["cross"].get<float>())<.001);
    CHECK(planned["out"]==option["out"]&&planned["in"]==option["in"]);
    CHECK(built.project->tracks[0].clips[0].muted&&!t.clips[0].muted);
    edit["ops"][0]["pairs"]=J::array({J{{"out",.14},{"in",.12},{"cross",70},{"style","cut"}}});
    auto manual=run(doc,env,edit).data["changes"][0]["transitions"][0];
    CHECK(manual["selected"]==0&&manual["out"]==.14&&manual["in"]==.12&&manual["style"]=="cut");
    std::cout<<"Read-only transitions, rank selection, manual trim and access checks OK\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
