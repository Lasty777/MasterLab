#include "converter.hpp"
#include "process.hpp"
#ifdef _WIN32
#include <windows.h>
#endif

namespace ml {
#ifdef _WIN32
// SDL's background flag hides console windows but masks encoder failures.
// Use a private, non-inheriting process and keep the real exit status.
namespace {
class ConverterProcess {
    HANDLE process{};
    int exitCode{-1};
    static void append(std::wstring& line,const std::wstring& arg) {
        if(!line.empty())line+=L' ';
        line+=L'"';
        size_t slashes=0;
        for(auto c:arg){
            if(c==L'\\'){++slashes;continue;}
            line.append(c==L'"'?2*slashes+1:slashes,L'\\');
            line+=c;
            slashes=0;
        }
        line.append(2*slashes,L'\\');
        line+=L'"';
    }
public:
    ConverterProcess()=default;
    ConverterProcess(const ConverterProcess&)=delete;
    ~ConverterProcess(){
        if(!process)return;
        if(!done()){
            TerminateProcess(process,1);
            WaitForSingleObject(process,INFINITE);
        }
        CloseHandle(process);
    }
    void start(const Path& exe,const vector<string>& args){
        auto program=fs::absolute(exe);
        if(!fs::is_regular_file(program))throw Error("Missing component: "+utf8(exe.filename()));
        std::wstring line;
        append(line,program.native());
        for(const auto& arg:args)append(line,path(arg).native());
        STARTUPINFOW info{};
        info.cb=sizeof(info);
        PROCESS_INFORMATION pi{};
        if(!CreateProcessW(program.c_str(),line.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&info,&pi)){
            auto code=GetLastError();
            throw Error(utf8(exe.filename())+" / Win32 "+std::to_string(code));
        }
        process=pi.hProcess;
        CloseHandle(pi.hThread);
    }
    bool done(){
        if(WaitForSingleObject(process,0)==WAIT_TIMEOUT)return false;
        DWORD code{};
        if(GetExitCodeProcess(process,&code))exitCode=static_cast<int>(code);
        return true;
    }
    int result() const{return exitCode;}
};
}
#else
using ConverterProcess=ChildProcess;
#endif
static constexpr string_view videoList="mp4;mkv;mov;avi;webm;m4v;flv;wmv;mpeg;mpg;mts;m2ts;3gp;ts;vob;mxf;ogv;3g2";
static constexpr string_view audioList="wav;wave;mp3;flac;ogg;oga;aif;aiff;aifc;aac;m4a;m4b;alac;opus;wma;wv;ape;ac3;eac3;dts;amr;au;caf;w64;tta;mp2;mpc;dsf;tak;weba";
static bool inList(const Path& p,string_view list){
    auto e=ext(p);
    if(e.size()<2||e.find(';')!=string::npos)return false;
    return (";"+string(list)+";").find(";"+e.substr(1)+";")!=string::npos;
}
bool isVideo(const Path& file){return inList(file,videoList);}
bool supported(const Path& file){return inList(file,audioList)||isVideo(file);}
string mediaFilter(){return string(audioList)+";"+string(videoList);}
void runConverter(const Paths& paths,const Path& source,const vector<string>& args,const Path& output,const Progress& notify) {
    if(!fs::is_regular_file(source))throw Error(string(tr("Не найден файл ","Missing file "))+utf8(source));
    // FFmpeg can use AVERROR_EXIT (success) on a refused -n overwrite.
    // Refuse the collision here rather than mistaking stale data for output.
    if(fs::exists(fs::symlink_status(output)))throw Error(string(tr("Файл уже существует. ","File already exists. "))+utf8(output.filename()));
    vector<string> cmd{"-hide_banner","-nostdin","-loglevel","error","-nostats","-n","-protocol_whitelist","file,pipe",
                       "-threads","2","-i",utf8(fs::absolute(source))};
    cmd.insert(cmd.end(),args.begin(),args.end());cmd.push_back(utf8(fs::absolute(output)));
    ConverterProcess p;
    p.start(executable(paths.binary,"ffmpeg"),cmd);
    double started=now();
    while(!p.done()){
        if(notify)notify(float(.95*(1-std::exp(-(now()-started)*.15))));
        SDL_Delay(24);
    }
    if(p.result()!=0 || !fs::is_regular_file(output)||fs::file_size(output)<16)
        throw Error(string(tr("Не удалось преобразовать звук. Проверьте кодек и аудиодорожку в файле ",
                              "Audio conversion failed. Check the codec and audio stream in "))+utf8(source.filename()));
    progress(notify,1.f);
}
void withDecodedFile(const Path& file,const Paths& paths,const DecodedFileReader& read,const Progress& cb,int audioStream) {
    if(!supported(file))throw Error(string(tr("Неподдерживаемый тип файла ","Unsupported file type "))+ext(file));
    if(isAudioFile(file)&&!audioStream) {
        try{read(file,cb);return;}
        catch(const Cancelled&){throw;}
        catch(const Error&){if(!fs::is_regular_file(executable(paths.binary,"ffmpeg")))throw;}
    }
    TemporaryFile tmp(paths.cache/("decode-"+std::to_string(newId())+".wav"));
    runConverter(paths,file,{"-map","0:a:"+std::to_string(clamp(audioStream,0,127)),"-vn","-sn","-dn","-map_metadata","-1",
                             "-ac","2","-c:a","pcm_f32le","-rf64","auto","-f","wav"},tmp.name,
                 [&](float p){progress(cb,p*.55f);});
    read(tmp.name,[&](float p){progress(cb,.55f+.45f*p);});
}
shared_ptr<Source> importMedia(const Path& file,const Paths& paths,const Progress& cb,int audioStream) {
    shared_ptr<Source> src;
    withDecodedFile(file,paths,[&](const Path& input,const Progress& progress){
        src=Source::read(input,paths.cache,progress);
    },cb,audioStream);
    src->file=fs::absolute(file);
    std::error_code ec;
    auto bytes=fs::file_size(src->file,ec);
    src->fileBytes=ec?0:bytes;
    return src;
}
void convert(const Path& pcm,const Path& dest,int format,const Paths& paths,const Progress& notify) {
    vector<string> args{"-vn","-map","0:a:0","-c:a"};
    switch(OtherFormat(format-8)) {
        case OtherFormat::Vorbis5:args.insert(args.end(),{"libvorbis","-q:a","5","-f","ogg"});break;
        case OtherFormat::Vorbis8:args.insert(args.end(),{"libvorbis","-q:a","8","-f","ogg"});break;
        case OtherFormat::Aac128:args.insert(args.end(),{"aac","-b:a","128k","-f","ipod"});break;
        case OtherFormat::Aac320:args.insert(args.end(),{"aac","-b:a","320k","-f","ipod"});break;
        case OtherFormat::Opus96:args.insert(args.end(),{"libopus","-b:a","96k","-f","opus"});break;
        case OtherFormat::Opus256:args.insert(args.end(),{"libopus","-b:a","256k","-f","opus"});break;
        case OtherFormat::AAC:args.insert(args.end(),{"aac","-b:a","256k","-f","ipod"});break;
        case OtherFormat::ALAC:args.insert(args.end(),{"alac","-sample_fmt","s32p","-f","ipod"});break;
        case OtherFormat::AIFF16:args.insert(args.end(),{"pcm_s16be","-f","aiff"});break;
        case OtherFormat::AIFF24:args.insert(args.end(),{"pcm_s24be","-f","aiff"});break;
        case OtherFormat::CAF:args.insert(args.end(),{"pcm_f32le","-f","caf"});break;
        case OtherFormat::Opus:args.insert(args.end(),{"libopus","-b:a","192k","-f","opus"});break;
        case OtherFormat::WavPack:args.insert(args.end(),{"wavpack","-f","wv"});break;
        case OtherFormat::Ac3:args.insert(args.end(),{"ac3","-b:a","448k","-f","ac3"});break;
        case OtherFormat::Wave64:args.insert(args.end(),{"pcm_f32le","-f","w64"});break;
        default:throw Error(tr("Неверный формат экспорта","Invalid export format"));
    }
    TemporaryFile tmp(dest.parent_path()/("ml-export-"+std::to_string(newId())+formats[format].suffix));
    runConverter(paths,pcm,args,tmp.name,notify);
    replaceFile(tmp.name,dest);
}
}
