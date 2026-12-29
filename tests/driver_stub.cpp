#include "driver/backend.hpp"
#include <thread>
#include <chrono>

// A test-only eight-channel device, never installed or registered in the OS.
// Its next input block is the previous block of the corresponding output.
namespace ml::card {
namespace {
struct Loop: cwASIODriver {
    using Driver=cwASIODriver;
    cwASIODriverVtbl table{};
    cwASIOCallbacks callbacks{};
    vector<cwASIOBufferInfo> ports;
    vector<vector<float>> planar;
    std::array<vector<float>,maxPorts> previous;
    std::thread thread;
    std::atomic<bool> done{};
    int block{},attempts{};
    string model;
    static Loop& self(Driver* base){return *static_cast<Loop*>(base);}
    Loop(const string& name):model(name){
        lpVtbl=&table;
        table.init=[](Driver* base,void*)->long{return self(base).model=="missing"?0:1;};
        table.getErrorMessage=[](Driver*,char* text){std::strcpy(text,"Loopback QA");};
        table.getChannels=[](Driver* d,long* in,long* out)->long{
            *in=self(d).model=="mono"?1:8;*out=8;return ASE_OK;
        };
        table.getBufferSize=[](Driver*,long* lo,long* hi,long* preferred,long* step)->long{
            *lo=64;*hi=1024;*preferred=128;*step=-1;return ASE_OK;
        };
        table.getSampleRate=[](Driver*,double* rate)->long{*rate=48000;return ASE_OK;};
        table.controlPanel=[](Driver*)->long{return ASE_OK;};
        table.getLatencies=[](Driver* d,long* in,long* out)->long{
            *in=*out=std::max(64,self(d).block/2);return ASE_OK;
        };
        table.getChannelInfo=[](Driver* d,cwASIOChannelInfo* channel)->long{
            channel->type=self(d).model=="dsd"?ASIOSTDSDInt8NER8:ASIOSTFloat32LSB;
            std::snprintf(channel->name,sizeof channel->name,"QA %s %ld",channel->isInput?"In":"Out",channel->channel+1);
            if(self(d).model=="QA Пульт"&&channel->channel==2)
                std::strcpy(channel->name,"Канал 3");
            return ASE_OK;
        };
        table.createBuffers=[](Driver* d,cwASIOBufferInfo* ports,long count,long n,const cwASIOCallbacks* cb)->long{
            auto& loop=self(d);
            if(loop.model=="fixed"&&n!=128)return ASE_InvalidParameter;
            loop.block=int(n);
            if(!cb->asioMessage(kAsioSelectorSupported,kAsioSupportsTimeInfo,nullptr,nullptr)||
               cb->asioMessage(kAsioEngineVersion,0,nullptr,nullptr)!=2)return ASE_InvalidMode;
            loop.callbacks=*cb;
            loop.planar.resize(size_t(count)*2);
            for(int i=0;i<count;++i)for(int j=0;j<2;++j){
                auto& b=loop.planar[2*i+j];b.assign(n,0.f);ports[i].buffers[j]=b.data();
            }
            for(auto& row:loop.previous)row.assign(n,0.f);
            loop.ports.assign(ports,ports+count);
            return ASE_OK;
        };
        table.outputReady=[](Driver*)->long{return ASE_OK;};
        table.start=[](Driver* d)->long{
            auto& loop=self(d);
            if(loop.model=="unavailable")return ASE_HWMalfunction;
            loop.thread=std::thread([&loop]{loop.loop();});
            return ASE_OK;
        };
        table.stop=[](Driver* d)->long{self(d).stop();return ASE_OK;};
        table.disposeBuffers=[](Driver* d)->long{self(d).planar.clear();return ASE_OK;};
    }
    void stop(){done=true;if(thread.joinable())thread.join();}
    ~Loop(){stop();}
    void loop(){
        using Timer=std::chrono::steady_clock;
        auto at=Timer::now();
        for(int i=0;!done;++i){
            if(i==6&&model=="reset"){callbacks.asioMessage(kAsioResetRequest,0,nullptr,nullptr);break;}
            if(i==6&&model=="rate"){callbacks.sampleRateDidChange(44100);break;}
            if(i==6&&model=="disconnect")std::_Exit(8);
            int b=i&1;
            for(auto& port:ports)if(port.isInput)
                std::memcpy(port.buffers[b],previous[port.channelNum].data(),block*sizeof(float));
            cwASIOTime data{};
            if(i&1)callbacks.bufferSwitchTimeInfo(&data,b,1);else callbacks.bufferSwitch(b,1);
            for(auto& port:ports)if(!port.isInput)
                std::memcpy(previous[port.channelNum].data(),port.buffers[b],block*sizeof(float));
            at+=std::chrono::nanoseconds((1000000000LL*block)/48000);
            std::this_thread::sleep_until(at);
        }
    }
};
}
void Device::open(const string& name){driver=new Loop(name);}
Device::~Device(){delete static_cast<Loop*>(driver);}
void Device::pump(){}
}
