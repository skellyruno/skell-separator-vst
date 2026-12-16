#include "../Source/dsp/PreviewResampler.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <iomanip>
#include <cmath>
#include <array>

static constexpr double pi=3.14159265358979323846;
static double error(std::uint32_t in,std::uint32_t out,double frequency){
    PreviewResampler r(in,out);
    double sq=0,ref=0;
    const auto length=PreviewResampler::outputLength(in,in,out);
    for(std::int64_t i=out/10;i<length-out/10;++i){
        const auto x=r.sample(i,[&](std::int64_t n){return static_cast<float>(std::sin(2*pi*frequency*n/in));});
        const auto target=std::sin(2*pi*frequency*i/out);
        sq+=(x-target)*(x-target);ref+=target*target;
    }
    return 10*std::log10(sq/ref+1e-30);
}
static double rejection(std::uint32_t in,std::uint32_t out,double frequency){
    PreviewResampler r(in,out);double sq=0;
    for(std::int64_t i=out/10;i<out*9/10;++i){
        const auto x=r.sample(i,[&](std::int64_t n){return static_cast<float>(std::sin(2*pi*frequency*n/in));});
        sq+=x*x;
    }
    return 10*std::log10(sq/(out*0.8*0.5)+1e-30);
}
int main(){
    PreviewResampler same(48000,48000);assert(same.identity());
    for(int n=0;n<10000;++n)assert(same.sample(n,[](std::int64_t i){return static_cast<float>(i%31);})==n%31);
    assert(PreviewResampler::outputLength(44101,44100,48000)==48002);
    assert(PreviewResampler::outputLength(0,48000,48000)==0);
    assert(PreviewResampler::outputLength(1,0,48000)==0);
    assert(PreviewResampler::outputLength(48000*3601LL,48000,48000)==0);
    for(auto pair:std::array<std::array<unsigned,2>,5>{{{44100,48000},{48000,44100},{96000,48000},{192000,8000},{8000,192000}}}){
        const auto in=pair[0],out=pair[1];
        PreviewResampler r(in,out);
        assert(r.sourceIndex(out*3600LL-1)==((out*3600LL-1)*in)/out);
        for(int n=0;n<1000;++n)assert(std::abs(r.sample(n,[](std::int64_t){return 0.75f;})-0.75f)<2e-6f);
        const auto e=error(in,out,1000.0);
        std::cout<<in<<" -> "<<out<<" Hz 1kHz relative error "<<e<<" dB\n";
        assert(e<-55.0);
    }
    const auto stop1=rejection(96000,48000,35000),stop2=rejection(192000,8000,12000);
    std::cout<<"alias rejection: "<<stop1<<", "<<stop2<<" dB\n";
    assert(stop1<-65.0&&stop2<-65.0);
    PreviewResampler r(44100,48000);
    const auto start=std::chrono::steady_clock::now();double sum=0;
    for(int i=0;i<48000;++i)for(int ch=0;ch<4;++ch)sum+=r.sample(i,[ch](std::int64_t n){return static_cast<float>((n+ch)%101)*.01f;});
    const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    std::cout<<"four aligned streams, 1 sec preview: "<<elapsed<<" ms checksum "<<sum<<"\n";
}
