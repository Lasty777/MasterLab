#include "field.hpp"
namespace ml::ctl {
J localPeak(const LocalPeak& p){
    return {{"hz",p.hz},{"level_dbfs",p.level},{"q",p.q},{"prominence_db",p.prominence},{"midi",p.midi()}};
}
J fieldReport(const FieldReport& field,double start){
    auto stats=[](const StereoMeter::Stats& s){
        J out={{"signal",s.valid()},{"pair",s.validPair()},{"rms_dbfs",toDb(s.rms())},
             {"left_rms_dbfs",toDb(s.rmsL())},{"right_rms_dbfs",toDb(s.rmsR())},
             {"mid_rms_dbfs",toDb(s.mid())},{"side_rms_dbfs",toDb(s.side())}};
        out["correlation"]=s.validPair()?J(s.correlation()):J(nullptr);
        out["side_percent"]=s.valid()?J(s.sidePercent()):J(nullptr);
        out["mono_change_db"]=s.valid()?J(s.monoDb()):J(nullptr);
        out["balance"]=s.valid()?J(s.balance()):J(nullptr);
        return out;
    };
    J totals=stats(field.total);
    totals["fft_size"]=field.fftSize;
    totals["windows"]=field.windows;
    totals["seconds_negative"]=field.negativeSeconds;
    totals["bands"]=J::array();
    totals["phase_events"]=J::array();
    totals["peaks"]=J::array();
    for(size_t i=0;i<field.bands.size()&&phaseEdges[i]<field.rate*.5;++i){
        auto v=stats(field.bands[i]);
        v["low_hz"]=phaseEdges[i];v["high_hz"]=std::min<double>(phaseEdges[i+1],field.rate*.5);
        totals["bands"].push_back(std::move(v));
    }
    for(auto& peak:field.peaks){
        auto v=localPeak(peak);
        v["time"]=start+peak.seconds;v["bin_peak_dbfs"]=peak.maximum;
        totals["peaks"].push_back(std::move(v));
    }
    for(auto& slice:field.events){
        auto v=stats(slice.value);
        v["from"]=start+slice.begin;v["to"]=start+slice.end;
        totals["phase_events"].push_back(std::move(v));
    }
    return totals;
}
}
