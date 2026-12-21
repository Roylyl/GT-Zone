#include "LoopbackAudio.h"
#include <cassert>
#include <cstdio>
#include <array>
using namespace gt_audio;

int main(){
    std::array<int16_t,960> pcm, out;
    for(int i=0;i<480;i++){pcm[2*i]=int16_t(i+1);pcm[2*i+1]=-pcm[2*i];}
    detail::Timeline t;
    t.reset();
    t.put(pcm.data(),480,-240,true);
    t.read(out.data(),480,-64);
    for(int i=0;i<480;i++){
        const auto v=i<64||i>=304?0:i+177;
        assert(out[2*i]==v && out[2*i+1]==-v);
    }
    t.put(pcm.data(),480,240,false);
    t.read(out.data(),480,240);
    assert(out==pcm);
    t.put(nullptr,480,720,false);
    t.read(out.data(),480,720);
    for(auto v:out)assert(v==0);
    t.put(pcm.data(),480,48000*6-120,true);
    t.read(out.data(),480,48000*6-120);
    assert(out==pcm);
    t.read(out.data(),480,240);
    for(auto v:out)assert(v==0);
    t.read(out.data(),480,48000*6+360);
    for(auto v:out)assert(v==0);
    t.read(out.data(),480,48000*6-600);
    for(auto v:out)assert(v==0);
    for(int skew:{-1,1}){
        t.reset();
        for(int i=0;i<6000;++i){
            const auto pos=i*480+skew*(i/10); // ~208ppm drift for a minute
            t.put(pcm.data(),480,pos,false);
            if(i){
                t.read(out.data(),480,pos-100);
                for(int j=0;j<480;++j)assert(out[j*2]>0 && out[j*2+1]<0);
            }
        }
        int64_t target=6000*480+skew*600;
        t.read(out.data(),480,target-240);
        int samples=0;
        for(int j=0;j<480;++j)if(out[2*j])++samples;
        std::printf("drift %d samples, final error %d samples\n",skew*600,samples-240);
        assert(std::abs(samples-240)<=50);
    }
    t.clear();
    t.read(out.data(),480,6000*480+600-480);
    for(auto v:out)assert(v==0);
    Loopback inactive;
    const std::atomic_bool cancelled{true};
    auto hr=inactive.start(std::chrono::steady_clock::now(),&cancelled);
    if(hr!=S_FALSE)return 4;
    inactive.read(out.data(),480,0);
    for(auto v:out)assert(v==0);
    std::puts("PASS synthetic PCM stereo, boundaries, ring wrap, silence, pre-cancelled, drift");
}
