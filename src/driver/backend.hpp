#pragma once
#include "wire.hpp"
#include <cwasio/cwASIO.h>

namespace ml::card {
struct Device {
    cwASIODriver* driver{};
    void* window{};
    Device()=default;
    Device(const Device&)=delete;
    ~Device();
    void open(const string&);
    void pump();
};
int serve(plug::Channel&,Packet&,const string&);
}
