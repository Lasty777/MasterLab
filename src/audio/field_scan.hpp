#pragma once
#include "analyzer.hpp"
#include "imaging.hpp"
namespace ml {
inline constexpr std::array<int,10> phaseEdges={20,60,120,240,480,950,1900,3800,7600,20000};
struct FieldReport {
    using Stats=StereoMeter::Stats;
    struct Peak:LocalPeak {
        double seconds{};
        float maximum{-160};
    };
    struct Slice {
        Stats value;
        double begin{},end{};
    };
    int rate{},fftSize{};
    int64_t windows{};
    Stats total;
    std::array<Stats,phaseEdges.size()-1> bands{};
    vector<Peak> peaks;
    vector<Slice> events;
    double negativeSeconds{};
};
// Streaming integration of L/R cross-power and the time of each prominent tone.
// Memory use does not depend on the duration of the file.
class FieldScan {
    struct Data;
    std::unique_ptr<Data> data;
public:
    explicit FieldScan(int sampleRate);
    ~FieldScan();
    void add(std::span<const Frame>);
    shared_ptr<const FieldReport> finish();
};
}
