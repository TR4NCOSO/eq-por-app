#pragma once
#include "dsp.h"
#include <windows.h>
#include <string>
#include <vector>
#include <thread>
#include <memory>
namespace eq {
struct Endpoint {std::wstring id,name,containerId,instanceId,transport=L"Indisponível";bool capture=false,standard=false,communications=false,displayAudio=false;unsigned rate=0,channels=0,eqLine=0,eqPair=0;};
std::vector<Endpoint> enumerate();
struct Connections {std::array<std::wstring,Sources> input{};std::array<std::wstring,Buses> output{};bool allowInternalOnly=false;};
constexpr int SpectrumSamples=2048;
constexpr size_t MaxSystemCaptures=32;
using SystemProcesses=std::array<DWORD,MaxSystemCaptures>;
struct SpectrumFrame {int bus=-1;std::array<Stereo,SpectrumSamples> samples{};};
struct Metrics {std::array<float,Sources+Buses> peak{},reduction{};std::array<float,3> compressorLevel{-180,-180,-180},compressorReduction{};std::array<uint64_t,Sources> capturedFrames{};std::array<uint64_t,Buses> renderedFrames{};uint64_t blocks=0,underruns=0,overruns=0,discontinuities=0,runtimeDiscontinuities=0;double dspUs=0,dspP999BudgetPercent=0,dspMaxBudgetPercent=0;unsigned buffer=0,inputsMask=0,outputsMask=0,startupDiscontinuityMask=0,endpointRetries=0,recoveryFaults=0;};
class Audio {
 struct Impl;std::unique_ptr<Impl> p;
public:
 Audio();~Audio();
 bool start(const Connections&,const Settings&);void stop();bool update(const Settings&);bool running()const;bool starting()const;
 // Assign a target process tree to an existing input strip; pid 0 clears it.
 bool setProcessCapture(int strip,DWORD pid);
 void setSystemProcesses(const SystemProcesses& processes);
 HRESULT processCaptureResult(int strip) const;
 Metrics metrics();std::wstring status();
 void setSpectrumBus(int bus);bool readSpectrum(SpectrumFrame&);
 bool record(const std::wstring&,int bus);bool isRecording()const;void stopRecord();bool play(const std::wstring&);void stopPlay();
};
}
