#pragma once
#include "common.hpp"
namespace ml {
class Demucs {
    struct State;
    std::unique_ptr<State> p;
public:
    static constexpr int segment=343980,rate=44100;
    explicit Demucs(const Paths&,int threads);
    ~Demucs();
    void process(std::span<const Frame> mix);
    Frame get(int part,int i)const;
};
}
