#include "../src/dsp.h"
#include <windows.h>
#include <chrono>
#include <fstream>
#include <vector>
#include <numeric>
#include <iostream>
using namespace eq;
int main(){
 Settings settings;for(auto& s:settings.source){s.send.fill(true);s.db=-18;s.preamp=-9;for(int k=0;k<10;k++)s.eq[k]=(k%2?2.f:-2.f);s.parametric=true;for(int k=0;k<6;k++)s.peq[k]={100.f*powf(2.f,float(k)),float(k%2?1:-1),1,0,true};}settings.source[4].send[3]=false;
 for(auto& b:settings.bus){b.eq[5]=2;b.parametric=true;for(auto& p:b.peq)p={1500,1,1,0,true};}prepare(settings);
 Dsp dsp;std::array<std::array<Stereo,Block>,Sources> input{};std::array<std::array<Stereo,Block>,Buses> out{};for(int c=0;c<Sources;c++)for(int i=0;i<Block;i++)input[c][i]={.05f*sinf(float(i*(c+1))*.03f),.05f*cosf(float(i*(c+2))*.02f)};
 constexpr int count=6000;std::vector<double> timings(count);LARGE_INTEGER freq;QueryPerformanceFrequency(&freq);double maxPeak=0;auto start=std::chrono::steady_clock::now();
 for(int k=0;k<count;k++){LARGE_INTEGER a,b;QueryPerformanceCounter(&a);dsp.process(input,out,Block,settings);QueryPerformanceCounter(&b);timings[k]=double(b.QuadPart-a.QuadPart)*1e6/freq.QuadPart;for(auto& bus:out)for(auto x:bus){if(!std::isfinite(x.l)||!std::isfinite(x.r)||fabsf(x.l)>amp(-1)+1e-6f||fabsf(x.r)>amp(-1)+1e-6f)return 2;maxPeak=std::max(maxPeak,double(std::max(fabsf(x.l),fabsf(x.r))));}}
 auto seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();std::sort(timings.begin(),timings.end());auto p999=timings[size_t(ceil(count*.999))-1];double period=Block/Rate*1e6;
 std::ofstream f("validation/dsp-stress.json");f<<"{\"synthetic_only\":true,\"sources\":8,\"buses\":5,\"graphic_filters_per_source\":10,\"parametric_per_source\":6,\"blocks\":"<<count<<",\"simulated_seconds\":"<<count*Block/Rate<<",\"wall_seconds\":"<<seconds<<",\"p999_us\":"<<p999<<",\"p999_period_percent\":"<<p999/period*100<<",\"max_us\":"<<timings.back()<<",\"max_peak\":"<<maxPeak<<"}\n";
 std::cout<<"Synthetic full DSP P99.9 "<<p999<<" us / "<<p999/period*100<<"% of 256-frame period. Not hardware stability evidence.\n";return 0;
}

