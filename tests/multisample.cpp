#include "check.hpp"
#include "storage.hpp"
#include "audio/multisample.hpp"
#include "audio/sampler.hpp"
#include "control/session.hpp"
using namespace ml;
using namespace ml::multisample;
namespace {
constexpr int rate=48000;
void wave(Path file,Frame a){
    Writer w(file,{Format::Float32,rate,false});
    vector<Frame> values(1024);
    for(int i=0;i<1024;++i)values[i]=a*(float(i+1)/1024.f);
    w.write(values);w.finish();
}
vector<Frame> play(const Track& t,MidiBuffer in,int block=401,int size=4096){
    vector<Frame> out(size);
    Sampler synth(rate);
    for(int i=0;i<size;i+=block){
        int n=std::min(block,size-i);
        MidiBuffer notes;
        for(int j=0;j<in.count;++j){
            auto e=in.events[j];
            if(e.sample>=i&&e.sample<i+n)notes.add(e.sample-i,e.status,e.key,e.value,e.flags);
        }
        synth.render(t,out.data()+i,n,notes);
    }
    return out;
}
bool same(const vector<Frame>& a,const vector<Frame>& b){
    if(a.size()!=b.size())return false;
    for(size_t i=0;i<a.size();++i)if((a[i]-b[i]).peak()>1.e-6)return false;
    return true;
}
}
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    CHECK(pitch("C-1")==0&&pitch("g9")==127&&pitch("c4")==60&&pitch("C#3")==49&&pitch("db3")==49);
    CHECK(guessRoot("Large Bank - Db4 vel95 rr03")==61&&guessRoot("SFX D#-1 end")==3&&guessRoot("Клавиши key077 v055")==77);
    CHECK(guessRoot("Voice01 A9")==-1&&pitch("H0")==-1&&pitch("213")==-1);
    auto root=temp.dir/path("Клавиши");
    auto folder=root/"Media";fs::create_directories(folder);
    auto a=folder/"Part C4 v60 rr2.wav",b=folder/"Part C4 v60 rr1.wav",c=folder/"Part C4 v90.wav",d=folder/"Part D5.wav";
    wave(a,{0,1});wave(b,{1,0});wave(c,{.4f,0});wave(d,{0,.2f});
    auto bank=multisample::import({a,b,c,d},Layout::Auto,60,dirs);
    CHECK(bank.layers.size()==4&&bank.layers[0].sequence==2&&bank.layers[1].step==1);
    CHECK(bank.layers[0].vel.hi==63&&bank.layers[2].vel.lo==64&&bank.layers[3].keys.lo==68);
    CHECK(bank.layers[3].zone.root==74&&bank.layers[3].keys.hi==127);
    spread(bank.layers,6);
    for(int i=64;i<71;++i){
        auto x=bank.layers[0].keys.weight(i),y=bank.layers[3].keys.weight(i);
        CHECK(std::abs(x*x+y*y-1)<.00001);
    }
    auto test=bank.layers;
    arrange(test,Layout::Alternate);
    CHECK(test[3].step==4&&test[0].sequence==4);
    arrange(test,Layout::Chromatic,36);
    CHECK(test[2].keys.lo==38&&test[2].keys.hi==38&&test[2].zone.root==38);
    spread(test,12,true);
    for(int v=1;v<=127;++v){
        float power=0;
        for(auto& row:test){float w=row.vel.weight(v);power+=w*w;}
        CHECK(std::abs(power-1)<.0001);
    }
    Project p;p.master.fx.clear();p.rate=rate;
    auto& t=p.addTrack("Zones");t.activate(Instrument::Multi);t.layers=bank.layers;
    MidiBuffer notes;
    notes.add(0,144,60,63);notes.add(1024,144,60,64);notes.add(2048,144,60,63);notes.add(3072,144,60,63);
    auto out=play(t,notes);
    CHECK(out[1023].l>.34&&out[1023].r==0&&out[2047].l>.14&&out[2047].r==0);
    CHECK(out[3071].l==0&&out[3071].r>.34&&out[4095].l>.34&&out[4095].r==0);
    CHECK(same(out,play(t,notes,13)));
    auto file=root/path("Тест.sfz");
    saveText(root/"set.inc",R"(<group> key=C4 lovel=1 hivel=95 seq_length=2
<region> seq_position=1 sample=Part C4 v60 rr1.wav offset=5 end=10
<region> seq_position=2 sample=Part C4 v60 rr2.wav end=5
<group> key=C4 lovel=96
<region> sample=Part C4 v90.wav pan=-100 volume=-3 ampeg_attack=.001
<group> key=D5
<region> sample="Part D5.wav" trigger=release
)");
    saveText(file,R"(// UTF-8 test
#define $gain 0
<control> default_path=Media\
<global> /* comment */ amp_veltrack=$gain ampeg_release=.02
#include "set.inc"
<group> lokey=C5 hikey=C6 pitch_keycenter=D5
<region> sample=Part D5.wav loop_mode=loop_sustain loop_start=1 loop_end=8 xfin_lokey=C5 xfin_hikey=C#5
<region> sample=Part D5.wav sw_last=44
)");
    auto sfz=loadSfz(file,dirs);
    CHECK(sfz.layers.size()==6&&sfz.messages.size()==1&&sfz.layers.back().muted);
    CHECK(sfz.layers[4].zone.loopEnd==9./1024&&sfz.layers[4].src==sfz.layers[3].src&&sfz.layers[4].keys.fadeIn==1);
    CHECK(sfz.layers[1].zone.release==20&&sfz.layers[1].zone.velocity==0);
    CHECK(sfz.layers[2].zone.gain==-3&&sfz.layers[2].zone.attack==1&&sfz.layers[3].releaseKey);
    auto old=p;
    t.layers=sfz.layers;
    CHECK(old.tracks[0].layers.size()==4);
    t.layers.edit()[4].muted=true;
    MidiBuffer key;key.add(0,144,60,60);key.add(12,144,60,80);key.add(36,144,74,125);
    key.add(144,176,64,127);key.add(160,128,74,0);key.add(281,176,64,0);
    out=play(t,key);
    CHECK(out[0].l==6.f/1024&&out[5].l==11.f/1024&&out[6].peak()==0&&out[12].r==1.f/1024);
    CHECK(out[227].peak()==0&&out[280].peak()==0&&out[281].r>0&&out[1200].r>.15);
    auto copy=t;
    copy.layers.edit()[4].muted=false;
    CHECK(t.layers[4].muted);
    copy.layers.edit()[3].muted=true;
    key={};key.add(0,144,74,127);key.add(25,128,74,0);
    auto loop=play(copy,key);
    CHECK(loop[8].r==loop[16].r&&loop[16].r==loop[24].r&&loop[98].r>loop[24].r);
    auto dest=temp.dir/"collected"/"Layers.mlab";
    auto clip=Clip::pattern(0,4,120);clip.notes.push_back({0,.25,60,127});t.clips.push_back(clip);
    collectProject(p,dest);
    auto loaded=loadProject(dest,dirs,{});
    CHECK(loaded.warnings.empty()&&loaded.project.tracks[0].instrument==Instrument::Multi);
    auto& t2=loaded.project.tracks[0];
    CHECK(t2.layers.size()==6&&t2.layers[0].zone==t.layers[0].zone&&t2.layers[4].muted&&t2.layers[3].releaseKey);
    CHECK(t2.layers[3].src==t2.layers[5].src&&t2.layers[3].file.parent_path()==dest.parent_path()/"Media");
    CHECK(same(play(t,key),play(t2,key)));
    auto result=analyze(loaded.project,dirs,{0,.4});
    CHECK(result.wet.truePeak>-50);
    {
        using namespace ctl;
        Context env;env.version="live";env.paths=dirs;env.folder=fs::canonical(root);env.access=Access::Files;
        J ops=J::array({{{"op","track.add"},{"as","$layer"},{"instrument","multi"}},
            {{"op","layer.import"},{"track","$layer"},{"file",utf8(file.filename())}},
            {{"op","layer.set"},{"track","$layer"},{"index",1},{"root",62},{"lo",10},{"hi",80},{"fade_key_out",8},
                {"tracking",67},{"on_release",true},{"group",27},{"off_by",28}},
            {{"op","layer.add"},{"track","$layer"},{"copy",0},{"name","Variant"}},
            {{"op","layer.remove"},{"track","$layer"},{"index",3}}});
        auto runOps=[&](J input){return run(Project{},env,{{"action","apply"},{"ops",input},{"version",env.version}});};
        auto refuses=[&](J input){try{runOps(input);}catch(const Fault&){return true;}return false;};
        auto result=runOps(ops);
        auto& next=*result.project;
        auto& layers=next.tracks.front().layers;
        CHECK(layers.size()==6&&layers.back().name=="Variant"&&layers[1].keys.fadeOut==8&&layers[1].zone.root==62);
        CHECK(layers[1].tracking==67&&layers[1].group==27&&layers[1].offBy==28);
        J inspect={{"action","inspect"},{"view","layers"},{"bus",uid(next.tracks[0].id)},{"offset",1},{"limit",2}};
        auto view=inspectProject(next,env,inspect);
        CHECK(view.at("active")&&view.at("total")==6&&view.at("items").size()==2&&view.at("items")[0]["on_release"]);
        ops.push_back({{"op","layer.map"},{"track","$layer"},{"layout","round_robin"}});
        CHECK(runOps(ops).project->tracks.front().layers.back().sequence==6);
        auto invalid=ops;
        invalid[2]["lo"]=88;CHECK(refuses(invalid));
        invalid=ops;invalid[1]["file"]="../set.sfz";CHECK(refuses(invalid));
        env.access=Access::Edit;CHECK(refuses(ops));
    }
    auto bad=[&](string body){
        saveText(file,body);
        try{loadSfz(file,dirs);return false;}catch(const std::exception&){return true;}
    };
    for(auto line:{"<region> sample=../Part.wav","<region> sample=C:\\audio.wav","<region> sample=/tmp/test.wav",
        "#include \"Тест.sfz\"","<region> sample=Media/Part D5.wav key=D15","<region> sample=Media/Part D5.wav end=12 offset=20",
        "<region> sample=Media/Part D5.wav seq_position=9","<region> sample=\"no quote","<region> sample=Media/Part D5.wav volume=nan"})
        CHECK(bad(line));
    bool stopped=false;try{multisample::import({a,b},Layout::Auto,60,dirs,[](float){throw Cancelled();});}catch(const Cancelled&){stopped=true;}
    CHECK(stopped);
    std::cout<<"Velocity and key fades, release pedal, alternation, SFZ regions and collection passed\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
