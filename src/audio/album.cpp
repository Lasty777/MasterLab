#include "album.hpp"

namespace ml {
namespace {
string clean(string s){
    for(char& c:s)if(uint8_t(c)<32)c=' ';
    if(s.size()>512){
        size_t n=512;
        while(n>0&&(uint8_t(s[n])&0xc0)==0x80)--n;
        s.resize(n);
    }
    return s;
}
string quote(string s){
    for(char& c:s)if(c=='"')c='\'';
    return "\""+clean(std::move(s))+"\"";
}
string csv(string value){
    if(!value.empty()&&string_view("=+-@\t\r").find(value.front())!=string_view::npos)value="'"+value;
    return quote(std::move(value));
}
string cueTime(int64_t f){
    int ticks=int(f/588);
    return fmt("%02d:%02d:%02d",ticks/4500,(ticks/75)%60,ticks%75);
}
struct Directory {
    Path name;
    vector<Path> outputs;
    bool complete{};
    explicit Directory(Path path):name(std::move(path)){
        if(!fs::create_directory(name))throw Error(tr("Не удалось создать папку альбома","Cannot create album directory"));
    }
    Path file(const string& filename){
        auto pathName=name/path(filename);
        outputs.push_back(pathName);return pathName;
    }
    ~Directory(){
        if(complete)return;
        std::error_code ec;
        for(auto& f:outputs)fs::remove(f,ec);
        fs::remove(name,ec);
    }
};
Progress portion(const Progress& cb,float start,float end){
    return [=](float v){progress(cb,start+(end-start)*v);};
}
void tag(const Path& file,const Paths& paths,const AlbumInfo& a,const CoverTags& cover,const Marker& m,int num,int count,const Progress& cb){
    auto suffix=ext(file);
    TemporaryFile work(file.parent_path()/("tag-"+std::to_string(newId())+suffix));
    auto args=cover.inputs(suffix);
    args.insert(args.end(),{"-map_metadata","-1","-c:a","copy"});
    auto put=[&](string key,const string& value){
        if(!value.empty())args.insert(args.end(),{"-metadata",key+"="+clean(value)});
    };
    auto artist=m.artist.empty()?a.artist:m.artist;
    put("title",m.title);put("artist",artist);put("album",a.title);put("album_artist",a.artist);
    put("genre",a.genre);put("date",a.date);put("barcode",a.barcode);
    put(suffix==".mp3"?"TSRC":"ISRC",m.isrc);
    if(num>0)put("track",fmt("%d/%d",num,count));
    if(suffix==".mp3")args.insert(args.end(),{"-id3v2_version","3"});
    if(suffix==".wav"){
        put("description",m.title);put("originator",artist);put("originator_reference",m.isrc);
        if(a.date.size()==10)put("origination_date",a.date);
        args.insert(args.end(),{"-write_bext","1","-rf64","auto"});
    }
    runConverter(paths,file,args,work.name,cb);
    if(suffix==".wav")cover.finishWave(work.name);
    replaceFile(work.name,file);
}
}
string isrcCode(string s){
    if(s.empty())return {};
    std::erase_if(s,[](char c){return c==' '||c=='-';});
    for(auto& c:s)if(c>='a'&&c<='z')c=char(c-32);
    if(s.starts_with("ISRC")&&s.size()==16)s.erase(0,4);
    auto invalid=[](){throw Error(tr("ISRC должен содержать 2 буквы, 3 буквы или цифры и 7 цифр.","ISRC requires two letters, three letters or digits, and seven digits."));};
    if(s.size()!=12)invalid();
    for(int i=0;i<12;i++){
        bool digit=s[i]>='0'&&s[i]<='9',alpha=s[i]>='A'&&s[i]<='Z';
        if(i<2?!alpha:i<5?(!digit&&!alpha):!digit)invalid();
    }
    return s;
}
string albumCode(string s){
    if(s.empty())return {};
    std::erase_if(s,[](char c){return c==' '||c=='-';});
    if((s.size()!=12&&s.size()!=13)||s.find_first_not_of("0123456789")!=string::npos)
        throw Error(tr("UPC содержит 12 цифр, EAN — 13.","Enter a 12-digit UPC or a 13-digit EAN."));
    int sum=0;
    for(size_t i=0;i<s.size();i++)sum+=(s[s.size()-1-i]-'0')*((i%2)?3:1);
    if(sum%10)throw Error(tr("Проверьте контрольную цифру UPC или EAN.","Check the last digit of the barcode."));
    return s;
}
void appendAlbum(Project& doc,const vector<Path>& files,const Paths& dirs,float gap,bool match,const Progress& cb){
    if(files.empty())return;
    if(doc.tracks.size()+files.size()>maxTracks||doc.markers.size()+files.size()>99)
        throw Error(tr("Для альбома доступно до 99 меток и 128 дорожек.","An album supports up to 99 markers and 128 tracks."));
    Project work=doc;
    gap=clamp(gap,-15.f,30.f);
    double head=work.duration();
    if(head>0&&gap>0)head+=gap;
    for(size_t i=0;i<files.size();++i){
        auto begin=float(i)/files.size(),end=float(i+1)/files.size(),mid=match?begin+.62f*(end-begin):end;
        auto src=importMedia(files[i],dirs,portion(cb,begin,mid));
        auto title=utf8(files[i].stem());
        if(src->duration()<.04)throw Error(title+tr(" — слишком короткий файл"," is too short"));
        double fade=0;
        if(i){
            auto& prev=work.tracks.back().clips.front();
            if(gap<0){
                fade=std::min({-double(gap),src->duration()*.5,prev.duration*.5});
                prev.fade(false,float(fade),Curve::EqualPower);
                head-=fade;
            }else head+=gap;
        }
        auto& t=work.addTrack(title);
        if(match){
            auto r=scanSource(*src,portion(cb,mid,end)).wet;
            if(r.valid())t.volume=clamp(std::min(work.target-r.integrated,work.ceiling-r.truePeak),-60.f,12.f);
        }
        auto c=Clip::audio(src,head);c.name=title;c.scene=0;
        if(fade>0){c.fadeIn=float(fade);c.curve=Curve::EqualPower;}
        work.markers.push_back({head+.5*fade,title});head=c.end();
        t.clips.push_back(std::move(c));
        progress(cb,end);
    }
    if(head>86400)throw Error(tr("Длина проекта превышает 24 часа","Project length exceeds 24 hours"));
    std::stable_sort(work.markers.begin(),work.markers.end(),[](auto& a,auto& b){return a.time<b.time;});
    doc=std::move(work);
}
AlbumResult exportAlbum(Project p,const Paths& dirs,const Path& folder,AlbumOptions options,const Progress& cb){
    if(options.split&&std::find(albumFormats.begin(),albumFormats.end(),options.format)==albumFormats.end())
        throw Error(tr("Неподдерживаемый формат альбома","Unsupported album format"));
    auto marks=p.markers;
    const auto length=p.duration();
    if(length<.04)throw Error(tr("Пустой альбом","Empty album"));
    auto& a=p.album;
    if(a.title.empty())a.title=p.title.empty()?"Album":p.title;
    a.barcode=albumCode(a.barcode);
    std::stable_sort(marks.begin(),marks.end(),[](auto& a,auto& b){return a.time<b.time;});
    if(marks.empty()||marks.front().time>.5/75)marks.insert(marks.begin(),{0,marks.empty()?a.title:tr("Вступление","Intro")});
    else marks.front().time=0.;
    std::erase_if(marks,[length](const auto& m){return m.time>=length;});
    if(marks.empty()||marks.size()>99)throw Error(tr("Нужно от 1 до 99 меток","Use between 1 and 99 markers"));
    vector<int64_t> cuts;
    for(auto& mark:marks){
        mark.isrc=isrcCode(mark.isrc);
        // Each section begins on a CD sector. The final section keeps the
        // remaining partial sector so no rendered samples are discarded.
        int64_t frame=std::llround(mark.time*75)*588;
        if((!cuts.empty()&&frame<=cuts.back())||frame<0||frame>=frames(length,44100))
            throw Error(tr("Метки слишком близко друг к другу или к концу альбома.","Markers are too close to each other or the end of the album."));
        cuts.push_back(frame);
    }
    p.capturePlugins(true);
    auto name=safeName(a.title);
    auto destination=availableName(folder,name,"");
    Directory d(availableName(folder,".masterlab-"+std::to_string(newId()),".part"));
    if(!a.artwork&&!a.artFile.empty())throw Error(tr("Укажите обложку альбома заново","Relink the album artwork"));
    CoverTags artwork(dirs,a.artwork,options.split?options.format:0);
    if(a.artwork)saveText(d.file(string("Cover")+a.artwork->suffix()),a.artwork->encoded);
    Path wav=d.file(name+".wav");
    RenderOptions settings;settings.span={0,length,0};settings.rate=44100;
    settings.format=options.depth24?1:0;settings.guard=true;settings.dither=true;
    settings.normalize=options.normalize;settings.verify=true;
    auto measured=exportMix(p,dirs,wav,settings,portion(cb,0,.49f));
    // Metadata is remuxed with stream copy. Reuse the verified continuous
    // master and cut that PCM exactly once, including effects crossing markers.
    tag(wav,dirs,a,artwork,Marker{0,a.title,a.artist},0,0,portion(cb,.49f,.52f));
    auto source=Source::read(wav,dirs.cache,portion(cb,.52f,.59f));
    if(source->rate!=44100||uint64_t(source->count)!=measured.wet.samples)
        throw Error(tr("Изменилась длина мастера после записи метаданных","Metadata write changed the length of the master"));
    cuts.push_back(source->count);
    writeReport(measured,d.file("Master-QC.txt"));
    string cue;
    if(!a.genre.empty())cue+="REM GENRE "+quote(a.genre)+"\r\n";
    if(!a.date.empty())cue+="REM DATE "+quote(a.date)+"\r\n";
    if(!a.barcode.empty())cue+="CATALOG "+(a.barcode.size()==12?"0"+a.barcode:a.barcode)+"\r\n";
    if(!a.artist.empty())cue+="PERFORMER "+quote(a.artist)+"\r\n";
    cue+="TITLE "+quote(a.title)+"\r\nFILE "+quote(utf8(wav.filename()))+" WAVE\r\n";
    string report="\xEF\xBB\xBF" "Track,Title,Artist,ISRC,Cue,Start_sample,Frames,LUFS_I,dBTP,LRA,RMS_dBFS,Over_frames,File,File_LUFS_I,File_dBTP,First_dBTP,Passes,Trim_dB\r\n";
    const int count=int(marks.size());
    struct Row {
        string csv,filename;
        Path destination;
        float initialPeak{-160};
        Report final;
    };
    vector<Row> rows(count);
    for(int i=0;i<count;i++){
        auto& m=marks[i];
        if(m.title.empty())m.title=fmt(tr("Трек %02d","Track %02d"),i+1);
        auto artist=m.artist.empty()?a.artist:m.artist;
        auto at=cueTime(cuts[i]);
        int64_t n=cuts[i+1]-cuts[i];
        if(n<1)throw Error(tr("Проверьте последнюю метку","Check the final marker"));
        cue+=fmt("  TRACK %02d AUDIO\r\n",i+1)+"    TITLE "+quote(m.title)+"\r\n";
        if(!artist.empty())cue+="    PERFORMER "+quote(artist)+"\r\n";
        if(!m.isrc.empty())cue+="    ISRC "+m.isrc+"\r\n";
        cue+="    INDEX 01 "+at+"\r\n";
        Meter meter(source->rate,false);
        for(int64_t j=0;j<n;j+=65536){
            meter.add({source->samples+cuts[i]+j,size_t(std::min<int64_t>(n-j,65536))});
            progress(cb,.59f+.05f*float(double(cuts[i]+j)/source->count));
        }
        auto levels=std::move(meter).finish();
        auto& row=rows[i];
        if(options.split){
            row.filename=fmt("%02d - ",i+1)+safeName(m.title)+formats[options.format].suffix;
            row.destination=d.file(row.filename);
            if(row.destination==wav||fs::exists(row.destination))
                throw Error(string(tr("Совпали имена файлов альбома. Измените название ","Album file name collision. Rename "))+row.filename);
        }
        row.csv=std::to_string(i+1)+","+csv(m.title)+","+csv(artist)+","+m.isrc+","+at+","+
            std::to_string(cuts[i])+","+std::to_string(n)+fmt(",%.2f,%.2f,%.2f,%.2f,",levels.integrated,
            levels.truePeak,levels.loudnessRange,levels.rms)+std::to_string(levels.overs)+","+csv(row.filename);
    }
    const bool lossy=std::find(auditionFormats.begin(),auditionFormats.end(),options.format)!=auditionFormats.end();
    float trim=0;
    int passes=0;
    if(options.split){
        // A common post-master trim preserves relative track levels. Never
        // normalize a quiet interlude independently of the rest of the album.
        constexpr float steps[]={.64f,.89f,.946f,.977f,.993f,.999f};
        for(;;){
            auto next=portion(cb,steps[passes],steps[passes+1]);
            float peak=-160;
            for(int i=0;i<count;i++){
                auto& row=rows[i];
                auto& m=marks[i];
                auto part=portion(next,float(double(cuts[i])/source->count),float(double(cuts[i+1])/source->count));
                Project split;split.rate=44100;split.master.fx.clear();
                auto c=Clip::audio(source,0);c.offset=double(cuts[i])/44100.;
                c.duration=double(cuts[i+1]-cuts[i])/44100.;c.gain=trim;
                split.addTrack(m.title).clips.push_back(std::move(c));
                RenderOptions opt;opt.rate=44100;opt.format=options.format;opt.verify=false;
                opt.dither=options.depth24&&(options.format==0||options.format==3);
                exportMix(std::move(split),dirs,row.destination,opt,portion(part,0,.58f));
                tag(row.destination,dirs,a,artwork,m,i+1,count,portion(part,.58f,.72f));
                row.final=scanMedia(row.destination,dirs,portion(part,.72f,1)).wet;
                peak=std::max(peak,row.final.truePeak);
                if(!passes)row.initialPeak=row.final.truePeak;
            }
            ++passes;
            // Keep lossless split files identical to the master. The CSV also
            // reports boundary peaks from decoding those files in isolation.
            if(!lossy||peak<=measured.ceiling)break;
            if(passes>=5)throw Error(tr("Отдельные файлы превышают потолок после кодирования. Попробуйте FLAC.",
                "One or more encoded tracks exceed the ceiling. Try FLAC."));
            constexpr float headroom[]={.04f,.16f,.48f,1.25f};
            trim+=measured.ceiling-peak-headroom[passes-1];
        }
    }
    for(auto& row:rows){
        report+=row.csv;
        report+=options.split?fmt(",%.2f,%.3f,%.3f,%d,%.3f\r\n",row.final.integrated,row.final.truePeak,row.initialPeak,passes,trim):",,,,,\r\n";
    }
    saveText(d.file(name+".cue"),cue);
    saveText(d.file("Track-QC.csv"),report);
    progress(cb,1.f);
    fs::rename(d.name,destination);d.complete=true;
    return {destination,std::move(measured),count,passes,trim};
}
}
