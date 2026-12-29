#include "multisample.hpp"
#include "converter.hpp"
#include <cctype>
#include <sstream>
#ifdef _WIN32
#include <windows.h>
#endif

namespace ml::multisample {
namespace {
using Pairs=std::map<string,string>;
[[noreturn]] void error(string details){
    throw Error(string("SFZ · ")+details);
}
[[noreturn]] void large(){
    error(tr("Слишком большой или сложный инструмент","Instrument exceeds the supported size"));
}
string strip(string_view value){
    auto start=value.find_first_not_of(" \r\t\n");
    if(start==string::npos)return {};
    value=value.substr(start,value.find_last_not_of(" \r\t\n")-start+1);
    if(value.size()>1&&value.front()=='"'&&value.back()=='"')value=value.substr(1,value.size()-2);
    return string(value);
}
bool letter(unsigned char c){return std::isalnum(c)||c=='_';}
Path relativeFile(const Path& folder,string file){
    // A user-selected instrument can read data from its own directory tree.
    // Includes are text, never commands. Check each segment before descending.
    std::replace(file.begin(),file.end(),'\\','/');
    auto invalid=[&](){error(tr("Нужен локальный файл в папке инструмента · ","Expected a local file inside the instrument folder · ")+file);};
    if(file.empty()||file.size()>4096||file[0]=='/'||file.find_first_of(":*?<>|\"")!=string::npos||
       std::any_of(file.begin(),file.end(),[](unsigned char v){return v<32;}))invalid();
    auto rel=path(file);
    if(rel.is_absolute()||rel.has_root_name())invalid();
    auto current=folder;
    for(const auto& part:rel){
        if(part==".")continue;
        if(part.empty()||part==".."||utf8(part).ends_with(' ')||utf8(part).ends_with('.'))invalid();
        current/=part;
        std::error_code ec;
        auto status=fs::symlink_status(current,ec);
        if(ec||!fs::exists(status))error(tr("Файл не найден · ","File not found · ")+file);
        if(fs::is_symlink(status))invalid();
#ifdef _WIN32
        auto attrs=GetFileAttributesW(current.c_str());
        if(attrs==INVALID_FILE_ATTRIBUTES||(attrs&FILE_ATTRIBUTE_REPARSE_POINT))invalid();
#endif
    }
    if(!fs::is_regular_file(current))invalid();
    return current;
}
struct Reader {
    const Path root;
    const Progress& notify;
    size_t files{},bytes{},written{},used{};
    std::set<string> ignored;
    Pairs macros,global,master,group,row;
    Pairs* active{};
    string prefix;
    bool control{},block{};
    vector<Pairs> entries;
    explicit Reader(Path dir,const Progress& cb):root(std::move(dir)),notify(cb){}
    void warn(const string& code){
        if(ignored.size()<48)ignored.insert(code.substr(0,100));
    }
    void flush(){
        if(active!=&row)return;
        if(entries.size()>=maxLayers)large();
        for(auto& [key,v]:row)used+=key.size()+v.size()+64;
        if(used>32*1024*1024)large();
        if(row.contains("sample"))row["path_prefix"]=prefix;
        entries.push_back(std::move(row));row={};active=nullptr;
    }
    void section(const string& name){
        flush();
        control=name=="control";
        active=nullptr;
        if(control)prefix.clear();
        else if(name=="global"){global.clear();master.clear();group.clear();active=&global;}
        else if(name=="master"){master=global;group.clear();active=&master;}
        else if(name=="group"){group=master.empty()?global:master;active=&group;}
        else if(name=="region"){
            row=group.empty()?(master.empty()?global:master):group;
            active=&row;
        }else warn("<"+name+">");
    }
    void set(string key,string value){
        if(key.empty()||key.size()>100||value.size()>4096)large();
        if(control){
            if(key=="default_path")prefix=std::move(value);
            else if(!key.starts_with("label_"))warn(key);
            return;
        }
        if(!active)return;
        if(key=="key"){
            (*active)["lokey"]=value;(*active)["hikey"]=value;(*active)["pitch_keycenter"]=value;
        }else{
            if(key=="loopstart")key="loop_start";
            if(key=="loopend")key="loop_end";
            if(key=="loopmode")key="loop_mode";
            if(key=="pitch")key="tune";
            (*active)[key]=std::move(value);
        }
        if(active->size()>256)large();
    }
    string comments(const string& line){
        string out;bool quote=false;
        for(size_t i=0;i<line.size();++i){
            char c=line[i],next=i+1<line.size()?line[i+1]:0;
            if(block){
                if(c=='*'&&next=='/'){block=false;++i;out+=' ';}
                continue;
            }
            if(c=='"')quote=!quote;
            if(!quote&&c=='/'&&next=='/')break;
            if(!quote&&c=='/'&&next=='*'){block=true;++i;continue;}
            out+=c;
        }
        return strip(out);
    }
    string expand(const string& line){
        if(macros.empty()||line.find('$')==string::npos)return line;
        string out;
        for(size_t i=0;i<line.size();){
            if(line[i]!='$'){out+=line[i++];continue;}
            size_t end=i+1;
            while(end<line.size()&&letter(line[end]))++end;
            auto id=line.substr(i,end-i);
            auto it=macros.find(id);
            if(it==macros.end())error(tr("Неизвестная переменная · ","Unknown variable · ")+id);
            out+=it->second;
            if(out.size()>65536)large();
            i=end;
        }
        return out;
    }
    void parseLine(string_view text){
        size_t i=0;
        auto spaces=[&](size_t& pos){while(pos<text.size()&&std::isspace(static_cast<unsigned char>(text[pos])))++pos;};
        auto equal=[&](size_t start){
            size_t pos=start;
            while(pos<text.size()&&letter(text[pos]))++pos;
            if(pos==start)return string_view::npos;
            spaces(pos);
            return pos<text.size()&&text[pos]=='='?pos:string_view::npos;
        };
        while(i<text.size()){
            spaces(i);if(i==text.size())break;
            if(text[i]=='<'){
                auto end=text.find('>',i+1);
                if(end==string::npos||end>i+90)error(tr("Повреждён заголовок","Invalid header"));
                section(lower(strip(text.substr(i+1,end-i-1))));i=end+1;continue;
            }
            auto eq=equal(i);
            if(eq==string::npos)error(tr("Ошибка параметра · ","Invalid assignment · ")+string(text.substr(i,55)));
            string key=lower(strip(text.substr(i,eq-i)));
            i=eq+1;spaces(i);
            size_t start=i;bool quoted=false;
            while(i<text.size()){
                if(text[i]=='"')quoted=!quoted;
                if(!quoted&&text[i]=='<')break;
                if(!quoted&&std::isspace(static_cast<unsigned char>(text[i]))){
                    spaces(i);
                    if(i==text.size()||text[i]=='<'||equal(i)!=string::npos)break;
                }else ++i;
            }
            if(quoted)error(tr("Не закрыты кавычки","Unclosed quoted string"));
            set(std::move(key),strip(text.substr(start,i-start)));
        }
    }
    void read(const Path& file,int depth=0){
        if(depth>8||++files>128)large();
        auto raw=readText(file,8*1024*1024);
        bytes+=raw.size();if(bytes>8*1024*1024)large();
        if(raw.starts_with("\xEF\xBB\xBF"))raw.erase(0,3);
        if(raw.find('\0')!=string::npos)error(tr("Нужен текст SFZ в UTF-8","Use a UTF-8 SFZ file"));
        std::istringstream input(std::move(raw));string line;
        while(std::getline(input,line)){
            if(line.size()>65536)large();
            line=comments(line);
            if(line.empty())continue;
            if(line.starts_with("#define")){
                auto s=strip(string_view(line).substr(7));
                auto n=s.find_first_of(" \t");
                if(!s.starts_with('$')||n>81||n<2)error(tr("Некорректное определение","Invalid define"));
                auto value=expand(strip(string_view(s).substr(n)));
                if(value.size()>1024||macros.size()>=512)large();
                macros[s.substr(0,n)]=std::move(value);continue;
            }
            line=expand(line);
            written+=line.size();if(written>12*1024*1024)large();
            if(line.starts_with("#include")){
                auto file=relativeFile(root,strip(string_view(line).substr(8)));
                auto suffix=ext(file);
                if(suffix!=".sfz"&&suffix!=".sfh"&&suffix!=".inc"&&suffix!=".txt")
                    error(tr("Неподдерживаемый тип включаемого файла","Unsupported include file type"));
                progress(notify,0);read(file,depth+1);
            }else if(line.starts_with('#'))error(tr("Неизвестная директива","Unsupported preprocessor command"));
            else parseLine(line);
        }
        if(!depth){
            if(block)error(tr("Не закрыт комментарий","Unclosed comment"));
            flush();
        }
    }
    SampleLayer convert(Pairs values,const Path& file,shared_ptr<Source> src){
        auto get=[&](const string& key,string def={}){
            auto node=values.extract(key);
            return node.empty()?std::move(def):std::move(node.mapped());
        };
        auto numeric=[&](const string& key,double def,double min,double max){
            if(!values.contains(key))return def;
            auto value=get(key);
            std::istringstream parser(value);
            parser.imbue(std::locale::classic());
            double n{};
            if(!(parser>>n)||!parser.eof()||!std::isfinite(n))error(tr("Некорректное число · ","Invalid number · ")+key);
            if(n<min||n>max)warn(key+" (range)");
            return clamp(n,min,max);
        };
        auto key=[&](const string& name,int def){
            if(!values.contains(name))return def;
            auto s=get(name);
            int k=pitch(s);
            if(k<0)error(tr("Проверьте ноту · ","Invalid key · ")+s);
            return k;
        };
        auto zone=[&](const string& axis){
            bool vel=axis=="vel";
            auto read=[&](string name,int fallback){return vel?int(numeric(name,fallback,0,127)):key(name,fallback);};
            int first=vel?1:0;
            LayerRange z{std::max(first,read("lo"+axis,first)),read("hi"+axis,127)};
            auto in=read("xfin_lo"+axis,-1),inEnd=read("xfin_hi"+axis,-1);
            auto out=read("xfout_lo"+axis,-1),outEnd=read("xfout_hi"+axis,-1);
            if(in>=0&&inEnd>in){z.lo=std::max(z.lo,in);z.fadeIn=std::max(0,inEnd-z.lo);}
            else if(in>=0||inEnd>=0)warn("xfin_"+axis);
            if(out>=0&&outEnd>out){z.hi=std::min(z.hi,outEnd);z.fadeOut=std::max(0,z.hi-out);}
            else if(out>=0||outEnd>=0)warn("xfout_"+axis);
            z.linear=lower(get("xf_"+axis+"curve"))=="gain";
            if(z.hi<z.lo)error(tr("Пустой диапазон зоны","Empty region range"));
            return z;
        };
        auto name=get("region_label",utf8(file.stem()));
        auto layer=create({file,src,{},name},key("pitch_keycenter",60));
        layer.keys=zone("key");layer.vel=zone("vel");
        layer.tracking=float(numeric("pitch_keytrack",100,-200,200));
        layer.sequence=int(numeric("seq_length",1,1,128));layer.step=int(numeric("seq_position",1,1,128));
        if(layer.step>layer.sequence)error(tr("Позиция за пределами цикла","Sequence position is outside its cycle"));
        layer.group=int(numeric("group",0,0,2147483647));layer.offBy=int(numeric("off_by",0,0,2147483647));
        auto& z=layer.zone;
        auto frames=double(src->count),last=frames-1;
        double start=numeric("offset",0,0,last),end=numeric("end",last,-1,last);
        if(end<start)error(tr("Проверьте границы сэмпла","Invalid sample bounds"));
        z.start=start/frames;z.end=(end+1)/frames;
        auto mode=lower(get("loop_mode","no_loop"));
        if(mode=="one_shot")z.mode=SampleMode::OneShot;
        else if(mode=="no_loop")z.mode=SampleMode::Gate;
        else if(mode=="loop_continuous"||mode=="loop_sustain"){
            z.mode=SampleMode::Loop;layer.sustainLoop=mode=="loop_sustain";
        }else{z.mode=SampleMode::Gate;warn("loop_mode="+mode);}
        auto loopStart=numeric("loop_start",start,start,end),loopEnd=numeric("loop_end",end,start,end);
        if(loopEnd<loopStart)error(tr("Проверьте границы петли","Invalid loop bounds"));
        z.loopStart=loopStart/frames;z.loopEnd=(loopEnd+1)/frames;
        z.crossfade=float(numeric("loop_crossfade",0,0,.5)*1000);
        auto direction=lower(get("direction","forward"));
        z.reverse=direction=="reverse";
        if(!z.reverse&&direction!="forward")warn("direction="+direction);
        z.gain=float(numeric("volume",0,-72,24));z.pan=float(numeric("pan",0,-100,100));
        z.tune=float(numeric("transpose",0,-48,48)+.01*numeric("tune",0,-4800,4800));
        z.velocity=float(numeric("amp_veltrack",100,0,100));layer.quadratic=true;
        z.attack=float(numeric("ampeg_attack",0,0,4)*1000);
        z.decay=float(numeric("ampeg_decay",.001,0,9)*1000);
        z.sustain=float(numeric("ampeg_sustain",100,0,100));
        z.release=float(numeric("ampeg_release",.005,0,9)*1000);
        if(values.contains("cutoff")){
            auto filter=lower(get("fil_type","lpf_2p"));
            if(filter=="lpf_2p")z.filter=SampleFilter::LowPass;
            else if(filter=="hpf_2p")z.filter=SampleFilter::HighPass;
            else if(filter=="bpf_2p")z.filter=SampleFilter::BandPass;
            else warn("fil_type="+filter);
            z.cutoff=float(numeric("cutoff",16000,20,21000));
            z.resonance=.7071f*toGain(float(numeric("resonance",0,0,24)));
        }
        auto trigger=lower(get("trigger","attack"));
        layer.releaseKey=trigger=="release";
        if(trigger!="attack"&&!layer.releaseKey){layer.muted=true;warn("trigger="+trigger+" (muted)");}
        for(auto& [key,value]:values){
            if(key=="group_label"||key=="global_label"||key=="master_label")continue;
            // Do not turn conditional articulations into a stack that fires
            // on every note. Retain the region muted for manual assignment.
            if(key.starts_with("sw_")||key.starts_with("lo")||key.starts_with("hi")||key.starts_with("on_")){
                layer.muted=true;warn(key+" (muted)");
            }else warn(key);
        }
        layer.constrain();return layer;
    }
};
}
Bank loadSfz(const Path& file,const Paths& paths,const Progress& cb){
    progress(cb,0);
    if(ext(file)!=".sfz"||!fs::is_regular_file(file))error(tr("Выберите инструмент SFZ","Select an SFZ instrument"));
    Reader input(fs::canonical(file).parent_path(),cb);
    input.read(file);
    Bank bank;
    std::map<Path,shared_ptr<Source>> cache;
    int total=int(input.entries.size()),index=0;
    for(auto& entry:input.entries){
        progress(cb,float(index)/total);
        auto prefix=entry.extract("path_prefix"),name=entry.extract("sample");
        if(name.empty()||name.mapped().empty())error(tr("У зоны нет сэмпла","A region has no sample"));
        if(name.mapped().starts_with('*')||(entry.contains("end")&&entry.at("end")=="-1")){
            input.warn("SFZ generator or silent region");++index;continue;
        }
        auto location=relativeFile(input.root,(prefix.empty()?string():prefix.mapped())+name.mapped());
        if(!supported(location)||isVideo(location))error(tr("Нужен звуковой файл · ","Expected audio · ")+utf8(location.filename()));
        auto& src=cache[location];
        if(!src)src=importMedia(location,paths,[&](float v){progress(cb,(index+v)/total);});
        bank.layers.push_back(input.convert(std::move(entry),location,src));
        ++index;
    }
    if(bank.layers.empty())error(tr("Нет зон с аудиофайлами","No playable sample regions"));
    bank.messages.assign(input.ignored.begin(),input.ignored.end());
    progress(cb,1);return bank;
}
}
