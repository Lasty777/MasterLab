#include "check.hpp"
#include "storage.hpp"
#include "templates.hpp"
#include "audio/audition.hpp"
using namespace ml;
int main()try{
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER,"dummy");
    CHECK(SDL_Init(SDL_INIT_AUDIO));
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    Path folder=temp.dir/path("Библиотека");
    Path nested=folder/path("Папка 1");
    fs::create_directories(nested/"Sub");
    auto sound=nested/path("Импульс.wav");
    vector<Frame> buf(12*48000);
    uint32_t seed=99;
    for(size_t i=0;i<buf.size();++i)if(i%24000<600){
        seed=1664525u*seed+1013904223u;
        float x=((seed>>8)/8388608.f-1.f)*.21f;
        buf[i]={x,x};
    }
    Writer w(sound,{Format::Wav16,48000,false},buf.size());w.write(buf);w.finish();
    saveText(folder/"Text.txt","ignored");saveText(folder/".skip.wav","hidden");
    saveText(folder/"part.MIDI","");saveText(nested/"Sub"/"clip.mp4","");
    saveText(nested/"Sub"/"Project.mlab","");saveText(nested/"Sub"/"preset.mlp","");
    auto flat=listMedia(folder,false);
    CHECK(flat.files.size()==2&&flat.files[0].kind==MediaKind::Folder&&flat.files[1].kind==MediaKind::Midi);
    auto deep=listMedia(folder,true);CHECK(deep.files.size()==6&&!deep.limited);
    Preferences prefs;auto& lib=prefs.browser;
    auto ids=searchMedia(deep.files,lib,"иМПу папка",int(MediaKind::Audio),0);
    CHECK(ids.size()==1&&deep.files[ids[0]].file==sound);
    auto fileKey=deep.files[ids[0]].key();
    lib.assign(fileKey,3,"sharp short");lib.assign(flat.files.front().key(),4);
    lib.assign("fx/1",1);lib.names[2]="Удары";lib.volume=-16;lib.repeat=true;
    CHECK(searchMedia(deep.files,lib,"short",0,3)==ids);
    CHECK(searchMedia(deep.files,lib,"",0,4).size()==1);
    prefs.save(dirs);Preferences copy;copy.read(dirs);
    CHECK(copy.browser.colorName(3)=="Удары"&&copy.browser.volume==-16&&copy.browser.repeat);
    CHECK(copy.browser.find(fileKey)&&copy.browser.find(fileKey)->tags=="sharp short");
    CHECK(listedFiles(copy.browser).files.size()==2);
    LibraryReader index;
    index.scan(folder,true);
    index.favorites(copy.browser);
    index.preview(dirs,folder/"Bad.wav");index.preview(dirs,sound);
    double limit=now()+5;
    while((index.listing()||index.loading())&&now()<limit)SDL_Delay(1);
    auto catalog=index.catalog();CHECK(catalog&&catalog->files.size()==2);
    auto media=index.media();
    CHECK(media&&media->src&&media->file==sound&&media->measured&&media->error.empty());
    std::cout<<"Detected "<<media->bpm<<", confidence "<<media->confidence<<"\n";
    CHECK(std::abs(media->bpm-120)<.3);
    index.preview(dirs,sound);index.cancelPreview();
    CHECK(!index.loading()&&!index.media());
    {
        Project mix;mix.rate=48000;mix.master.fx.clear();
        mix.addTrack("Silence").clips.push_back(Clip::audio(Source::fromPCM(vector<Frame>(144000),48000)));
        Transport transport;transport.publish(mix,{});transport.play(0);
        Audition cue;
        cue.play(media->src,{},.125f,1.3);
        SDL_Delay(175);cue.update(.25f,true,1.25f);
        CHECK(transport.playing()&&transport.position()>0&&cue.active()&&cue.position()>1.3);
        VisualBlock block;int checked=0;
        while(transport.pop(block)){
            for(int i=0;i<block.count;++i){CHECK(block.master[i].peak()==0);++checked;}
        }
        CHECK(checked>0);
        auto before=transport.position();
        cue.play(media->src,{},.125f,11.98);
        SDL_Delay(150);cue.update(.125f,false);
        CHECK(!cue.active()&&transport.position()>before&&transport.playing());
        cue.play(media->src,{},.125f,11.98,true);
        SDL_Delay(150);cue.update(.125f,true);
        CHECK(cue.active()&&cue.position()<1);
        cue.stop();transport.stop();
    }
    for(int i=0;i<int(Workspace::Count);++i){
        auto scene=Workspace(i);
        auto p=createStarter(scene,prefs);
        CHECK(!p.title.empty()&&!p.master.fx.empty()&&p.master.fx.back().type==Fx::Limiter);
        if(scene==Workspace::Master)CHECK(p.tracks.empty()&&p.master.macros.mappings.size()==4);
        if(scene==Workspace::Beat)CHECK(p.tracks.size()==3&&p.tracks[1].fx.back().sidechain==p.tracks[0].id);
        if(scene==Workspace::Poly)CHECK(p.tracks[0].macros.mappings.size()==4&&p.tracks[0].instrument==Instrument::Poly);
        if(scene==Workspace::Mix)CHECK(p.groups.size()==3&&p.tracks.size()==8);
        if(scene==Workspace::Live)CHECK(p.tracks.size()==4&&p.tracks[0].clips[3].sessionOnly);
        if(scene==Workspace::Speech)CHECK(p.target==-16);
        if(scene==Workspace::Picture)CHECK(p.rate==48000);
        MixGraph g(p,{},true);AudioBlock block;
        g.render(0,512,block);CHECK(block.ok);
        for(int n=0;n<512;++n)CHECK(block.master[n].peak()<1e-8);
    }
    {
        auto p=createStarter(Workspace::Poly,prefs);
        auto& t=p.tracks[0];
        auto* macro=t.lane(Target::Macro,0,1,true);
        macro->midiCC=34;macro->points.push_back({1,55});
        t.lane(Target::Volume,0,0,true)->points.push_back({0,-6});
        t.clips.push_back(Clip::audio(media->src));
        auto empty=storeTemplate(p,dirs,"Синтез",false);
        auto full=storeTemplate(p,dirs,"Синтез",true);
        CHECK(empty!=full&&userTemplates(dirs).size()==2&&t.clips.size()==2);
        auto layout=loadProject(empty,dirs,prefs);
        auto& a=layout.project.tracks[0];
        CHECK(layout.warnings.empty()&&a.clips.empty()&&a.macros.mappings.size()==4);
        CHECK(a.lanes.size()==1&&a.lanes.front().points.empty()&&a.lanes.front().midiCC==34);
        auto result=loadProject(full,dirs,prefs);
        auto& b=result.project.tracks[0];
        CHECK(result.warnings.empty()&&b.clips.size()==2&&b.clips.back().src);
        CHECK(b.clips.back().src->count==media->src->count&&b.clips.back().file!=sound);
        CHECK(b.lanes.size()==2&&b.lanes[0].points.size()==1);
    }
    std::cout<<"Independent preview, filtered browsing and project templates passed\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
