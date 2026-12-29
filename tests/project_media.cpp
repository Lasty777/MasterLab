#include "check.hpp"
#include "storage.hpp"
#include "project_media.hpp"
#include "control/session.hpp"
#include "audio/tuning.hpp"
#include "audio/editing.hpp"
#include "audio/artwork.hpp"
using namespace ml;
namespace {
void wave(Path f,int n=48000,float diff=0){
    vector<Frame> values(n);
    for(int i=0;i<n;++i)values[i]={.2f*float(std::sin(i*.1)),.11f*float(std::sin(i*.07))};
    values[901].r+=diff;
    Writer w(f,{Format::Float32,48000,false},n);w.write(values);w.finish();
}
}
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    Path main=temp.dir/"One.mlab",f=temp.dir/path("Дубль.wav");
    Path folder=temp.dir/path("Поиск"),other=folder/path("ДУБЛЬ.WAV"),renamed=folder/"Deep"/"moved.wav";
    fs::create_directories(renamed.parent_path());wave(f);
    auto src=Source::read(f,dirs.cache);
    auto inverted=vector<Frame>(src->samples,src->samples+src->count);
    for(auto& x:inverted)x.r=-x.r;
    CHECK(!media::identify(*src).matches(media::identify(*Source::fromPCM(std::move(inverted),48000))));
    Project p;
    auto& t=p.addTrack("audio");
    t.clips.push_back(Clip::audio(src,2));auto& c=t.clips[0];
    c.fadeIn=.15f;c.fadeOut=.25f;
    auto w=make_shared<WarpMap>(makeWarp(c,120));w->insert(.3);c.warp=w;
    auto pitch=make_shared<TuneMap>();pitch->src=src;pitch->file=f;pitch->duration=1;
    CHECK(pitch->valid());c.tuning=pitch;
    t.takes.push_back(Clip::audio(src,1));t.takes[0].reverse=true;
    t.sampler=src;t.sampleFile=f;
    auto& pad=t.pads[36];pad.file=f;pad.src=src;pad.zone.start=.2;
    SampleLayer layer;layer.src=src;layer.file=f;layer.keys={15,34};t.layers.push_back(layer);
    p.ref().file=f;p.ref().src=src;p.ref().start=.4;p.ref().end=.5;
    p.master.fx.clear();p.master.fx.emplace_back(Fx::Convolution);
    auto ir=make_shared<Impulse>();ir->preset=-1;ir->file=f;ir->src=src;
    p.master.fx[0].impulse=ir;
    p.versions[0]=p.captureMix("first");
    auto list=media::inventory(p);
    CHECK(list.size()==1&&list[0].uses==10&&list[0].stamp.bytes==fs::file_size(f));
    saveProject(p,main,false);
    auto opened=loadProject(main,dirs,{});
    CHECK(opened.warnings.empty()&&media::inventory(opened.project)[0].uses==10);
    fs::rename(f,renamed);
    wave(other,48000,.001f);
    auto offline=loadProject(main,dirs,{});
    CHECK(offline.warnings.size()==1);
    auto saved=temp.dir/"Offline.mlab";saveProject(offline.project,saved,false);
    auto round=loadProject(saved,dirs,{}).project;
    auto missing=media::inventory(round);
    CHECK(missing.size()==1&&missing[0].uses==10&&missing[0].missing&&!missing[0].src);
    CHECK(missing[0].stamp.matches(list[0].stamp)&&missing[0].key.id()==list[0].key.id());
    CHECK(missing[0].required==1&&missing[0].has(media::Role::Take)&&missing[0].has(media::Role::Tune));
    auto manual=media::preview(missing[0],other,dirs);CHECK(!manual.verified);
    auto flat=media::locate(missing,folder,dirs,false);
    CHECK(flat.verified.empty()&&flat.possible.at(missing[0].key).front().filename()==other.filename());
    auto legacy=missing;legacy[0].stamp={};
    auto old=media::locate(legacy,folder,dirs,true);
    CHECK(old.verified.empty()&&old.possible.size()==1);
    auto report=media::locate(missing,folder,dirs,true);
    CHECK(report.verified.size()==1&&report.read==2&&report.errors==0&&report.verified.begin()->second.verified);
    bool interrupted=false;
    try{media::locate(missing,folder,dirs,true,[](float){throw Cancelled();});}catch(const Cancelled&){interrupted=true;}
    CHECK(interrupted);
    auto fixed=media::linked(round,report.verified);
    auto& trk=fixed.tracks[0];auto& ac=trk.clips[0];
    CHECK(ac.src&&ac.warp->src==ac.src&&ac.tuning->src==ac.src&&ac.tuning->fits(ac)&&ac.start==2&&ac.fadeIn==.15f);
    CHECK(trk.takes[0].reverse&&trk.takes[0].src==ac.src&&trk.sampler==ac.src&&trk.pads.at(36).zone.start==.2);
    CHECK(trk.layers[0].keys.hi==34&&trk.layers[0].src==ac.src&&fixed.ref().src==ac.src&&fixed.ref().start==.4);
    CHECK(!round.tracks[0].layers[0].src&&!round.tracks[0].clips[0].warp->src&&!round.master.fx[0].impulse->src);
    CHECK(fixed.master.fx[0].impulse->src==ac.src&&!media::inventory(fixed)[0].missing);
    auto newFile=temp.dir/"Collect"/"New.mlab";
    collectProject(fixed,newFile,{});
    auto portable=loadProject(newFile,dirs,{});
    CHECK(portable.warnings.empty()&&media::inventory(portable.project).size()==1&&media::inventory(portable.project)[0].uses==10);
    auto shorter=folder/"too short.wav";wave(shorter,3000);
    bool refused=false;
    try{media::preview(missing[0],shorter,dirs);}catch(const Error&){refused=true;}
    CHECK(refused&&!media::inventory(round)[0].src);
    fs::copy_file(shorter,f);
    auto changed=loadProject(main,dirs,{});
    CHECK(changed.warnings.size()==1&&changed.project.tracks[0].clips[0].duration==1&&!changed.project.tracks[0].clips[0].src);
    auto duplicate=folder/"identical.wav";fs::copy_file(renamed,duplicate);
    auto both=media::locate(missing,folder,dirs,true);
    CHECK(both.verified.size()==1&&both.duplicates==1);
    {
        using namespace ml::ctl;
        Context env;env.access=Access::Read;env.paths=dirs;env.version="3";env.folder=fs::canonical(folder);
        auto view=inspectProject(round,env,{{"action","inspect"},{"view","media"}});
        CHECK(view.at("missing")==1&&view.at("uses")==10&&view.at("total")==1);
        auto& row=view.at("items").front();
        CHECK(row.at("file")==utf8(f.filename())&&row.at("asset")==missing[0].key.id());
        auto repair=[&](J op){return run(round,env,{{"action","apply"},{"ops",J::array({op})},{"version",env.version}});};
        auto denied=[&](J op){try{repair(op);}catch(const Fault&){return true;}return false;};
        J locate={{"op","media.locate"}};
        J relink={{"op","media.relink"},{"asset",row.at("asset")},{"file","identical.wav"}};
        CHECK(denied(locate)&&denied(relink));
        env.access=Access::Edit;CHECK(denied(locate)&&denied(relink));
        env.access=Access::Files;
        auto found=repair(locate);
        CHECK(found.data.at("changes")[0].at("relinked")==1&&found.project->ref().src&&!round.ref().src);
        CHECK(repair(relink).data.at("changes")[0].at("verified")==true);
        relink["file"]=utf8(other.filename());CHECK(denied(relink));
        relink["allow_different"]=true;CHECK(repair(relink).data.at("changes")[0].at("verified")==false);
        relink["file"]="too short.wav";CHECK(denied(relink));
        relink["file"]="Deep/moved.wav";CHECK(denied(relink));
        relink["file"]="../identical.wav";CHECK(denied(relink));
    }
    std::cout<<"Media recovery, moved sources, 10 shared roles, undo isolation and portable copy passed.\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
