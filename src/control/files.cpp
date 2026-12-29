#include "session.hpp"
#include "field.hpp"
#include "audio/converter.hpp"
#include "audio/editing.hpp"
#include "audio/inspection.hpp"
#include "audio/album.hpp"
#include "audio/automix.hpp"
#include "audio/tuning.hpp"
#ifdef _WIN32
#include <windows.h>
#endif

namespace ml::ctl {
namespace {
Path checkedFolder(const Context& env){
    if(env.access<Access::Files||env.folder.empty())throw Fault("Exchange folder access is disabled","access");
    auto folder=fs::canonical(env.folder);
    ensure(fs::is_directory(folder)&&env.folder==folder,"The exchange folder has changed. Select it again in the studio");
    auto s=utf8(folder);ensure(!s.starts_with("//")&&!s.starts_with("\\\\"),"A local directory is required");
    return folder;
}
bool reserved(const string& s){
    auto stem=lower(s.substr(0,s.find('.')));
    while(stem.ends_with(' '))stem.pop_back();
    if(stem.empty()||stem=="nul"||stem=="con"||stem=="prn"||stem=="aux"||stem=="clock$"||stem=="conin$"||stem=="conout$")return true;
    if(stem.starts_with("com")||stem.starts_with("lpt")){
        auto digit=stem.substr(3);
        if(digit=="¹"||digit=="²"||digit=="³"||(digit.size()==1&&digit[0]>='0'&&digit[0]<='9'))return true;
    }
    return false;
}
Range region(const Project& p,const J& j){
    Range span;
    span.start=number(j,"from",0,p.duration(),0);
    span.end=number(j,"to",span.start,p.duration(),p.duration());
    span.tail=number(j,"tail",0,30,0);
    ensure(span.end>span.start,"Empty time selection");
    return span;
}
}
Path Script::exchange()const{return checkedFolder(env);}
Path Script::sourcePath(const J& j,bool image)const{
    const auto& file=word(j,"file",255);
    ensure(!reserved(file)&&file.find_first_of("\\/:*?\"<>|")==string::npos&&!file.ends_with('.')&&!file.ends_with(' '),
        "Choose a plain file name from the exchange folder");
    auto folder=checkedFolder(env),name=folder/path(file);
    if(image)ensure(ext(name)==".png"||ext(name)==".jpg"||ext(name)==".jpeg","Expected a PNG or JPEG file");
    else if(j.value("op","")=="effect.preset")
        ensure(ext(name)==".mlfx"||ext(name)==".vstpreset"||ext(name)==".fxp","Expected an MLFX, VSTPRESET or FXP preset");
    else if(j.value("op","")=="layer.import")ensure(ext(name)==".sfz","Expected an SFZ instrument");
    else ensure(supported(name)||ext(name)==".mid"||ext(name)==".midi","Expected a supported media file");
    ensure(env.allowVideo||!isVideo(name),"Video import disabled in settings");
    auto status=fs::symlink_status(name);
    ensure(fs::is_regular_file(status)&&!fs::is_symlink(status)&&fs::canonical(name).parent_path()==folder,"Missing or linked media file");
#ifdef _WIN32
    auto attributes=GetFileAttributesW(name.c_str());
    ensure(attributes!=INVALID_FILE_ATTRIBUTES&&!(attributes&FILE_ATTRIBUTE_REPARSE_POINT),"Choose a local media file");
#endif
    return name;
}
const Path& Script::destination(){
    if(!output.empty())return output;
    auto folder=checkedFolder(env);
    auto created=folder/path("MasterLab-"+uid(newId()));
    ensure(fs::create_directory(created),"Cannot create a unique job folder");
    output=std::move(created);
    return output;
}
Script::~Script(){
    if(keep||output.empty())return;
    // Remove only this job's private scratch output on failure or dry-run.
    // The chosen exchange directory is never a cleanup target.
    try{
        std::error_code ec;
        auto name=utf8(output.filename());
        if(name.starts_with("MasterLab-")&&name.size()>10&&name.find_first_not_of("0123456789",10)==string::npos&&
           output.parent_path()==env.folder&&fs::canonical(output,ec)==output&&!ec&&
           !fs::is_symlink(fs::symlink_status(output,ec))&&!ec)
            fs::remove_all(output,ec);
    }catch(...){}
}
J report(const Report& m){
    return {{"seconds",m.seconds},{"has_loudness",m.valid()},{"lufs_i",m.integrated},{"lra_lu",m.loudnessRange},
        {"max_lufs_m",m.maxMomentary},{"max_lufs_s",m.maxShort},{"true_peak_dbtp",m.truePeak},
        {"peak_dbfs",m.samplePeak},{"rms_dbfs",m.rms},{"crest_db",m.crest},{"correlation",m.correlation},
        {"dc",m.dc},{"overs",m.overs},{"left_peak",m.peakL},{"right_peak",m.peakR}};
}
J Script::measurements()const{
    auto& j=request;
    auto type=word(j,"type",string("mix"));
    indexOf(type,"mix rhythm pitch spectrum quality phase channels stereo transitions");
    if(type=="transitions"){
        for(auto key:{"bus","clip","track","anchor","reference","channel","window_ms","fractional","balance","from","to","tail"})
            ensure(!j.contains(key),"Transition analysis uses the automix object only");
        ensure(j.contains("automix"),"Specify an automix object with a clips array");
        return transitions(j.at("automix"));
    }
    ensure(!j.contains("automix"),"Only type transitions accepts automix settings");
    if(type=="channels"){
        for(auto key:{"bus","clip","track","anchor","reference","channel","window_ms","fractional"})
            ensure(!j.contains(key),"Channel analysis covers all buses. Use balance options to adjust the preview");
        return mixBalance(j,false);
    }
    ensure(!j.contains("balance"),"Only type channels accepts balance settings");
    if(type=="phase"){
        for(auto key:{"bus","clip","tail","reference"})ensure(!j.contains(key),"Phase analysis uses track and anchor");
        return phase(j,false);
    }
    for(auto key:{"track","anchor","channel","window_ms","fractional"})ensure(!j.contains(key),"Only phase analysis accepts track and anchor options");
    if(type=="rhythm"||type=="pitch"){
        auto [t,c]=clip(j);
        ensure(!c.midi&&c.src,"Choose an online audio clip");
        ensure(!j.contains("bus")&&!j.contains("from")&&!j.contains("to")&&!j.contains("tail")&&!j.contains("reference"),
            "Rhythm and pitch analysis use a full clip, before channel effects");
        if(type=="rhythm"){
            auto d=scanDeck(c,progress);
            return {{"clip",uid(c.id)},{"tempo",d.bpm},{"beat_seconds",d.beat()},{"confidence",d.confidence},{"first_beat",d.anchor},
                {"key",d.keyName()},{"key_confidence",d.keyScore},{"lufs",d.lufs},{"peak_dbfs",d.peak},{"onsets",d.hits.size()}};
        }
        auto pitch=studyPitch(c,{},false,progress);
        J notes=J::array();
        for(auto& n:pitch.map.notes){
            if(notes.size()>=256)break;
            notes.push_back({{"from",n.start()},{"to",n.end()},{"pitch",n.center},{"confidence",n.confidence},{"level",n.level}});
        }
        return {{"clip",uid(c.id)},{"total",pitch.map.notes.size()},{"segments",std::move(notes)}};
    }
    ensure(!j.contains("clip"),"Use a mix interval or bus for this measurement");
    Analysis a;
    std::unique_ptr<FieldScan> field;
    auto scan=[&](int rate)->Sink{
        if(type!="stereo"&&type!="spectrum")return {};
        field=std::make_unique<FieldScan>(rate);
        return [&](std::span<const Frame> signal){field->add(signal);};
    };
    double start=0;
    if(j.contains("reference")){
        auto i=whole(j,"reference",0,referenceCount-1);
        auto& ref=p.references[i];ensure(bool(ref.src),"Reference unavailable");
        ensure(!j.contains("bus")&&!j.contains("from")&&!j.contains("to")&&!j.contains("tail"),"Reference analysis uses the configured range");
        start=ref.start;
        a=scanSource(*ref.src,progress,ref.start,ref.end,scan(ref.src->rate));
    }else{
        auto span=region(p,j);start=span.start;
        if(j.contains("bus")){
            auto& target=bus(j);
            if(target.id!=p.master.id){
                ensure(p.track(target.id)||p.group(target.id),"Solo analysis is available for tracks and groups");
                for(auto& t:p.tracks){t.solo=false;t.mute=t.id!=target.id&&!p.memberOf(t.id,target.id);}
                for(auto& b:p.groups)b.solo=false;
                target.mute=false;
            }
        }
        p.capturePlugins(true);
        a=analyze(p,env.paths,span,progress,scan(p.rate));
    }
    J value={{"output",report(a.wet)},{"input",report(a.dry)},{"max_reduction_db",a.maxReduction},{"rate",a.rate},
        {"peak_time",start+peakTime(a.wet.peakQuarter,a.rate)}};
    if(field)value["stereo"]=fieldReport(*field->finish(),start);
    if(type=="spectrum"||type=="stereo"||type=="quality"){
        value["spectrum_db"]=a.spectrum;value["frequencies_hz"]=graphicHz;
    }
    if(type=="quality"){
        auto findings=ml::inspect(a,{.ceiling=p.ceiling});
        J details=J::array();
        for(auto& item:findings.list){
            if(details.size()>=128)break;
            details.push_back({{"issue",optionAt(int(item.kind),"peak full_scale phase balance dc quiet")},
                {"from",start+item.begin},{"to",start+item.end},{"focus",start+item.focus},{"value",item.value},{"count",item.count}});
        }
        value["findings"]=std::move(details);value["total"]=findings.list.size();
    }
    return value;
}
J Script::writeFiles(){
    auto& j=request;
    auto stem=word(j,"name",safeName(p.title),120);
    ensure(!reserved(stem)&&stem==safeName(stem),"Use a plain file stem without a path");
    auto folder=destination();
    p.capturePlugins(true);
    J out={{"folder",utf8(folder)}};
    if(j.at("action")=="save_copy"){
        bool collect=flag(j,"collect",true);
        auto file=folder/path(stem+".mlab");
        if(collect)collectProject(p,file,progress);else saveProject(p,file,false);
        out["project"]=utf8(file);out["collected"]=collect;
        return out;
    }
    int mode=choice(j,"mode","mix tracks groups midi album returns",0);
    if(mode==4){
        for(auto key:{"from","to","tail","rate","guard","verify","report","dither","shaped"})
            ensure(!j.contains(key),"Album masters always use the full timeline, 44100 Hz, peak guard, dither and QC");
        AlbumOptions opt;
        opt.normalize=flag(j,"normalize",false);opt.split=flag(j,"split",true);
        auto depth=whole(j,"depth",16,24,24);ensure(depth==16||depth==24,"Master depth must be 16 or 24");
        opt.depth24=depth==24;opt.format=whole(j,"format",0,int(formats.size())-1,4);
        auto base=folder/path(stem);
        ensure(fs::create_directory(base),"Cannot create album container");
        auto album=exportAlbum(p,env.paths,base,opt,progress);
        out.update(J{{"folder",utf8(album.folder)},{"verified",album.master.verified},{"rate",44100},{"depth",depth},
            {"split",opt.split},{"count",album.sections},{"split_passes",album.splitPasses},{"split_trim_db",album.splitTrim},{"levels",report(album.master.wet)},{"files",J::array()}});
        for(auto& item:fs::recursive_directory_iterator(album.folder))if(item.is_regular_file())
            out["files"].push_back(utf8(item.path()));
        return out;
    }
    ensure(!j.contains("split")&&!j.contains("depth"),"Only album export accepts split and depth");
    if(mode==3){
        ensure(!j.contains("from")&&!j.contains("to")&&!j.contains("tail"),"MIDI export writes the full timeline");
        auto file=folder/path(stem+".mid");writeMidi(p,file);out["file"]=utf8(file);return out;
    }
    RenderOptions o;
    o.span=region(p,j);o.format=whole(j,"format",0,int(formats.size())-1,1);
    o.rate=whole(j,"rate",8000,192000,p.rate);
    bool valid=false;
    for(int value:{8000,11025,12000,16000,22050,24000,32000,44100,48000,88200,96000,176400,192000})if(value==o.rate)valid=true;
    ensure(valid,"Unsupported sample rate");
    o.dither=flag(j,"dither",true);o.shaped=flag(j,"shaped",false);
    o.normalize=flag(j,"normalize",false);o.guard=flag(j,"guard",false);o.verify=flag(j,"verify",true);o.report=flag(j,"report",false);
    out["format"]=formats[o.format].name;out["rate"]=formatRate(o.format,o.rate);
    if(mode==0){
        auto file=folder/path(stem+formats[o.format].suffix);
        auto a=exportMix(p,env.paths,file,o,progress);
        out.update(J{{"file",utf8(file)},{"verified",a.verified},{"levels",report(a.wet)},{"encoder_passes",a.encoderPasses},
                    {"encoder_trim_db",a.encoderTrim},{"initial_peak_dbtp",a.verified?J(a.initialPeak):J(nullptr)},{"size",fs::file_size(file)}});
        if(o.report)out["report"]=utf8(file)+".txt";
    }else{
        auto sub=folder/path(stem);
        fs::create_directory(sub);
        auto results=mode==1?exportTracks(p,env.paths,sub,o,progress):mode==5?exportReturns(p,env.paths,sub,o,progress):exportGroups(p,env.paths,sub,o,progress);
        if(!results.errors.empty())reject(results.errors.front());
        ensure(results.count,"No tracks, groups or active returns to export");
        out["count"]=results.count;out["files"]=J::array();
        for(auto& item:fs::directory_iterator(sub))out["files"].push_back(utf8(item.path()));
    }
    return out;
}
}
