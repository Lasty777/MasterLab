// Optional external test with the unmodified Latency and Parameters examples from DPF.
// Pass binary files or VST3 bundles on the command line.
#include "check.hpp"
#include "host/protocol.hpp"
#include "plug_preset.hpp"
#include <SDL3/SDL.h>
using namespace ml;
using namespace ml::plug;
int main(int argc,char** argv){
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(),"MASTERLAB_TEST_HIDDEN","1",true);
    auto dir=path(SDL_GetBasePath());
    int failures=0;
    for(int i=1;i<argc;++i)try{
        auto file=fs::absolute(path(argv[i]));
        std::cout<<"Testing "<<utf8(file)<<std::endl;
        auto found=Bridge::inspect(dir,file);
        CHECK(!found.empty());
        auto info=found.front();
        auto fx=Bridge::create(dir,info,48000);
        CHECK(fx->healthy());
        std::cout<<info.name<<" "<<info.label()<<" "<<info.bits<<"-bit latency="<<fx->latency()<<" params="<<fx->parameterCount()<<" editor="<<fx->hasEditor()<<std::endl;
        auto params=fx->parameters(0);
        CHECK(!params.empty());
        auto editable=std::find_if(params.begin(),params.end(),[](auto& p){return !(p.flags&1);});
        CHECK(editable!=params.end());
        auto param=editable->index;
        std::cout<<"  "<<str(editable->name)<<" "<<editable->value<<std::endl;
        if(info.name.find("Parameters")!=string::npos){
            CHECK(fx->hasEditor());CHECK(fx->openEditor());CHECK(fx->editorOpen());SDL_Delay(100);CHECK(fx->closeEditor());
        }
        bool latency=info.name.find("Latency")!=string::npos;
        if(latency)CHECK(fx->set(param,0));
        MidiBuffer notes;Frame audio[512]{};
        for(int j=0;j<4;++j){
            std::fill_n(audio,512,Frame{.1f,.1f});
            CHECK(fx->process(audio,512,j*512,120,notes,false));
        }
        if(latency)SDL_Delay(200);
        std::cout<<"  Signal "<<audio[0].l<<","<<audio[0].r<<" latency="<<fx->latency()<<std::endl;
        if(latency){CHECK(std::abs(audio[0].l-.1f)<.00001f);CHECK(fx->latency()==0);}
        auto state=fx->save();CHECK(!state.empty());
        auto roundtrip=[&](string suffix){
            int32_t version=0;
            auto preset=fx->save(suffix==".fxp",&version);
            auto bytes=encodePreset(info,preset,suffix,"Preset",version);
            auto parsed=decodePreset(info,bytes,suffix);
            auto loaded=Bridge::create(dir,info,48000,parsed);
            CHECK(loaded&&loaded->healthy());
            auto source=fx->parameters(param).at(0);
            auto restored=loaded->parameters(param).at(0);
            CHECK(source.id==restored.id&&std::abs(source.value-restored.value)<.0001f);
            std::cout<<"  Preset roundtrip "<<suffix<<" OK\n";
        };
        roundtrip(".mlfx");
        if(info.kind==Kind::Vst2)roundtrip(".fxp");
        else if(state.size()>4&&state[0]!=255)roundtrip(".vstpreset");
        auto copy=Bridge::create(dir,info,48000,state);
        CHECK(copy->prepare(48000,true));
        std::fill_n(audio,512,Frame{.1f,.1f});
        CHECK(copy->process(audio,512,0,120,notes,true));
        if(latency){CHECK(std::abs(audio[0].l-.1f)<.00001f);CHECK(fx->latency()==0);}
        std::cout<<"  Roundtrip and offline OK"<<std::endl;
    }catch(const std::exception& e){std::cerr<<"Failure: "<<e.what()<<std::endl;++failures;}
    return failures||argc==1;
}
