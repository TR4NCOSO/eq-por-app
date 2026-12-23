#include "../src/dsp.h"
#include <iostream>
#include <cstdlib>
#include <thread>
using namespace eq;
void require(bool ok,const char* text){if(!ok){std::cerr<<"FAIL "<<text<<'\n';std::exit(1);}}
static void testHighPreamp(){
 struct ToneLevels {double low=0,band=0,harmonic=0;float peak=0,reduction=0;};
 auto measure=[](int source,float lowAmplitude,float bandAmplitude,float eqDb){
  Settings p;
  auto& strip=p.source[source];
  strip.preamp=14.8f;strip.gate=-90;strip.eq[5]=eqDb;strip.send[FirstAppBus]=true;
  prepare(p);
  Dsp dsp;
  std::array<std::array<Stereo,Block>,Sources> in{};
  BusAudio out{};
  constexpr int measureFrames=48000,warmFrames=24576;
  constexpr double radiansPerFrame=6.283185307179586/Rate;
  const std::array<int,3> frequencies{241,1000,723};
  std::array<double,3> sine{},cosine{};
  for(int offset=0;offset<warmFrames+measureFrames;offset+=Block){
   const int count=std::min(Block,warmFrames+measureFrames-offset);
   for(int f=0;f<count;f++){
    const double phase=(offset+f)*radiansPerFrame;
    const auto sample=float(lowAmplitude*sin(frequencies[0]*phase)+bandAmplitude*sin(frequencies[1]*phase));
    in[source][f]={sample,sample};
   }
   dsp.process(in,out,count,p);
   if(offset<warmFrames)continue;
   for(int f=0;f<count;f++)for(size_t k=0;k<frequencies.size();k++){
    const double phase=frequencies[k]*(offset+f)*radiansPerFrame;
    sine[k]+=out[FirstAppBus][f].l*sin(phase);
    cosine[k]+=out[FirstAppBus][f].l*cos(phase);
   }
  }
  auto level=[&](size_t index){return 2*std::hypot(sine[index],cosine[index])/measureFrames;};
  return ToneLevels{level(0),level(1),level(2),dsp.peak[Sources+FirstAppBus],
                    std::max(dsp.reduction[source],dsp.reduction[Sources+FirstAppBus])};
 };
 for(int source:{0,3}){
  const auto quiet=measure(source,.026f,.018f,0),quietBoost=measure(source,.026f,.018f,6);
  const auto loud=measure(source,.32f,.018f,0),loudBoost=measure(source,.32f,.018f,6);
  const auto loudCut=measure(source,.32f,.018f,-6);
  require(quietBoost.reduction==0&&fabs(20*log10(quietBoost.band/quiet.band)-6)<.25,"+14.8 dB preamp preserves a +6 dB band adjustment below the ceiling");
  require(loud.reduction>.1f&&loudBoost.peak<=amp(-1.f)+.00001f,"loud input at high preamp remains within the ceiling");
  const double relativeBoost=20*log10((loudBoost.band/loudBoost.low)/(loud.band/loud.low));
  const double relativeCut=20*log10((loudCut.band/loudCut.low)/(loud.band/loud.low));
  std::cout<<"High preamp source "<<source<<": boost "<<relativeBoost<<" dB, cut "<<relativeCut
           <<" dB, distortion ratio "<<loud.harmonic/loud.low<<'\n';
  require(std::fabs(relativeBoost-6)<.9&&std::fabs(relativeCut+6)<.9&&loud.harmonic/loud.low<.03,
          "limiting preserves both boosts and cuts under high preamp");
 }
}
int main(){
 testHighPreamp();
 Settings p;for(auto& s:p.source){s.send.fill(false);s.ceiling=0;}for(auto& b:p.bus)b.ceiling=0;
 p.source[3].send[0]=true;p.source[4].send[1]=true;p.source[5].send[2]=true;p.source[6].send[4]=true;
 prepare(p);Dsp d;std::array<std::array<Stereo,Block>,Sources> in{};std::array<std::array<Stereo,Block>,Buses> out{};
 for(int i=0;i<Block;i++){in[3][i]={.1f,.1f};in[4][i]={.2f,.2f};in[5][i]={.3f,.3f};in[6][i]={.4f,.4f};}
 for(int n=0;n<60;n++)d.process(in,out,Block,p);
 require(fabs(out[0][255].l-.1f)<.001,"source3 to A1");require(fabs(out[1][255].l-.2f)<.001,"source4 to A2");require(fabs(out[2][255].l-.3f)<.001,"source5 to A3");require(out[3][255].l==0,"mix minus B1");require(fabs(out[4][255].l-.4f)<.001,"source6 to B2");
 p.source[3].mute=true;for(int n=0;n<60;n++)d.process(in,out,Block,p);require(fabs(out[0][255].l)<1e-5,"mute ramp");require(fabs(out[1][255].l-.2f)<.001,"mute independence");
 p.source[3].mute=false;p.source[3].eq[5]=6;prepare(p);auto c=p.source[3].coeff[5];double w=6.283185307179586*1000/Rate;
 double nr=c.b0+c.b1*cos(w)+c.b2*cos(2*w),ni=-c.b1*sin(w)-c.b2*sin(2*w),dr=1+c.a1*cos(w)+c.a2*cos(2*w),di=-c.a1*sin(w)-c.a2*sin(2*w);require(fabs(10*log10((nr*nr+ni*ni)/(dr*dr+di*di))-6)<.01,"EQ response +6dB");require(p.source[4].coeff[5].b0==1,"EQ source independence");
 p.source[0].send[0]=true;p.source[0].send[3]=true;in={};for(auto& x:in[0])x={.1f,.1f};for(int n=0;n<60;n++)d.process(in,out,Block,p);require(fabs(out[0][255].l)<1e-6,"monitor initially off");require(out[3][255].l>0,"mic to virtual bus");
 p.source[0].monitor=true;p.source[0].compressor=4;p.source[0].gate=-80;for(auto& x:in[0])x={2,2};for(int n=0;n<100;n++)d.process(in,out,Block,p);require(fabs(out[0][255].l)<=1,"limiter bounded");require(out[0][255].l<1,"compression");
 p.source[0].gate=-20;for(auto& x:in[0])x={.001f,.001f};for(int n=0;n<200;n++)d.process(in,out,Block,p);require(fabs(out[0][255].l)<.0001,"gate attenuates");
 for(auto& x:in[0])x={NAN,INFINITY};d.process(in,out,Block,p);for(auto& b:out)for(auto x:b)require(std::isfinite(x.l)&&std::isfinite(x.r),"nonfinite containment");
 // A live parameter crossfade must not restore a just-disabled send.
 Settings all;all.source[7].send.fill(true);all.source[3].send.fill(true);
 prepare(all);Dsp settled;
 in={};for(int f=0;f<Block;f++){in[7][f]={.1f,.1f};in[3][f]={.2f,.2f};}
 for(int n=0;n<60;n++)settled.process(in,out,Block,all);
 for(int b=0;b<Buses;b++){
  require(fabs(out[b][0].l-.3f)<.001,"all five sends active");
 }
 for(int off=0;off<Buses;off++){
  auto next=all,previous=all;
  next.source[7].send[off]=false;
  auto previousDsp=settled;
  restrictPreviousRoutes(previous,next);
  previousDsp.process(in,out,Block,previous);
  for(int b=0;b<Buses;b++){
   require(fabs(out[b][0].l-(b==off?.2f:.3f))<.001,"cut one send during live transition");
  }
  next.bus[off].mute=true;previous=all;previousDsp=settled;
  restrictPreviousRoutes(previous,next);
  previousDsp.process(in,out,Block,previous);
  for(int b=0;b<Buses;b++){
   require(fabs(out[b][0].l-(b==off?0.f:.3f))<.001,"master mute during live transition");
  }
 }
 // The headphone preview uses the final B masters without rewriting any bus.
 BusAudio mixes{};
 mixes[0][0]={.15f,-.10f};
 mixes[1][0]={.40f,-.30f};
 mixes[3][0]={-.70f,.20f};
 mixes[4][0]={.30f,-.50f};
 AppMonitorMix headphones,otherOutput;
 AppMonitorSettings monitor;
 headphones.select(monitor,0);
 require(!headphones.active(),"app monitor starts off");
 monitor={3,0,-6.f};
 headphones.select(monitor,0);
 otherOutput.select(monitor,1);
 require(headphones.active()&&!otherOutput.active(),"only the chosen physical output monitors B1");
 auto listening=headphones.mix(mixes,0,0);
 require(fabs(listening.l-mixes[0][0].l)<.01f,"monitor starts with a short fade");
 for(int frame=0;frame<3000;frame++)listening=headphones.mix(mixes,0,0);
 require(fabs(listening.l-mixes[3][0].l*amp(-6.f))<.0001f&&
         fabs(listening.r-mixes[3][0].r*amp(-6.f))<.0001f,"preview uses the B1 stereo mix at its own volume");
 monitor.source=4;
 headphones.select(monitor,0);
 for(int frame=0;frame<3000;frame++)listening=headphones.mix(mixes,0,0);
 require(fabs(listening.l-mixes[4][0].l*amp(-6.f))<.0001f&&
         fabs(listening.r-mixes[4][0].r*amp(-6.f))<.0001f,"switching selects only the B2 stereo mix");
 monitor={4,1,-18.f,0};
 headphones.select(monitor,0);
 otherOutput.select(monitor,1);
 require(headphones.active(),"additive mic monitoring activates the A1 stream");
 for(int frame=0;frame<3000;frame++)listening=headphones.mix(mixes,0,0);
 require(!otherOutput.active()&&fabs(listening.l-(mixes[0][0].l+mixes[4][0].l*amp(-18.f)))<.0001f&&
         fabs(listening.r-(mixes[0][0].r+mixes[4][0].r*amp(-18.f)))<.0001f,
         "mic A1 shortcut adds adjustable stereo preview while preserving the normal mix");
 monitor.db=0.f;
 mixes[0][0]={.90f,-.80f};
 headphones.select(monitor,0);
 for(int frame=0;frame<3000;frame++)listening=headphones.mix(mixes,0,0);
 require(std::fabs(listening.r+1.f)<.0001f&&std::fabs(listening.l-1.2f/1.3f)<.0001f,
         "overloaded A1 preview stays bounded and preserves the stereo balance");
 require(mixes[3][0].l==-.70f&&mixes[4][0].r==-.50f,"app bus samples remain intact");
 monitor.stop();
 headphones.select(monitor,0);
 require(headphones.active(),"turning off additive preview starts a short fade");
 for(int frame=0;frame<30000;frame++)listening=headphones.mix(mixes,0,0);
 require(!headphones.active()&&listening.l==mixes[0][0].l&&listening.r==mixes[0][0].r,"stopping restores the local mix");
 Queue<int,3> q;int v;require(q.push(1)&&q.push(2)&&!q.push(3),"queue bounded");require(q.pop(v)&&v==1&&q.pop(v)&&v==2&&!q.pop(v),"queue FIFO");
 struct Snapshot {uint64_t generation=0;std::array<uint64_t,64> values{};};Mailbox<Snapshot> mailbox;Snapshot initial;mailbox.reset(initial);std::atomic<bool> done{false},coherent{true};uint64_t latest=0;
 std::thread producer([&]{for(uint64_t generation=1;generation<=100000;generation++){Snapshot value;value.generation=generation;value.values.fill(generation);mailbox.publish(value);}done=true;});
 do {Snapshot value;if(mailbox.consume(value)){for(auto n:value.values)if(n!=value.generation)coherent=false;latest=value.generation;}else std::this_thread::yield();}while(!done.load()||latest<100000);producer.join();require(coherent&&latest==100000,"latest snapshot coalesces without tearing or lost final value");
 std::cout<<"PASS routing, independence, mix-minus, EQ response, monitor, dynamics, limiter, finite, queue\n";
}
