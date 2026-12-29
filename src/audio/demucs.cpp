#include "demucs.hpp"
#include <SDL3/SDL.h>
#include <onnxruntime/onnxruntime_c_api.h>
#include <signalsmith-linear/fft.h>

namespace ml {
namespace {
Path libraryPath(const Paths& paths){
#ifdef _WIN32
    return paths.binary/"modules"/"onnxruntime.dll";
#elif defined(__APPLE__)
    return (paths.binary/".."/"Frameworks"/"libonnxruntime.dylib").lexically_normal();
#else
    return paths.binary/"modules"/"libonnxruntime.so";
#endif
}
Path weights(const Paths& paths){
    auto file="htdemucs6-fft.onnx";
#ifdef __APPLE__
    return paths.assets/"modules"/file;
#else
    return paths.binary/"modules"/file;
#endif
}
const OrtApi* runtime(const Paths& paths){
    // Load only after an explicit separation command. The rest of the studio
    // remains fully usable when the optional neural module isn't installed.
    static const OrtApi* api=[&]{
        auto filename=libraryPath(paths);
        auto* library=SDL_LoadObject(utf8(filename).c_str());
        if(!library)throw Error(string(tr("Не удалось запустить модуль разделения. ","Could not load the separation module. "))+SDL_GetError());
        auto get=reinterpret_cast<decltype(&OrtGetApiBase)>(SDL_LoadFunction(library,"OrtGetApiBase"));
        auto* result=get?get()->GetApi(ORT_API_VERSION):nullptr;
        if(!result){SDL_UnloadObject(library);throw Error(tr("Несовместимая версия ONNX Runtime","Incompatible ONNX Runtime version"));}
        return result;
    }();
    return api;
}
}
bool modelInstalled(const Paths& paths){
    std::error_code ec;
    return fs::is_regular_file(libraryPath(paths),ec)&&fs::file_size(weights(paths),ec)==55701548;
}
struct Demucs::State {
    const OrtApi* api{};
    OrtEnv* env{};
    OrtSessionOptions* options{};
    OrtSession* session{};
    OrtMemoryInfo* memory{};
    OrtValue* in{};
    OrtValue* out{};
    OrtValue* specIn{};
    OrtValue* specOut{};
    static constexpr int bins=2048,n=4096,hop=1024,columns=336,offset=1536,plane=bins*columns;
    vector<float> input,result,spectrum,estimate;
    signalsmith::linear::Pow2FFT<float> fft{n};
    std::array<std::complex<float>,n> wave{},complex{};
    std::array<float,n> window{};
    void forward(){
        for(int channel=0;channel<2;++channel){
            auto* audio=input.data()+channel*segment;
            auto* re=spectrum.data()+2*channel*plane;
            auto* im=re+plane;
            for(int t=0;t<columns;++t){
                for(int i=0;i<n;++i){
                    int j=t*hop-offset+i;
                    if(j<0)j=-j;
                    if(j>=segment)j=segment*2-2-j;
                    wave[i]={audio[j]*window[i],0.f};
                }
                fft.fft(wave.data(),complex.data());
                for(int k=0;k<bins;++k){
                    re[k*columns+t]=complex[k].real();
                    im[k*columns+t]=complex[k].imag();
                }
            }
        }
    }
    void inverse(){
        for(int channel=0;channel<12;++channel){
            auto* audio=result.data()+channel*segment;
            auto* re=estimate.data()+2*channel*plane;
            auto* im=re+plane;
            for(int t=0;t<columns;++t){
                complex[0]={re[t],0.f};
                for(int k=1;k<bins;++k){
                    auto z=std::complex<float>{re[k*columns+t],im[k*columns+t]};
                    complex[k]=z;complex[n-k]=std::conj(z);
                }
                complex[bins]={};
                fft.ifft(complex.data(),wave.data());
                int pos=t*hop-offset;
                // Four Hann windows per period give a constant squared sum of 1.5.
                for(int i=std::max(0,-pos);i<std::min(n,segment-pos);++i)
                    audio[i+pos]+=wave[i].real()*window[i]*(2.f/3);
            }
        }
    }
    ~State(){
        if(!api)return;
        if(in)api->ReleaseValue(in);
        if(out)api->ReleaseValue(out);
        if(specIn)api->ReleaseValue(specIn);
        if(specOut)api->ReleaseValue(specOut);
        if(memory)api->ReleaseMemoryInfo(memory);
        if(session)api->ReleaseSession(session);
        if(options)api->ReleaseSessionOptions(options);
        if(env)api->ReleaseEnv(env);
    }
    void check(OrtStatus* status){
        if(!status)return;
        string why=api->GetErrorMessage(status);
        api->ReleaseStatus(status);
        throw Error("Demucs · "+why);
    }
    void init(const Paths& paths,int threads){
        if(!modelInstalled(paths))throw Error(tr("Установите компонент разделения Demucs","Install the Demucs component"));
        api=runtime(paths);
        check(api->CreateEnv(ORT_LOGGING_LEVEL_ERROR,"MasterLab",&env));
        check(api->DisableTelemetryEvents(env));
        check(api->CreateSessionOptions(&options));
        check(api->SetSessionExecutionMode(options,ORT_SEQUENTIAL));
        check(api->SetInterOpNumThreads(options,1));
        check(api->SetIntraOpNumThreads(options,clamp(threads,1,8)));
        check(api->AddSessionConfigEntry(options,"session.intra_op.allow_spinning","0"));
        check(api->CreateCpuMemoryInfo(OrtArenaAllocator,OrtMemTypeDefault,&memory));
        check(api->DisableCpuMemArena(options));
        check(api->DisableMemPattern(options));
        check(api->SetSessionGraphOptimizationLevel(options,ORT_ENABLE_EXTENDED));
        check(api->CreateSession(env,weights(paths).c_str(),options,&session));
        constexpr int64_t shapeIn[]={1,2,segment},shapeOut[]={1,6,2,segment};
        input.resize(2*segment);result.resize(12*segment);
        spectrum.resize(4*plane);estimate.resize(24*plane);
        for(int i=0;i<n;++i)window[i]=float((.5-.5*std::cos(2*pi*i/n))/64);
        constexpr int64_t specShape[]={1,4,bins,columns},estimateShape[]={1,6,4,bins,columns};
        check(api->CreateTensorWithDataAsOrtValue(memory,spectrum.data(),spectrum.size()*sizeof(float),specShape,4,ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,&specIn));
        check(api->CreateTensorWithDataAsOrtValue(memory,estimate.data(),estimate.size()*sizeof(float),estimateShape,5,ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,&specOut));
        check(api->CreateTensorWithDataAsOrtValue(memory,input.data(),input.size()*sizeof(float),shapeIn,3,ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,&in));
        check(api->CreateTensorWithDataAsOrtValue(memory,result.data(),result.size()*sizeof(float),shapeOut,4,ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,&out));
    }
};
Demucs::Demucs(const Paths& paths,int threads):p(std::make_unique<State>()){p->init(paths,threads);}
Demucs::~Demucs()=default;
void Demucs::process(std::span<const Frame> audio){
    size_t use=std::min<size_t>(segment,audio.size());
    for(size_t i=0;i<use;++i){p->input[i]=audio[i].l;p->input[i+segment]=audio[i].r;}
    if(use<segment){
        std::fill(p->input.begin()+use,p->input.begin()+segment,0.f);
        std::fill(p->input.begin()+segment+use,p->input.end(),0.f);
    }
    p->forward();
    const char* ins[]={"mix","/Reshape_2_output_0"};
    const char* outs[]={"/Add_3_output_0","/Add_4_output_0"};
    const OrtValue* feed[]={p->in,p->specIn};
    OrtValue* results[]={p->specOut,p->out};
    p->check(p->api->Run(p->session,nullptr,ins,feed,2,outs,2,results));
    p->inverse();
}
Frame Demucs::get(int part,int i)const{
    const auto* l=p->result.data()+2*part*segment;
    return {finite(l[i]),finite(l[i+segment])};
}
}
