#include "check.hpp"
#include "project_archive.hpp"

using namespace ml;
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir/"data",{},temp.dir/"cache"};
    Preferences prefs;fs::create_directories(dirs.cache);fs::create_directories(dirs.data);
    CHECK(prefs.archiveSlots==10);prefs.archiveSlots=3;prefs.save(dirs);
    Preferences check;check.read(dirs);CHECK(check.archiveSlots==3);
    Project p;p.title="Проба";p.rate=48000;
    auto work=temp.dir/path("Папка проекта");
    fs::create_directories(work/"Media");
    auto srcPath=work/"Media"/path("Один.wav");
    vector<Frame> buf(48000);
    for(size_t i=0;i<buf.size();++i)buf[i]={float(.25*std::sin(2*pi*700*i/48000)),0};
    Writer writer(srcPath,{Format::Float32,48000,false});writer.write(buf);writer.finish();
    auto src=Source::read(srcPath,dirs.cache);
    auto& t=p.addTrack("First");
    auto c=Clip::audio(src,2);
    t.clips.push_back(c);t.volume=-5.f;
    SampleLayer layer;layer.file=srcPath;layer.src=src;t.layers.push_back(std::move(layer));
    p.ref().file=srcPath;p.ref().src=src;
    auto file=work/path("Ария.mlab");
    CHECK(!archive::preserve(dirs,file,10).token);
    saveProject(p,file);
    CHECK(readText(file).find("Media/")!=string::npos);
    CHECK(!archive::preserve(dirs,file,0).token);
    auto a=archive::preserve(dirs,file,2);
    auto again=archive::preserve(dirs,file,2);
    CHECK(a.token==again.token&&a.slot==1&&archive::managed(dirs,a.file));
    CHECK(a.stats.tracks==1&&a.stats.clips==1&&a.stats.duration==3.);
    auto snap=archive::keep(dirs,a,"Оставить / первый");
    auto source=archive::restore(snap,dirs,prefs);
    CHECK(source.warnings.empty()&&source.project.tracks[0].clips[0].src);
    CHECK(source.project.tracks[0].layers[0].src&&source.project.ref().src);
    CHECK(source.project.tracks[0].volume==-5);
    t.volume=-11;p.bpm=177;p.markers.push_back({2,"Ритм"});
    auto pin=archive::pin(dirs,p,"Именованная",file);
    CHECK(pin.pinned()&&pin.stats.bpm==177&&pin.stats.markers==1);
    auto standalone=loadProject(pin.file,dirs,prefs);
    CHECK(standalone.project.bpm==177&&standalone.project.tracks[0].volume==-11);
    CHECK(loadProject(file,dirs,prefs).project.tracks[0].volume==-5);
    for(int k=0;k<6;++k){p.bpm=130+k;saveProject(p,file);archive::preserve(dirs,file,2);}
    auto rows=archive::list(dirs,p.master.id);
    CHECK(rows.items.size()==4&&rows.items[0].stats.bpm==135&&rows.items[1].stats.bpm==134);
    CHECK(rows.items[2].pinned()&&rows.items[3].pinned()&&rows.bytes>0);
    CHECK(archive::describe(p).devices==rows.items[0].stats.devices);
    bool changed=false;try{archive::restore(a,dirs,prefs);}catch(const Error&){changed=true;}
    CHECK(changed);
    auto latest=archive::restore(snap,dirs,prefs);
    CHECK(latest.project.tracks[0].clips[0].src&&latest.project.tracks[0].volume==-5);
    auto copy=readText(pin.file);copy.back()=' ';
    saveText(pin.file,copy);changed=false;try{archive::restore(pin,dirs,prefs);}catch(const Error&){changed=true;}
    CHECK(changed);
    Project other;other.title="Second";
    auto otherPin=archive::pin(dirs,other,"Draft");
    CHECK(archive::list(dirs).items.size()==5&&archive::list(dirs,other.master.id).items.size()==1);
    auto reserved=otherPin.file.parent_path()/"Auto-01.mlab";
    saveText(reserved,"external data");
    auto second=work/"other.mlab";saveProject(other,second);changed=false;
    try{archive::preserve(dirs,second,1);}catch(const Error&){changed=true;}
    CHECK(changed&&readText(reserved)=="external data"&&archive::list(dirs).rejected==1);
    CHECK(!archive::preserve(dirs,otherPin.file,2).token);
    CHECK(archive::preserve(dirs,second,2).slot==2&&readText(reserved)=="external data");
    std::cout<<"Archive slots, duplicate saves, pinned versions, media paths, integrity and project boundaries OK\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
