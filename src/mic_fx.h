#pragma once
#include <array>

namespace eq {
enum MicParam : int {
 NoiseFloor, NoiseReduction, ExpandRatio, GateAttack, GateHold, GateRelease,
 CompThreshold, CompAttack, CompRelease, CompKnee, CompMakeup, Highpass,
 Lowpass, DeessFrequency, DeessThreshold, DeessAmount, Saturation, MicMix,
 MicParamCount
};
inline constexpr std::array<float, MicParamCount> MicDefaults{
 -55.f,0.f,2.f,5.f,80.f,120.f,-18.f,10.f,100.f,6.f,0.f,0.f,0.f,6000.f,-30.f,0.f,0.f,100.f
};
inline constexpr std::array<float, MicParamCount> MicMin{
 -90.f,0.f,1.f,.1f,0.f,5.f,-60.f,.1f,5.f,0.f,0.f,0.f,0.f,2000.f,-60.f,0.f,0.f,0.f
};
inline constexpr std::array<float, MicParamCount> MicMax{
 -10.f,30.f,10.f,100.f,1000.f,2000.f,0.f,200.f,3000.f,24.f,24.f,400.f,22000.f,12000.f,0.f,18.f,100.f,100.f
};
}
