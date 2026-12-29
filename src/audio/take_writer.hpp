#pragma once
#include "common.hpp"
namespace ml {
// For live capture only. The file is created exclusively, with a header
// that remains readable from the latest checkpoint if capture is interrupted.
class TakeWriter {
    Path file;
    int rate{},channels{};
    uint64_t frames{},saved{};
    FILE* out{};
    void checkpoint();
public:
    using Header=std::array<uint8_t,80>;
    static Header header(int rate,int channels,uint64_t count,bool forceRF64=false);
    TakeWriter(const Path&,int rate,bool mono);
    ~TakeWriter();
    TakeWriter(const TakeWriter&)=delete;
    void write(std::span<const Frame>);
    void finish();
};
}
