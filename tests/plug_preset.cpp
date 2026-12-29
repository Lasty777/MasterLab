#include "check.hpp"
#include "plug_preset.hpp"
#include "control/session.hpp"
#include <SDL3/SDL.h>
using namespace ml;
using namespace ml::plug;
static void roundtrip(const Path& program,const Path& file,const Path& root){
    auto info=Bridge::inspect(program,file).at(0);
    auto src=Bridge::create(program,info,44100);
    CHECK(src->set(0,.28125f));
    for(auto suffix:vector<string>{".mlfx",info.kind==Kind::Vst3?".vstpreset":".fxp"}){
        auto preset=root/path("Тест"+suffix);
        savePluginPreset(preset,info,*src);
        auto bytes=readText(preset);CHECK(bytes.size()>30);
        auto data=loadPluginPreset(preset,info);
        if(suffix==".vstpreset"){
            CHECK(bytes.substr(8,32)=="54FBA200542A02FE4608C71732046460");
            CHECK(bytes.substr(0,8)==string("VST3\x01\0\0\0",8)&&bytes.find("Comp")!=string::npos);
            CHECK(bytes.find("List")>=56);
        }else if(suffix==".fxp"){
            CHECK(bytes.starts_with("CcnK"));
            CHECK(bytes.substr(8,4)==(file.filename().string().starts_with("fixture_chunks")?"FPCh":"FxCk"));
            CHECK(bytes.size()==(bytes[9]=='P'?64:60));
            if(bytes[9]=='P')CHECK(data->front()==2&&data->size()==5);
            else CHECK(bytes.substr(56)==string("\x3e\x90\0\0",4));
        }
        auto dest=Bridge::create(program,info,48000,*data);
        auto params=dest->parameters(0);
        CHECK(!params.empty()&&std::abs(params[0].value-.28125f)<.00001f);
        auto other=info;other.uid[0]=other.uid[0]=='b'?'f':'b';
        bool denied=false;try{decodePreset(other,bytes,suffix);}catch(const Error&){denied=true;}CHECK(denied);
        for(size_t len=0;len<bytes.size();++len){
            denied=false;try{decodePreset(info,string_view(bytes).substr(0,len),suffix);}catch(const Error&){denied=true;}
            CHECK(denied);
        }
        using namespace ml::ctl;
        Context env;env.version="test";env.access=Access::Files;env.folder=root;env.paths.binary=program;
        Project doc;doc.master.fx.clear();
        auto& m=doc.master.fx.emplace_back(Fx::Plugin);m.info=info;
        m.plugin=Bridge::create(program,info,48000);
        J edit={{"action","apply"},{"version","test"},{"ops",J::array({J{{"op","effect.preset"},{"device",uid(m.id)},
            {"file",utf8(preset.filename())}}})}};
        auto commit=run(doc,env,edit);
        CHECK(commit.project&&commit.project->master.fx.size()==1);
        auto fresh=commit.project->master.fx.front().plugin;
        CHECK(fresh!=m.plugin&&std::abs(fresh->parameters(0).at(0).value-.28125f)<.001f);
        CHECK(std::abs(m.plugin->parameters(0).at(0).value-.5f)<.001f);
        bool invalid=false;edit["ops"][0]["file"]="../Test.fxp";
        try{run(doc,env,edit);}catch(const Fault&){invalid=true;}
        CHECK(invalid);
        std::cout<<utf8(file.filename())<<" "<<suffix<<" "<<bytes.size()<<" bytes OK\n";
    }
    if(info.kind==Kind::Vst3){
        State only{0xff,0xff,0xff,0xff,1,0,0,0,0,0,0,0};
        auto fallback=encodePreset(info,only,".mlfx");
        CHECK(decodePreset(info,fallback,".mlfx")==only);
        bool reject=false;
        try{encodePreset(info,only,".vstpreset");}catch(const Error&){reject=true;}CHECK(reject);
        State data{2,0,0,0,65,66,67,68,69};
        auto bytes=encodePreset(info,data,".vstpreset");
        CHECK(bytes.substr(48,5)=="ABCDE");
        CHECK(decodePreset(info,bytes,".vstpreset")==data);
        auto bad=bytes;bad[47]=char(255);reject=false;
        try{decodePreset(info,bad,".vstpreset");}catch(const Error&){reject=true;}CHECK(reject);
        bad=bytes;bad[53+8+20+4]=48;reject=false;
        try{decodePreset(info,bad,".vstpreset");}catch(const Error&){reject=true;}CHECK(reject);
    }
}
int main(int argc,char** argv)try{
    TestArea temp;
    auto bin=path(SDL_GetBasePath());
    CHECK(argc>=3);
    for(int i=1;i<argc;++i){
        auto item=path(argv[i]);
        roundtrip(bin,item.has_parent_path()?fs::absolute(item):bin/item,temp.dir);
    }
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
