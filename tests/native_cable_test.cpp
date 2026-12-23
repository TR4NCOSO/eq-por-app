#include "../driver/Source/Inc/eqcable_fifo.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <iostream>
#include <vector>

void require(bool result,const char* what) {
    if (!result) { std::cerr<<"FAIL "<<what<<'\n'; std::exit(1); }
}
int main() {
    constexpr auto f=EqCableFifo::FrameBytes;
    constexpr auto prefill=EqCableFifo::Prefill;
    constexpr auto capacity=EqCableFifo::Capacity;
    std::array<EqCableFifo,9> cables{};
    std::vector<unsigned char> samples((capacity+prefill)*f), out(capacity*f);
    auto silent=[&] { for(unsigned i=0;i<prefill*f;i++) if(out[i]) return false; return true; };

    for(unsigned i=0;i<cables.size();i++) {
        auto& cable=cables[i];
        cable.setRunning(false,true);
        cable.setRunning(true,true);
        std::fill(samples.begin(),samples.end(),static_cast<unsigned char>(i+11));
        cable.push(samples.data(),prefill);
    }
    for(unsigned i=0;i<cables.size();i++) {
        auto& cable=cables[i];
        cable.pull(out.data(),prefill);
        for(unsigned j=0;j<prefill*f;j++) require(out[j]==i+11,"nine independent PCM paths");
        cable.pull(out.data(),prefill);
        require(silent(),"underrun outputs silence");
    }

    auto& cable=cables[0];
    for(unsigned i=0;i<capacity+prefill;i++)
        for(unsigned c=0;c<f;c++) samples[i*f+c]=static_cast<unsigned char>(i*3+c);
    cable.push(samples.data(),capacity-100);
    cable.push(samples.data()+(capacity-100)*f,prefill+100);
    cable.pull(out.data(),capacity);
    for(unsigned i=0;i<capacity*f;i++) require(out[i]==samples[prefill*f+i],"wrapped overflow keeps newest frames and channel order");

    cable.pull(out.data(),prefill);
    require(silent(),"fully drained buffer reports dropout");
    std::fill(samples.begin(),samples.end(),static_cast<unsigned char>(42));
    cable.push(samples.data(),prefill-1);
    cable.pull(out.data(),prefill);
    require(silent(),"refill before resuming after dropout");
    cable.push(samples.data(),1);
    cable.pull(out.data(),prefill);
    require(out[0]==42&&out[prefill*f-1]==42,"resume after refill");
    cable.push(samples.data(),prefill);
    cable.setProtected(true);
    cable.setRunning(false,false);
    cable.setRunning(false,true);
    cable.push(samples.data(),prefill);
    cable.pull(out.data(),prefill);
    require(silent(),"protected content blocked through pause and restart");
    cable.setProtected(false);
    cable.push(samples.data(),prefill);
    cable.setRunning(true,false);
    cable.setRunning(true,true);
    cable.pull(out.data(),prefill);
    require(silent(),"capture restart cannot replay old audio");
    std::cout<<"PASS nine PCM paths, silence, wrap, overflow, refill, protected audio and restart\n";
}
