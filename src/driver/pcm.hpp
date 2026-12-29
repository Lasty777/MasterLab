#pragma once
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace ml::card {
// ASIO exposes a planar buffer for each channel in its own sample format.
// These delegates are resolved at open time. Packed samples need neither
// alignment nor padding at the end of the last frame.
struct Codec {
    using Read=void(*)(float*,int,const void*,int);
    using Write=void(*)(void*,const float*,int,int);
    Read read{};
    Write write{};
    int bytes{};
    template<int bytes,bool big,class U=uint32_t>
    static U load(const uint8_t* src){
        if constexpr(bytes==sizeof(U)&&big==(std::endian::native==std::endian::big)){
            U result;
            std::memcpy(&result,src,bytes);
            return result;
        }
        U out=0;
        for(int i=0;i<bytes;++i)out|=U(src[big?bytes-1-i:i])<<(8*i);
        return out;
    }
    template<int bytes,bool big,class U>
    static void store(uint8_t* dest,U v){
        if constexpr(bytes==sizeof(U)&&big==(std::endian::native==std::endian::big)){
            std::memcpy(dest,&v,bytes);return;
        }
        for(int i=0;i<bytes;++i)dest[big?bytes-1-i:i]=uint8_t(v>>(8*i));
    }
    template<int bytes,bool big,int bits>
    static Codec forType(){
        // bits == 0 denotes IEEE float, otherwise right-justified signed PCM.
        constexpr int64_t scale=int64_t(1)<<(bits?bits-1:0);
        return {
            [](float* out,int stride,const void* from,int n){
                auto* src=static_cast<const uint8_t*>(from);
                for(int i=0;i<n;++i,src+=bytes){
                    float x;
                    if constexpr(!bits&&bytes==4)x=std::bit_cast<float>(load<4,big>(src));
                    else if constexpr(!bits)x=float(std::bit_cast<double>(load<8,big,uint64_t>(src)));
                    else{
                        uint32_t v=load<bytes,big>(src);
                        int32_t sample=std::bit_cast<int32_t>(v<<(32-bits))>>(32-bits);
                        x=sample*(1.f/scale);
                    }
                    out[i*stride]=std::isfinite(x)?x:0;
                }
            },
            [](void* to,const float* in,int stride,int n){
                auto* dst=static_cast<uint8_t*>(to);
                for(int i=0;i<n;++i,dst+=bytes){
                    float x=in[i*stride];
                    x=std::isfinite(x)?std::clamp(x,-1.f,1.f):0.f;
                    if constexpr(!bits&&bytes==4)store<4,big>(dst,std::bit_cast<uint32_t>(x));
                    else if constexpr(!bits)store<8,big>(dst,std::bit_cast<uint64_t>(double(x)));
                    else{
                        auto v=std::min<int64_t>(int64_t(std::llround(double(x)*scale)),scale-1);
                        store<bytes,big>(dst,uint32_t(v));
                    }
                }
            },bytes
        };
    }
    template<bool big>
    static Codec choose(int code){
        switch(code){
            case 0:return forType<2,big,16>();
            case 1:return forType<3,big,24>();
            case 2:return forType<4,big,32>();
            case 3:return forType<4,big,0>();
            case 4:return forType<8,big,0>();
            case 8:return forType<4,big,16>();
            case 9:return forType<4,big,18>();
            case 10:return forType<4,big,20>();
            case 11:return forType<4,big,24>();
            default:return {};
        }
    }
    static Codec from(int code){return code>=16?choose<false>(code-16):choose<true>(code);}
};
}
