#pragma once
#include <array>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <type_traits>
#include "mic_fx.h"
namespace eq {
constexpr int PlayerSource=7, SystemSource=8;
constexpr int Sources=9, Buses=5, Block=256, Bands=16;
constexpr int FirstAppBus=3;
constexpr float Rate=48000.f;
inline float amp(float db){return std::pow(10.f,db/20.f);}
struct Coeff {float b0=1,b1=0,b2=0,a1=0,a2=0;};
inline Coeff filter(float hz,float db,float q,int type=0){
 hz=std::clamp(hz,10.f,Rate*.49f);q=std::clamp(q,.1f,20.f);db=std::clamp(db,-12.f,12.f);
 double w=6.283185307179586*hz/Rate,c=cos(w),s=sin(w),a=pow(10.,db/40.),al=s/(2*q);
 double b0=1+al*a,b1=-2*c,b2=1-al*a,a0=1+al/a,a1=-2*c,a2=1-al/a;
 if(type==1){b0=(1-c)/2;b1=1-c;b2=b0;a0=1+al;a1=-2*c;a2=1-al;}
 if(type==2){b0=(1+c)/2;b1=-(1+c);b2=b0;a0=1+al;a1=-2*c;a2=1-al;}
 return {float(b0/a0),float(b1/a0),float(b2/a0),float(a1/a0),float(a2/a0)};
}
struct Parametric {float hz=1000,db=0,q=1;int type=0;bool enabled=false;};
struct Strip {
 bool enabled=true,mute=false,solo=false,mono=false,bypass=false,graphic=true,parametric=false,monitor=false;
 float db=0,preamp=0,pan=0,compressor=1,gate=-80,ceiling=-1;
 std::array<bool,Buses> send{};
 std::array<float,Buses> sendDb{};
 std::array<float,10> eq{};
 std::array<Parametric,6> peq{};
 std::array<Coeff,Bands> coeff{};
 std::array<float,MicParamCount> mic=MicDefaults;
};
struct AppMonitorSettings {
 int source=-1,destination=0;
 float db=-18.f;
 int a1Mic=-1;
 int outputBus()const{return a1Mic>=0?0:destination;}
 void stop(){source=-1;a1Mic=-1;}
};
struct Settings {
 std::array<Strip,Sources> source{};
 std::array<Strip,Buses> bus{};
 int recordBus=3;
 AppMonitorSettings appMonitor;
};
static_assert(std::is_trivially_copyable_v<Settings>,"Audio parameter snapshots must not own heap storage");
inline bool hasSolo(const Settings& s){
 for(const auto& c:s.source)if(c.solo&&c.enabled)return true;
 return false;
}
inline bool routeOpen(const Strip& s,int source,int bus,bool solo){
 return s.enabled&&!s.mute&&(!solo||s.solo)&&s.send[bus]&&(source>=3||bus>=3||s.monitor);
}
inline void restrictPreviousRoutes(Settings& previous,const Settings& current){
 const bool solo=hasSolo(current);
 for(int c=0;c<Sources;c++)for(int b=0;b<Buses;b++)
  previous.source[c].send[b]&=routeOpen(current.source[c],c,b,solo);
 for(int b=0;b<Buses;b++)if(!current.bus[b].enabled||current.bus[b].mute)previous.bus[b].mute=true;
}
inline void prepare(Strip& s){
 constexpr float hz[]={31,62,125,250,500,1000,2000,4000,8000,16000};
 for(int i=0;i<10;i++)s.coeff[i]=(s.graphic&&!s.bypass&&s.eq[i]!=0)?filter(hz[i],s.eq[i],1.4f):Coeff{};
 for(int i=0;i<6;i++){auto& p=s.peq[i];s.coeff[i+10]=(s.parametric&&!s.bypass&&p.enabled)?filter(p.hz,p.db,p.q,p.type):Coeff{};}
}
inline void prepare(Settings& s){for(auto& c:s.source)prepare(c);for(auto& c:s.bus)prepare(c);}
// Single producer, single consumer. Bounded, no heap or locks on audio thread.
template<class T,size_t N> class Queue {
 std::array<T,N> data{};std::atomic<size_t> write{0},read{0};
public:
 bool push(const T& v){auto w=write.load(std::memory_order_relaxed),n=(w+1)%N;if(n==read.load(std::memory_order_acquire))return false;data[w]=v;write.store(n,std::memory_order_release);return true;}
 bool pop(T& v){auto r=read.load(std::memory_order_relaxed);if(r==write.load(std::memory_order_acquire))return false;v=data[r];read.store((r+1)%N,std::memory_order_release);return true;}
};
// Latest-value triple buffer: one control producer and one audio consumer.
// The writer never touches the reader's slot; intermediate UI updates coalesce.
template<class T> class Mailbox {
 std::array<T,3> slots{};std::atomic<unsigned> middle{2};unsigned writer=0,reader=1;
public:
 void reset(const T& value){slots.fill(value);writer=0;reader=1;middle.store(2,std::memory_order_relaxed);} // only while audio is stopped
 void publish(const T& value){slots[writer]=value;writer=middle.exchange(writer|4,std::memory_order_acq_rel)&3;}
 bool consume(T& value){if(!(middle.load(std::memory_order_acquire)&4))return false;reader=middle.exchange(reader,std::memory_order_acq_rel)&3;value=slots[reader];return true;}
};
struct Stereo {float l=0,r=0;};
using BusAudio=std::array<std::array<Stereo,Block>,Buses>;
class StereoPeakLimiter {
 float gain=1.f;
public:
 bool active()const{return gain<1.f;}
 float reduction()const{return 1.f-gain;}
 Stereo process(Stereo sample,float ceiling=1.f){
  const float peak=std::max(std::fabs(sample.l),std::fabs(sample.r));
  const float needed=peak>ceiling?ceiling/peak:1.f;
  // Share gain across channels and release it gradually between peaks.
  constexpr float release=1.f/(Rate*.060f);
  const float released=gain>.9999f?1.f:gain+(1.f-gain)*release;
  gain=std::min(needed,released);
  return {sample.l*gain,sample.r*gain};
 }
};
class AppMonitorMix {
 static constexpr std::array<float,1+Buses-FirstAppBus> regularMix{1.f};
 std::array<float,1+Buses-FirstAppBus> gain=regularMix,target=regularMix;
 StereoPeakLimiter limiter;
public:
 void select(const AppMonitorSettings& monitor,int localBus){
  target=regularMix;
  if(monitor.outputBus()!=localBus||monitor.source<FirstAppBus||monitor.source>=Buses)return;
  if(monitor.a1Mic<0)target[0]=0.f;
  target[1+monitor.source-FirstAppBus]=amp(std::clamp(monitor.db,-60.f,0.f));
 }
 bool active()const{return gain!=regularMix||target!=regularMix||limiter.active();}
 Stereo mix(const BusAudio& buses,int localBus,int frame){
  for(size_t i=0;i<gain.size();i++){
   const float delta=target[i]-gain[i];
   gain[i]=std::fabs(delta)<.0001f?target[i]:gain[i]+delta*.004f;
  }
  Stereo sample{buses[localBus][frame].l*gain[0],buses[localBus][frame].r*gain[0]};
  for(int b=FirstAppBus;b<Buses;b++){
   const float level=gain[1+b-FirstAppBus];
   sample.l+=buses[b][frame].l*level;
   sample.r+=buses[b][frame].r*level;
  }
  return limiter.process(sample);
 }
};
struct State {float z1[Bands][2]{},z2[Bands][2]{},gain=0,envelope=0;StereoPeakLimiter limiter;float micZ1[3][2]{},micZ2[3][2]{},gateGain=1,gateEnv=0,compEnv=0,deessEnv=0;int gateHold=0;};
class Dsp {
 std::array<State,Sources+Buses> state{};
 struct Cache {float gain=1,pre=1,gate=0,limit=1;std::array<float,Buses> sends{};};
 struct MicCache {Coeff hp{},lp{};float deessSplit=0,noiseFloor=0,noiseGain=1,expand=2,gateThreshold=1e-4f,gateAttack=0,gateRelease=0,compThreshold=0,compRatio=1,compAttack=0,compRelease=0,deessAttack=0,knee=0,makeup=1,deessThreshold=0,deessAmount=0,saturation=0,mix=1;};
 std::array<MicCache,3> micCache{};
 std::array<Cache,Sources+Buses> cache{};
 float processFilter(float x,int ch,const Strip& s,State& t){
  for(int k=0;k<Bands;k++){const auto& c=s.coeff[k];if(c.b0==1&&c.b1==0&&c.b2==0)continue;float y=c.b0*x+t.z1[k][ch];t.z1[k][ch]=c.b1*x-c.a1*y+t.z2[k][ch];t.z2[k][ch]=c.b2*x-c.a2*y;x=y;}return x;
 }
 static float onePole(float ms){return 1.f-std::exp(-1.f/(std::max(ms,.1f)*.001f*Rate));}
 static float runBiquad(float x,int ch,const Coeff& c,State& s,int slot){float y=c.b0*x+s.micZ1[slot][ch];s.micZ1[slot][ch]=c.b1*x-c.a1*y+s.micZ2[slot][ch];s.micZ2[slot][ch]=c.b2*x-c.a2*y;if(std::fabs(s.micZ1[slot][ch])<1e-20f)s.micZ1[slot][ch]=0;if(std::fabs(s.micZ2[slot][ch])<1e-20f)s.micZ2[slot][ch]=0;return std::fabs(y)<1e-20f?0.f:y;}
 Stereo micProcess(Stereo x,const Strip& p,int i){
  if(i>=3||p.bypass)return x;
  auto& s=state[i];const auto& c=micCache[i];Stereo dry=x;
  x.l=runBiquad(x.l,0,c.hp,s,0);x.r=runBiquad(x.r,1,c.hp,s,0);
  x.l=runBiquad(x.l,0,c.lp,s,1);x.r=runBiquad(x.r,1,c.lp,s,1);
  float mag=std::max(std::fabs(x.l),std::fabs(x.r));
  s.gateEnv+=(mag-s.gateEnv)*(mag>s.gateEnv?c.gateAttack:c.gateRelease);
  float floor=c.noiseFloor;
  float noise=1.f;
  if(c.noiseGain<1.f&&s.gateEnv<floor){float db=20.f*std::log10(std::max(s.gateEnv,1e-9f));float t=std::clamp((db-(p.mic[NoiseFloor]-12.f))/12.f,0.f,1.f);noise=1.f-(1.f-c.noiseGain)*(1.f-t);}
  float gateThreshold=c.gateThreshold;
  if(s.gateEnv>=gateThreshold)s.gateHold=int(p.mic[GateHold]*.001f*Rate);else if(s.gateHold>0)--s.gateHold;
  float gateTarget=(s.gateEnv>=gateThreshold||s.gateHold>0)?1.f:std::pow(std::clamp(s.gateEnv/std::max(gateThreshold,1e-9f),0.f,1.f),c.expand-1.f);
  s.gateGain+=(gateTarget-s.gateGain)*(gateTarget>s.gateGain?c.gateAttack:c.gateRelease);
  x.l*=noise*s.gateGain;x.r*=noise*s.gateGain;
  float level=std::max(std::fabs(x.l),std::fabs(x.r));
  s.compEnv+=(level-s.compEnv)*(level>s.compEnv?c.compAttack:c.compRelease);
  float db=20.f*std::log10(std::max(s.compEnv,1e-9f)),over=db-c.compThreshold,compReduction=0.f;
  if(c.knee>0&&over>-c.knee*.5f&&over<c.knee*.5f){float v=over+c.knee*.5f;compReduction=v*v/(2.f*c.knee)*(1.f-1.f/c.compRatio);}
  else if(over>=c.knee*.5f)compReduction=over*(1.f-1.f/c.compRatio);
  compressorLevel[i]=std::max(compressorLevel[i],db);
  compressorReduction[i]=std::max(compressorReduction[i],compReduction*c.mix);
  const float comp=c.compRatio>1.f?amp(-compReduction)*c.makeup:1.f;
  x.l*=comp;x.r*=comp;
  // Complementary split: low + high reconstructs the input exactly.
  // Reducing the high band cannot add the phase-inverted high-pass back.
  s.micZ1[2][0]+=c.deessSplit*(x.l-s.micZ1[2][0]);s.micZ2[2][0]+=c.deessSplit*(s.micZ1[2][0]-s.micZ2[2][0]);
  s.micZ1[2][1]+=c.deessSplit*(x.r-s.micZ1[2][1]);s.micZ2[2][1]+=c.deessSplit*(s.micZ1[2][1]-s.micZ2[2][1]);
  float hiL=x.l-s.micZ2[2][0],hiR=x.r-s.micZ2[2][1];
  float hi=std::max(std::fabs(hiL),std::fabs(hiR));s.deessEnv+=(hi-s.deessEnv)*c.deessAttack;
  float excess=std::max(0.f,20.f*std::log10(std::max(s.deessEnv,1e-9f))-c.deessThreshold);
  float dg=amp(-std::min(c.deessAmount,excess));x.l-=hiL*(1.f-dg);x.r-=hiR*(1.f-dg);
  if(c.saturation>0){float drive=1.f+c.saturation*3.f;x.l=std::tanh(x.l*drive)/drive;x.r=std::tanh(x.r*drive)/drive;}
  x.l=dry.l*(1.f-c.mix)+x.l*c.mix;x.r=dry.r*(1.f-c.mix)+x.r*c.mix;
  return x;
 }
public:
 std::array<float,Sources+Buses> peak{},reduction{};
 std::array<float,3> compressorLevel{-180,-180,-180},compressorReduction{};
 Stereo strip(Stereo x,const Strip& p,int i,bool physical,bool bus,bool audible=true){
  auto& st=state[i];auto& c=cache[i];float target=(p.enabled&&!p.mute&&audible)?c.gain:0;
  st.gain+=(target-st.gain)*.002f;
  if(!std::isfinite(x.l)||!std::isfinite(x.r))x={};
  if(std::fabs(x.l)<1e-20f)x.l=0;if(std::fabs(x.r)<1e-20f)x.r=0;
  x.l*=c.pre;x.r*=c.pre;
  if(!p.bypass){x.l=processFilter(x.l,0,p,st);x.r=processFilter(x.r,1,p,st);}
  if(physical)x=micProcess(x,p,i);
  if(p.mono)x.l=x.r=(x.l+x.r)*.5f;
  if(!bus){x.l*=std::min(1.f,1-p.pan);x.r*=std::min(1.f,1+p.pan);}
  float mag=std::max(fabsf(x.l),fabsf(x.r));st.envelope+=(mag-st.envelope)*(mag>st.envelope?.02f:.001f);
  float dynamics=1;
  x.l*=st.gain*dynamics;x.r*=st.gain*dynamics;
  if(bus||physical){
   x=st.limiter.process(x,c.limit);
   reduction[i]=std::max(reduction[i],st.limiter.reduction());
  }
  if(!std::isfinite(x.l)||!std::isfinite(x.r))x={};
  peak[i]=std::max(peak[i],std::max(fabsf(x.l),fabsf(x.r)));return x;
 }
 void process(const std::array<std::array<Stereo,Block>,Sources>& in,BusAudio& out,int n,const Settings& p){
  for(int i=0;i<Sources+Buses;i++){const auto& s=i<Sources?p.source[i]:p.bus[i-Sources];auto& c=cache[i];c.gain=amp(s.db);c.pre=amp(s.preamp);c.gate=amp(s.gate);c.limit=amp(s.ceiling);for(int b=0;b<Buses;b++)c.sends[b]=amp(s.sendDb[b]);if(i<3){auto& m=micCache[i];auto v=[&](int k){return std::clamp(s.mic[k],MicMin[k],MicMax[k]);};m.hp=v(Highpass)>0?filter(v(Highpass),0,.707f,2):Coeff{};m.lp=v(Lowpass)>0&&v(Lowpass)<Rate*.49f?filter(v(Lowpass),0,.707f,1):Coeff{};m.deessSplit=1.f-std::exp(-6.283185307f*v(DeessFrequency)/Rate);m.noiseFloor=amp(v(NoiseFloor));m.noiseGain=amp(-v(NoiseReduction));m.expand=v(ExpandRatio);m.gateThreshold=amp(std::clamp(s.gate,-90.f,0.f));m.gateAttack=onePole(v(GateAttack));m.gateRelease=onePole(v(GateRelease));m.compThreshold=v(CompThreshold);m.compRatio=std::clamp(s.compressor,1.f,10.f);m.compAttack=onePole(v(CompAttack));m.compRelease=onePole(v(CompRelease));m.deessAttack=onePole(5.f);m.knee=v(CompKnee);m.makeup=amp(v(CompMakeup));m.deessThreshold=v(DeessThreshold);m.deessAmount=v(DeessAmount);m.saturation=v(Saturation)*.01f;m.mix=v(MicMix)*.01f;}}
  const bool solo=hasSolo(p);
  std::array<bool,Buses> hasRoutes{};
  for(int b=0;b<Buses;b++)std::fill_n(out[b].begin(),n,Stereo{});
  for(int c=0;c<Sources;c++){
   std::array<bool,Buses> routes{};
   for(int b=0;b<Buses;b++)hasRoutes[b]|=(routes[b]=routeOpen(p.source[c],c,b,solo));
   for(int f=0;f<n;f++){
    auto v=strip(in[c][f],p.source[c],c,c<3,false,!solo||p.source[c].solo);
    for(int b=0;b<Buses;b++)if(routes[b]){
     float g=cache[c].sends[b];out[b][f].l+=v.l*g;out[b][f].r+=v.r*g;
    }
   }
  }
  for(int b=0;b<Buses;b++){
   if(!hasRoutes[b]||!p.bus[b].enabled||p.bus[b].mute){state[Sources+b]=State{};std::fill_n(out[b].begin(),n,Stereo{});continue;}
   for(int f=0;f<n;f++)out[b][f]=strip(out[b][f],p.bus[b],Sources+b,false,true);
  }
 }
};
}
