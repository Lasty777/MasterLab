#pragma once
#include "protocol.hpp"
#include <pluginterfaces/base/ibstream.h>
#include <pluginterfaces/base/ipluginbase.h>
#include <pluginterfaces/vst/ivstaudioprocessor.h>
#include <pluginterfaces/vst/ivsteditcontroller.h>
#include <pluginterfaces/vst/ivsthostapplication.h>
#include <pluginterfaces/vst/ivstparameterchanges.h>
#include <pluginterfaces/vst/ivstevents.h>
#include <pluginterfaces/vst/ivstmidicontrollers.h>
#include <pluginterfaces/vst/ivstprocesscontext.h>
#include <pluginterfaces/vst/ivstmessage.h>
#include <pluginterfaces/gui/iplugview.h>
#include <unordered_map>
#include <variant>

namespace ml::plug::v3 {
using namespace Steinberg;
using namespace Steinberg::Vst;
inline bool same(const TUID a,const TUID b){return std::memcmp(a,b,16)==0;}
template<class T> void release(T*& obj) {if(obj){obj->release();obj=nullptr;}}
template<class T> T* query(FUnknown* obj,const TUID id) {
    void* v=nullptr;
    if(obj&&obj->queryInterface(id,&v)==kResultOk)return static_cast<T*>(v);
    return nullptr;
}
inline string text(const char16* str,size_t n=128) {
    string s;
    for(size_t i=0;i<n&&str[i];++i){
        uint32 u=str[i];
        if(u>=0xd800&&u<0xdc00&&i+1<n&&str[i+1]>=0xdc00&&str[i+1]<0xe000){
            u=((u-0xd800)<<10)+(str[++i]-0xdc00)+0x10000;
        }else if(u>=0xd800&&u<0xe000)u=0xfffd;
        if(u<128)s+=char(u);
        else if(u<2048){s+=char(192|(u>>6));s+=char(128|(u&63));}
        else {
            if(u>65535){s+=char(240|(u>>18));s+=char(128|((u>>12)&63));}
            else s+=char(224|(u>>12));
            s+=char(128|((u>>6)&63));s+=char(128|(u&63));
        }
    }
    return s;
}
#define ML_QUERY_ONE(T) \
    tresult PLUGIN_API queryInterface(const TUID id,void** obj) override { \
        if(!obj)return kInvalidArgument; \
        if(same(id,T##_iid)||same(id,FUnknown_iid)){*obj=static_cast<T*>(this);addRef();return kResultOk;} \
        *obj=nullptr;return kNoInterface; }
#define ML_LOCAL(T) ML_QUERY_ONE(T) \
    uint32 PLUGIN_API addRef() override {return 1;} \
    uint32 PLUGIN_API release() override {return 1;}
#define ML_HEAP(T) ML_QUERY_ONE(T) \
    std::atomic<uint32> refs{1}; \
    uint32 PLUGIN_API addRef() override {return ++refs;} \
    uint32 PLUGIN_API release() override {auto n=--refs;if(!n)delete this;return n;}

struct Stream final:IBStream {
    vector<uint8_t> bytes;
    int64 cursor{};
    ML_LOCAL(IBStream)
    tresult PLUGIN_API read(void* data,int32 count,int32* done) override {
        if(count<0||(!data&&count))return kInvalidArgument;
        int n=int(clamp<int64>(int64(bytes.size())-cursor,0,count));
        if(n)std::memcpy(data,bytes.data()+cursor,n);
        cursor+=n;if(done)*done=n;
        return (n==count||(done&&n>0))?kResultOk:kResultFalse;
    }
    tresult PLUGIN_API write(void* data,int32 count,int32* done) override {
        if(count<0||(!data&&count)||cursor+count>maxState)return kInvalidArgument;
        if(cursor+count>int64(bytes.size()))bytes.resize(size_t(cursor+count));
        if(count)std::memcpy(bytes.data()+cursor,data,count);
        cursor+=count;if(done)*done=count;return kResultOk;
    }
    tresult PLUGIN_API seek(int64 pos,int32 mode,int64* result) override {
        if(pos>maxState||pos<-maxState)return kInvalidArgument;
        if(mode==kIBSeekCur)pos+=cursor;else if(mode==kIBSeekEnd)pos+=int64(bytes.size());
        if(pos<0||pos>maxState)return kInvalidArgument;
        cursor=pos;if(result)*result=cursor;return kResultOk;
    }
    tresult PLUGIN_API tell(int64* out) override {if(!out)return kInvalidArgument;*out=cursor;return kResultOk;}
};
struct Attrs final:IAttributeList {
    using Value=std::variant<int64,double,std::u16string,vector<uint8_t>>;
    std::unordered_map<string,Value> values;
    ML_HEAP(IAttributeList)
    template<class T>T* find(AttrID key) {
        auto it=values.find(key);return it==values.end()?nullptr:std::get_if<T>(&it->second);
    }
    tresult PLUGIN_API setInt(AttrID k,int64 v) override {values[k]=v;return kResultOk;}
    tresult PLUGIN_API getInt(AttrID k,int64& v) override {
        auto* p=find<int64>(k);if(!p)return kResultFalse;v=*p;return kResultOk;
    }
    tresult PLUGIN_API setFloat(AttrID k,double v) override {values[k]=v;return kResultOk;}
    tresult PLUGIN_API getFloat(AttrID k,double& v) override {
        auto* p=find<double>(k);if(!p)return kResultFalse;v=*p;return kResultOk;
    }
    tresult PLUGIN_API setString(AttrID k,const TChar* v) override {values[k]=std::u16string(v);return kResultOk;}
    tresult PLUGIN_API getString(AttrID k,TChar* v,uint32 n) override {
        auto* p=find<std::u16string>(k);if(!p||n<2||!v)return kResultFalse;
        auto size=std::min(p->size(),size_t(n/2-1));std::copy_n(p->data(),size,v);v[size]=0;return kResultOk;
    }
    tresult PLUGIN_API setBinary(AttrID k,const void* ptr,uint32 n) override {
        auto p=static_cast<const uint8_t*>(ptr);values[k]=vector<uint8_t>(p,p+n);return kResultOk;
    }
    tresult PLUGIN_API getBinary(AttrID k,const void*& ptr,uint32& n) override {
        auto* p=find<vector<uint8_t>>(k);if(!p)return kResultFalse;ptr=p->data();n=uint32(p->size());return kResultOk;
    }
};
struct Message final:IMessage {
    string id;
    Attrs* attrs=new Attrs();
    ~Message(){attrs->release();}
    ML_HEAP(IMessage)
    FIDString PLUGIN_API getMessageID() override {return id.c_str();}
    void PLUGIN_API setMessageID(FIDString name) override {id=name?name:"";}
    IAttributeList* PLUGIN_API getAttributes() override {return attrs;}
};
struct Queue final:IParamValueQueue {
    ParamID id{};
    int count{};
    struct Point{int offset;double value;};
    std::array<Point,16> points{};
    ML_LOCAL(IParamValueQueue)
    ParamID PLUGIN_API getParameterId() override{return id;}
    int32 PLUGIN_API getPointCount() override{return count;}
    tresult PLUGIN_API getPoint(int32 index,int32& off,ParamValue& value) override{
        if(index<0||index>=count)return kInvalidArgument;
        off=points[index].offset;value=points[index].value;return kResultOk;
    }
    tresult PLUGIN_API addPoint(int32 off,ParamValue value,int32& index) override{
        index=count;
        while(index>0&&points[index-1].offset>off)--index;
        if(index&&points[index-1].offset==off)--index;
        else if(count<int(points.size())){
            std::move_backward(points.begin()+index,points.begin()+count,points.begin()+count+1);
            ++count;
        }else if(index==count)--index;
        points[index]={off,value};return kResultOk;
    }
};
struct Changes final:IParameterChanges {
    int count{};
    std::array<Queue,512> list;
    ML_LOCAL(IParameterChanges)
    int32 PLUGIN_API getParameterCount() override{return count;}
    IParamValueQueue* PLUGIN_API getParameterData(int32 i) override{return i>=0&&i<count?&list[i]:nullptr;}
    IParamValueQueue* PLUGIN_API addParameterData(const ParamID& id,int32& index) override {
        for(int i=0;i<count;++i)if(list[i].id==id){index=i;return &list[i];}
        if(count>=int(list.size()))return nullptr;
        index=count++;list[index].id=id;list[index].count=0;return &list[index];
    }
    void add(ParamID id,double value,int offset=0){
        int32 i{};
        if(auto* q=addParameterData(id,i))q->addPoint(offset,value,i);
    }
};
struct Events final:IEventList {
    std::array<Event,maxEvents*4> items{};
    int count{};
    ML_LOCAL(IEventList)
    int32 PLUGIN_API getEventCount() override{return count;}
    tresult PLUGIN_API getEvent(int32 i,Event& out) override{
        if(i<0||i>=count)return kInvalidArgument;
        out=items[i];return kResultOk;
    }
    tresult PLUGIN_API addEvent(Event& e) override{
        if(count==int(items.size()))return kResultFalse;
        items[count++]=e;return kResultOk;
    }
};
// Single producer/single consumer. The processor thread never acquires the editor lock.
struct ParameterPipe {
    struct Update{ParamID id;double value;};
    std::array<Update,4096> items{};
    std::atomic<uint32_t> head{},tail{};
    void push(ParamID id,double v){
        auto h=head.load(std::memory_order_relaxed),next=(h+1)&4095u;
        if(next==tail.load(std::memory_order_acquire))return;
        items[h]={id,v};head.store(next,std::memory_order_release);
    }
    template<class F> void drain(F f) {
        auto t=tail.load(std::memory_order_relaxed),h=head.load(std::memory_order_acquire);
        while(t!=h){f(items[t].id,items[t].value);t=(t+1)&4095u;}
        tail.store(t,std::memory_order_release);
    }
};
}
