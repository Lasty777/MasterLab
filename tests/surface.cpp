#include "check.hpp"
#include "storage.hpp"
using namespace ml;
using namespace ml::surface;
int main()try{
    Project p;
    for(int i=0;i<18;++i)p.addTrack(std::to_string(i+1));
    Mapping m;
    m.source={Kind::CC,17,1};
    CHECK(m.resolve(p,0,1)==p.tracks[8].id);
    m.index=2;CHECK(!m.resolve(p,0,2));m.index=0;
    m.place=Place::Selected;CHECK(!m.resolve(p,0,1));
    CHECK(m.resolve(p,p.tracks[1].id,2)==p.tracks[1].id);
    m.place=Place::Bank;
    Tracker fader;
    CHECK(fader.feed(m,11,0,.4f).waiting);
    CHECK(fader.feed(m,11,50,.4f).waiting);
    auto step=fader.feed(m,11,63,.4f);
    CHECK(step.trigger&&std::abs(step.value-63.f/127)<.00001f);
    CHECK(fader.feed(m,11,67,step.value).trigger);
    CHECK(fader.feed(m,11,70,.85f).waiting); // lost pickup after a mouse move
    CHECK(fader.feed(m,44,124,.65f).waiting); // new track
    CHECK(fader.feed(m,44,0,.65f).trigger);
    m.mode=Mode::Direct;m.low=.75f;m.high=.25f;
    CHECK(fader.feed(m,11,127,1).value==.25f&&fader.feed(m,11,0,0).value==.75f);
    m.low=0;m.high=1;m.steps=100;
    for(auto [mode,up,down]:{std::array<int,3>{2,1,127},{3,65,63},{4,1,65}}){
        m.mode=Mode(mode);
        CHECK(std::abs(fader.feed(m,17,up,.5f).value-.51f)<.000001f);
        CHECK(std::abs(fader.feed(m,17,down,.5f).value-.49f)<.000001f);
        CHECK(!fader.feed(m,17,down,0).trigger);
        CHECK(!fader.feed(m,17,up,1).trigger);
    }
    Profile profile;
    CHECK(profile.fill(m,8));CHECK(profile.items.size()==8);
    CHECK(!profile.set(m));CHECK(profile.find({Kind::CC,19,1})==2);
    m.source.number=16;
    CHECK(!profile.fill(m,8)&&profile.items.size()==8&&profile.find(m.source)==-1);
    m.source.number=119;CHECK(!profile.fill(m,2)&&profile.items.size()==8);
    m.command=Command::Stop;
    Tracker button;
    CHECK(button.feed(m,3,121,0).trigger);
    CHECK(!button.feed(m,3,111,0).trigger);
    CHECK(!button.feed(m,3,12,0).trigger);
    CHECK(button.feed(m,3,64,0).trigger);
    m.source={Kind::Key,20,0};CHECK(!m.valid()); // K reserved
    m.source.number=22;CHECK(profile.set(m));
    CHECK(!profile.set(m,2));CHECK(profile.set(m,8));
    m.source={Kind::Note,37,8};m.command=Command::Scene;CHECK(profile.fill(m,8));
    CHECK(profile.items.back().argument==7);
    m.command=Command::Send;CHECK(!m.valid());m.source={Kind::CC,47,3};
    m.place=Place::Master;CHECK(!m.valid());m.place=Place::Group;
    CHECK(profile.set(m));
    m.source.channel=0;CHECK(!m.valid());
    TestArea temp;
    Paths dirs{temp.dir,temp.dir,{},temp.dir};
    Preferences prefs;profile.enabled=true;prefs.controls=profile;prefs.audio.threads=3;
    prefs.fps=165;prefs.software=true;prefs.adaptive=false;
    prefs.save(dirs);Preferences copy;copy.read(dirs);
    CHECK(copy.fps==165&&copy.software&&!copy.adaptive);
    CHECK(copy.controls.items==profile.items&&copy.controls.enabled&&copy.audio.threads==3);
    saveText(temp.dir/"settings.json",R"({"surface":{"enabled":true,"links":[{},null,{"command":99999,"source":0,"number":1,"channel":1}]}})");
    copy.read(dirs);CHECK(copy.fps==60&&copy.adaptive&&!copy.software);CHECK(copy.controls.items.empty()&&!copy.controls.enabled);
    std::cout<<"Pickup, encoder formats, rising edges, channel banks, collision and preference checks passed\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
