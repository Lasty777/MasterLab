#include "check.hpp"
#include "storage.hpp"
#include "audio/album.hpp"
using namespace ml;
int main(int argc,char** argv)try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    CHECK(isrcCode("ISRC zz-0a0-24-00001")=="ZZ0A02400001");
    CHECK(albumCode("123456789012")=="123456789012");
    bool invalid=false;try{isrcCode("AB123");}catch(...){invalid=true;}CHECK(invalid);
    invalid=false;try{albumCode("123456789013");}catch(...){invalid=true;}CHECK(invalid);
    vector<Path> files;
    for(int j=0;j<2;j++){
        files.push_back(temp.dir/path(fmt("Сигнал %02d.wav",j+1)));
        auto rate=j?48000:44100;
        vector<Frame> data(rate);
        for(int i=0;i<rate;i++){
            float s=float(std::sin(i*(j?.223:.117))*(j?.07:.025));
            data[i]={s,s*.75f};
        }
        Writer w(files.back(),{Format::Float32,rate,false},rate);
        w.write(data);w.finish();
    }
    Project p;
    p.album={"Диск","Тест","Noise","2026","123456789012"};
    auto cover=fs::absolute("masterlab.png");
    if(!fs::is_regular_file(cover))cover=dirs.binary/"assets"/"masterlab.png";
    if(argc>1)cover=fs::absolute(path(argv[1]));
    p.album.artFile=cover;p.album.artwork=readArtwork(cover);
    auto image=p.album.artwork;
    CHECK(image->previewW>0&&image->height>0);
    if(argc<=1)CHECK(image->previewW==256&&image->height==256&&!image->jpeg);
    appendAlbum(p,files,dirs,-.2f,true);
    CHECK(p.markers.size()==2&&std::abs(p.markers[1].time-.9)<.001);
    CHECK(p.tracks.front().volume>0&&p.tracks.back().clips.front().fadeIn==.2f);
    CHECK(std::abs(p.duration()-1.8)<.001);
    p.markers[0].isrc="ZZ0A02400001";p.markers[1].artist="Studio Test";
    auto file=temp.dir/"test.mlab";
    saveProject(p,file);
    p=loadProject(file,dirs,{}).project;
    CHECK(p.album.title=="Диск"&&p.markers[1].artist=="Studio Test"&&p.markers[0].isrc=="ZZ0A02400001");
    CHECK(p.album.artwork&&p.album.artwork->encoded==image->encoded);
    auto bundle=temp.dir/"collected"/"packed.mlab";
    collectProject(p,bundle);
    auto restored=loadProject(bundle,dirs,{});
    CHECK(restored.warnings.empty()&&restored.project.album.artFile.parent_path().filename()=="Media");
    CHECK(restored.project.album.artwork->encoded==image->encoded);
    if(!fs::is_regular_file(dirs.binary/
#ifdef _WIN32
            "ffmpeg.exe"
#else
            "ffmpeg"
#endif
    ))return 0;
    for(int format:albumFormats){
        AlbumOptions options;options.format=format;
        auto r=exportAlbum(p,dirs,temp.dir,options);
        CHECK(r.sections==2&&r.master.wet.valid()&&r.master.verified&&r.splitPasses>=1);
        CHECK(r.master.wet.truePeak<=p.ceiling&&readText(r.folder/"Track-QC.csv").find("File_dBTP")!=string::npos);
        auto wave=r.folder/path("Диск.wav");
        auto main=Source::read(wave,dirs.cache);
        CHECK(main->count==79380);
        CHECK(readText(wave).find("bext")!=string::npos&&readText(wave).find("APIC")!=string::npos);
        CHECK(readText(r.folder/(string("Cover")+image->suffix()))==image->encoded);
        auto cue=readText(r.folder/path("Диск.cue"));
        CHECK(cue.find("INDEX 01 00:00:68")!=string::npos||cue.find("INDEX 01 00:00:67")!=string::npos);
        CHECK(cue.find("ISRC ZZ0A02400001")!=string::npos);
        CHECK(readText(r.folder/"Track-QC.csv").find("Studio Test")!=string::npos);
        long long start=0;
        for(int i=0;i<2;++i){
            auto split=r.folder/path(fmt("%02d - Сигнал %02d",i+1,i+1)+formats[format].suffix);
            auto decoded=importMedia(split,dirs);
            CHECK(std::abs(decoded->duration()-.9)<.08);
            auto bytes=readText(split);
            if(format==13||format==18)CHECK(bytes.find("METADATA_BLOCK_PICTURE=")!=string::npos);
            else CHECK(bytes.find(image->encoded)!=string::npos);
            if(format==7&&i==0)CHECK(bytes.find("TSRC")!=string::npos);
            if(format==4)CHECK(bytes.find("Диск")!=string::npos);
            if(format==1||format==4){
                for(int j=0;j<decoded->count;j++)CHECK(((*decoded)[j]-(*main)[start+j]).peak()<.0000002f);
                start+=decoded->count;
            }
        }
        if(start)CHECK(start==main->count);
        std::cout<<formats[format].name<<" album ok"<<std::endl;
    }
    {
        Project challenge;
        challenge.album.title="Test";challenge.rate=44100;challenge.ceiling=-5.25f;challenge.master.fx.clear();
        challenge.markers.push_back({0,"Quiet"});
        challenge.markers.push_back({1,"Loud"});
        vector<Frame> pair(44100*2);
        uint32_t state=124;
        auto noise=[&](){state=1664525u*state+1013904223u;return (int32_t(state)>>8)/8388608.f;};
        for(int i=0;i<44100;i++){
            pair[44100+i]={std::tanh(5.5f*noise()),std::tanh(4.f*noise())};
            pair[i]=pair[44100+i]*.28f;
        }
        challenge.addTrack("Noise").clips.push_back(Clip::audio(Source::fromPCM(std::move(pair),44100)));
        float previous=0;
        auto result=exportAlbum(challenge,dirs,temp.dir,AlbumOptions{.format=5},[&](float x){
            CHECK(x>=previous-.00001f);previous=x;
        });
        CHECK(result.splitPasses>1&&result.splitTrim<0&&previous==1);
        auto quiet=scanMedia(result.folder/"01 - Quiet.mp3",dirs);
        auto loud=scanMedia(result.folder/"02 - Loud.mp3",dirs);
        CHECK(loud.wet.truePeak<=challenge.ceiling&&quiet.wet.truePeak<=challenge.ceiling);
        auto balance=quiet.wet.integrated-loud.wet.integrated;
        CHECK(std::abs(balance-toDb(.28f))<.35f);
        std::cout<<"Common trim "<<result.splitTrim<<" dB. Relative level "<<balance<<" dB. Peaks "<<quiet.wet.truePeak<<", "<<loud.wet.truePeak<<std::endl;
        challenge.album.title="01 - Quiet";
        bool collision=false;
        try{exportAlbum(challenge,dirs,temp.dir,AlbumOptions{.format=1});}catch(const Error&){collision=true;}
        CHECK(collision);
    }
    try{exportAlbum(p,dirs,temp.dir,{},[](float value){if(value>.66f)throw Cancelled();});CHECK(false);}catch(const Cancelled&){}
    for(auto& d:fs::directory_iterator(temp.dir))CHECK(ext(d.path())!=".part");
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
