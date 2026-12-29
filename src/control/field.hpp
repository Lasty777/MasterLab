#pragma once
#include "protocol.hpp"
#include "audio/field_scan.hpp"
namespace ml::ctl {
J fieldReport(const FieldReport&,double start);
J localPeak(const LocalPeak&);
}
