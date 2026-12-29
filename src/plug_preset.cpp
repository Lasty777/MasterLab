#include "plug_preset.hpp"

namespace ml::plug {
namespace {
static_assert(std::endian::native==std::endian::little);
void valid(bool ok){
    if(!ok)throw Error(tr("Повреждённый или неподдерживаемый пресет","Damaged or unsupported preset"));
}
void identity(bool ok){
    if(!ok)throw Error(tr("Пресет предназначен для другого плагина","This preset belongs to a different plug-in"));
}
void append(string& s,uint64_t x,int n=4,bool big=false){
    for(int i=0;i<n;++i)s.push_back(char((x>>(8*(big?n-i-1:i)))&255u));
}
uint64_t get(string_view s,size_t at,int n=4,bool big=false){
    valid(at<=s.size()&&size_t(n)<=s.size()-at);
    uint64_t x=0;
    for(int i=0;i<n;++i)x=(x<<8)|uint8_t(s[at+(big?i:n-1-i)]);
    return x;
}
string uid(const Info& plugin){
    auto id=standardId(plugin);
    valid(id.size()==(plugin.kind==Kind::Vst3?32u:8u));
    for(auto& c:id){
        valid((c>='0'&&c<='9')||(c>='a'&&c<='f'));
        if(c>='a')c=char(c-'a'+'A');
    }
    return id;
}
string vst3(const Info& p,string_view state){
    identity(p.kind==Kind::Vst3);
    auto n=get(state,0);
    if(n==0xffffffffu||!n)
        throw Error(tr("Плагин вернул только значения ручек. Сохраните в MLFX.","Only parameter values are available. Save as MLFX."));
    valid(n<=state.size()-4);
    uint64_t m=state.size()-4-n;
    string s="VST3";append(s,1);s+=uid(p);append(s,48+n+m,8);
    s+=state.substr(4);
    s+="List";append(s,m?2:1);
    s+="Comp";append(s,48,8);append(s,n,8);
    if(m){s+="Cont";append(s,48+n,8);append(s,m,8);}
    return s;
}
string readVst3(const Info& p,string_view file){
    identity(p.kind==Kind::Vst3);
    valid(file.size()>=76&&file.starts_with("VST3")&&get(file,4)==1);
    identity(lower(string(file.substr(8,32)))==standardId(p));
    auto index=get(file,40,8);
    valid(index>=48&&index<=file.size()-8&&file.substr(index,4)=="List");
    auto count=get(file,index+4);
    valid(count>0&&count<=1024&&count<=(file.size()-index-8)/20);
    string_view processor,editor;
    bool a=false,b=false;
    for(size_t i=0;i<count;++i){
        size_t pos=index+8+i*20;
        auto key=file.substr(pos,4);
        auto at=get(file,pos+4,8),n=get(file,pos+12,8);
        valid(at>=48&&at<=index&&n<=index-at);
        if(key=="Comp"){valid(!a);a=true;processor=file.substr(at,n);}
        else if(key=="Cont"){valid(!b);b=true;editor=file.substr(at,n);}
    }
    valid(a&&!processor.empty()&&processor.size()+editor.size()+4<=maxState);
    if(!editor.empty())valid(processor.data()+processor.size()<=editor.data()||editor.data()+editor.size()<=processor.data());
    string s;append(s,processor.size());s+=processor;s+=editor;return s;
}
string legacyId(const Info& p){
    identity(p.kind==Kind::Vst2);
    auto bytes=unhex(uid(p));
    return string(reinterpret_cast<const char*>(bytes.data()),4);
}
string fxp(const Info& p,string_view state,string label,int32_t version){
    string id=legacyId(p);
    bool chunk=state[0]==2;
    if(!chunk&&state[0]==1)throw Error(tr("Нужно состояние одной программы, получен банк","Expected a single program, received a bank"));
    valid(chunk?state.size()>1:state[0]==0&&state.size()>=5&&(state.size()-5)%4==0);
    size_t count=chunk?1:(state.size()-5)/4;
    valid(count<=65536);
    string s="CcnK";
    append(s,chunk?51+state.size():48+count*4,4,true);
    s+=chunk?"FPCh":"FxCk";append(s,1,4,true);s+=id;
    append(s,uint32_t(version),4,true);append(s,count,4,true);
    for(char& c:label)if(uint8_t(c)<32||uint8_t(c)>126)c='_';
    label.resize(std::min<size_t>(27,label.size()));label.resize(28,'\0');s+=label;
    if(chunk){
        append(s,state.size()-1,4,true);s+=state.substr(1);
    }else{
        for(size_t i=0;i<count;++i){
            auto bits=uint32_t(get(state,5+i*4));
            valid(std::isfinite(std::bit_cast<float>(bits)));
            append(s,bits,4,true);
        }
    }
    return s;
}
string readFxp(const Info& p,string_view file){
    valid(file.size()>=56&&file.starts_with("CcnK"));
    auto bytes=get(file,4,4,true);
    valid(!bytes||bytes==file.size()-8);
    auto kind=file.substr(8,4);
    identity(file.substr(16,4)==legacyId(p));
    if(kind=="FPCh"){
        auto size=get(file,56,4,true);
        valid(size>0&&size+1<=maxState&&size==file.size()-60);
        string state(1,char(2));state+=file.substr(60);return state;
    }
    auto count=get(file,24,4,true);
    valid(kind=="FxCk"&&count<=65536&&count*4==file.size()-56);
    string state(1,char(0));append(state,0xffffffffu); // keep the current program
    for(size_t i=0;i<count;++i){
        auto bits=uint32_t(get(file,56+4*i,4,true));
        float n=std::bit_cast<float>(bits);
        valid(std::isfinite(n)&&n>=-.00001f&&n<=1.00001f);
        append(state,bits);
    }
    return state;
}
void checkState(const Info& p,string_view data){
    valid(!data.empty()&&data.size()<=maxState);
    if(p.kind==Kind::Vst3){
        auto n=get(data,0);
        if(n==0xffffffffu)valid(data.size()>=8&&get(data,4)*4+8==data.size());
        else valid(n>0&&n<=data.size()-4);
    }else if(data[0]==0)valid(data.size()>=5&&(data.size()-5)%4==0);
    else valid((data[0]==1||data[0]==2)&&data.size()>1);
}
}
string encodePreset(const Info& p,std::span<const uint8_t> state,string_view suffix,string label,int32_t version){
    valid(!state.empty()&&state.size()<=maxState);
    string_view data{reinterpret_cast<const char*>(state.data()),state.size()};
    checkState(p,data);
    if(suffix==".vstpreset")return vst3(p,data);
    if(suffix==".fxp")return fxp(p,data,std::move(label),version);
    valid(suffix==".mlfx");
    string s="MLFX";append(s,1);append(s,uint32_t(p.kind));
    auto add=[&](string_view part){append(s,part.size());s+=part;};
    add(uid(p));add(p.vendor);add(p.name);add(data);
    return s;
}
State decodePreset(const Info& p,string_view file,string_view suffix){
    valid(file.size()<=16u*1024*1024);
    string payload;
    if(suffix==".vstpreset")payload=readVst3(p,file);
    else if(suffix==".fxp")payload=readFxp(p,file);
    else{
        valid(suffix==".mlfx"&&file.starts_with("MLFX")&&get(file,4)==1);
        identity(get(file,8)==uint32_t(p.kind));
        size_t at=12;
        auto take=[&](size_t limit){
            auto n=get(file,at);at+=4;
            valid(n<=limit&&n<=file.size()-at);
            auto view=file.substr(at,n);at+=n;return view;
        };
        auto id=take(64),vendor=take(1024),name=take(1024);
        identity(id==uid(p)&&(p.name==name||(p.vendor==vendor&&!vendor.empty())));
        payload=take(maxState);valid(at==file.size());
    }
    checkState(p,payload);
    return {payload.begin(),payload.end()};
}
void savePluginPreset(const Path& file,const Info& p,Bridge& plugin){
    int32_t version=0;
    auto suffix=ext(file);
    auto saved=plugin.save(suffix==".fxp",&version);
    auto bytes=encodePreset(p,saved,suffix,utf8(file.stem()),version);
    saveText(file,bytes);
}
shared_ptr<const State> loadPluginPreset(const Path& file,const Info& p){
    auto bytes=readText(file,16u*1024*1024);
    return make_shared<const State>(decodePreset(p,bytes,ext(file)));
}
}
