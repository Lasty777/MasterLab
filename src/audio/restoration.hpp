#pragma once
#include "render.hpp"

namespace ml {
enum class RepairKind {Band,Noise,Click,Hum,DC,Clip};
enum class RepairChannel {Stereo,Left,Right,Mid,Side};
struct NoisePrint {
    double start{},end{};
    int rate{},fft{};
    RepairChannel channel{};
    vector<float> energy;
};
struct RepairOptions {
    RepairKind kind{};
    RepairChannel channel{};
    double start{},end{};
    float low{},high{},feather{8},fadeMs{5};
    float gain{-24},amount{1},sensitivity{6},limit{18};
    float mains{50},bandwidth{2},clipDb{-.2f};
    int harmonics{6},fft{4096};
    shared_ptr<const NoisePrint> profile;
    bool operator==(const RepairOptions&)const=default;
    bool spectral()const{return kind==RepairKind::Band||kind==RepairKind::Noise;}
    bool learned()const{return profile&&profile->channel==channel&&profile->fft==fft;}
};
struct SpectrumImage {
    double start{},end{};
    float high{};
    int width{},height{};
    vector<float> db;
    float frequency(float y)const;
    float row(float frequency)const;
};
struct RepairPreview {
    shared_ptr<Source> before,after;
    double start{},end{};
};
SpectrumImage analyzeSpectrum(const Clip&,double start,double end,RepairChannel channel,int width,int height,const Progress& cb={});
shared_ptr<const NoisePrint> learnNoise(const Clip&,RepairOptions,const Progress& cb={});
Clip restoreAudio(const Clip&,RepairOptions,const Paths&,const Path& folder,const Progress& cb={});
RepairPreview previewRepair(const Clip&,RepairOptions,const Progress& cb={});
}
