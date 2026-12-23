#include "../src/dsp.h"
#include <cmath>
#include <iostream>
#include <string>
#include <chrono>

using namespace eq;
static void require(bool ok,const char* what){if(!ok){std::cerr<<"FAIL "<<what<<'\n';std::exit(1);}}
using Input=std::array<std::array<Stereo,Block>,Sources>;
using Output=std::array<std::array<Stereo,Block>,Buses>;
static float energy(const Output& o,int bus=4){double e=0;for(auto x:o[bus])e+=x.l*x.l+x.r*x.r;return float(e/Block);}
static void route(Settings& s){for(int i=0;i<Sources;i++){s.source[i].send[4]=true;s.source[i].db=0;s.source[i].preamp=0;s.source[i].graphic=false;s.source[i].parametric=false;s.source[i].ceiling=0;}for(auto& b:s.bus){b.ceiling=0;b.graphic=false;b.parametric=false;}}
static void process(Dsp& d,const Input& in,Output& out,const Settings& s){d.process(in,out,Block,s);}
static void configure(Settings& s,int param,float value,int mic=0){s.source[mic].mic[param]=value;}
static float runTone(Settings s,float hz,float level=.1f,int mic=0){route(s);Input in{};Output out{};Dsp d;for(int b=0;b<12;b++){for(int n=0;n<Block;n++){float a=level*std::sin(6.28318530718f*hz*(b*Block+n)/Rate);in[mic][n]={a,a};}process(d,in,out,s);}return energy(out);}
int main(){
 require(MicParamCount==18,"parameter count");
 // Below-floor broadband-like low-level tone: explicit attenuation is bounded and non-AI.
 Settings base{};route(base);Input in{};Output out{};for(int n=0;n<Block;n++){float a=.0007f*std::sin(6.28318530718f*440*n/Rate);in[0][n]={a,a};}
 Dsp a,b;process(a,in,out,base);float quiet=energy(out);Settings reduced=base;configure(reduced,NoiseReduction,24);Output out2{};process(b,in,out2,reduced);require(energy(out2)<quiet*.2f,"quiet noise reduction");
 // Compressor acts above its threshold and honors the existing ratio setting.
 Settings comp{};route(comp);comp.source[0].compressor=6;configure(comp,CompThreshold,-30);configure(comp,CompKnee,0);float compEnergy=runTone(comp,500,.5f);require(compEnergy<runTone(Settings{},500,.5f)*.35f,"compressor threshold and ratio");
 Settings quietVoice{};
 quietVoice.source[0].compressor=3;
 const float uncompressed=runTone(Settings{},500,.03f);
 require(std::fabs(runTone(quietVoice,500,.03f)-uncompressed)<1e-7f,"quiet signal stays unchanged below the default threshold");
 configure(quietVoice,CompThreshold,-45);
 require(runTone(quietVoice,500,.03f)<uncompressed*.6f,"lower threshold compresses a quiet microphone");
 quietVoice.source[0].compressor=1;
 configure(quietVoice,CompMakeup,12);
 require(std::fabs(runTone(quietVoice,500,.03f)-uncompressed)<1e-7f,"compressor off also disables makeup gain");
 // High and low cuts attenuate the intended bands.
 Settings hp{};route(hp);configure(hp,Highpass,400);require(runTone(hp,100)<runTone(Settings{},100)*.2f,"highpass response");
 Settings lp{};route(lp);configure(lp,Lowpass,1000);require(runTone(lp,8000)<runTone(Settings{},8000)*.1f,"lowpass response");
 // De-esser attenuates high-frequency content more than low-frequency content.
 Settings de{};route(de);configure(de,DeessThreshold,-60);configure(de,DeessAmount,18);float hi=runTone(de,7000,.2f),lo=runTone(de,300,.2f);require(hi<lo*.5f,"deesser high band");
 // Wet=0 exactly retains the unprocessed mic signal. Bypass also disables mic FX.
 Settings plain{};plain.source[0].bypass=true;Settings dry{};route(dry);configure(dry,Highpass,400);configure(dry,MicMix,0);require(std::fabs(runTone(dry,100)-runTone(plain,100))<1e-7f,"wet zero dry");
 dry.source[0].bypass=true;configure(dry,MicMix,100);require(std::fabs(runTone(dry,100)-runTone(plain,100))<1e-7f,"bypass");
 // Gate closes after hold and recovers smoothly; independent channel state.
 Settings gate{};route(gate);gate.source[0].gate=-35;configure(gate,GateHold,0);configure(gate,GateRelease,5);Input g{};Output go{};Dsp gd;for(int k=0;k<8;k++){for(int n=0;n<Block;n++)g[0][n]={.2f,.2f};process(gd,g,go,gate);}for(auto& x:g[0])x={.00001f,.00001f};for(int k=0;k<8;k++)process(gd,g,go,gate);require(energy(go)<1e-7f,"gate release");
 Settings hold=gate;configure(hold,GateHold,200);Dsp hd;Output ho{};for(int k=0;k<8;k++){for(int n=0;n<Block;n++)g[0][n]={.2f,.2f};process(hd,g,ho,hold);}for(auto& x:g[0])x={.01f,.01f};for(int k=0;k<2;k++)process(hd,g,ho,hold);float held=energy(ho);require(held>1e-5f,"gate hold preserves level");
 // Non-mic source processing ignores mic parameters.
 Settings independent{};route(independent);configure(independent,Lowpass,500);Input si{};Output so{};for(int n=0;n<Block;n++){float v=.1f*std::sin(6.2831853f*8000*n/Rate);si[3][n]={v,v};}Dsp id;process(id,si,so,independent);float sourceEnergy=energy(so);Settings neutral{};route(neutral);Dsp nd;Output no{};process(nd,si,no,neutral);require(std::fabs(sourceEnergy-energy(no))<1e-9f,"non-mic independence");
 // Stress unusual finite samples and bound all output values.
 Settings stress{};route(stress);for(int k=0;k<MicParamCount;k++)configure(stress,k,MicMax[k]);Input xi{};Output xo{};for(int n=0;n<Block;n++)xi[0][n]={n%2?1e10f:-1e10f,n%3?NAN:1e10f};Dsp xd;process(xd,xi,xo,stress);for(auto x:xo[4])require(std::isfinite(x.l)&&std::isfinite(x.r),"finite stress output");
 // Deterministic workload timing, reported for comparison only (not a hardware limit).
 Settings load{};route(load);for(int i=0;i<3;i++){load.source[i].compressor=3;auto& m=load.source[i].mic;m[NoiseReduction]=20;m[ExpandRatio]=3;m[CompThreshold]=-24;m[CompKnee]=6;m[Highpass]=80;m[Lowpass]=16000;m[DeessAmount]=6;m[Saturation]=15;m[MicMix]=100;}Input li{};Output loadOutput{};for(int c=0;c<Sources;c++)for(int n=0;n<Block;n++){float v=.1f*std::sin(6.2831853f*(200+c*300)*n/Rate);li[c][n]={v,v};}Dsp ld;auto t0=std::chrono::steady_clock::now();for(int k=0;k<1000;k++)process(ld,li,loadOutput,load);auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count();std::cout<<"workload 3 mic FX + 8 sources + 5 buses: 1000 blocks in "<<ms<<" ms (offline; not a device benchmark)\n";
 std::cout<<"PASS mic DSP offline cases\n";
}
