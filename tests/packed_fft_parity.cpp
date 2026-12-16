#include "dsp/Separator.h"
#include <array>
#include <cstdio>
#include <cmath>
#include <cstdint>
#include <memory>
#include <chrono>
#include <algorithm>
#include <iostream>
#include <vector>
#include <random>
int main(int argc,char**argv){
 if(argc!=2)return 2; FILE* f=std::fopen(argv[1],"wb");if(!f)return 3;
 auto a=std::make_unique<SpectralAnalyzer>();auto s=std::make_unique<Separator>(*a);
 std::mt19937 rng(719);std::uniform_real_distribution<float> noise(-1.f,1.f);
 for(int rate:{44100,48000,96000,192000})for(int mode:{0,1})for(int quality:{0,1,2}){
  s->prepare(rate);
  for(int i=0;i<16384;i++){
   const auto t=double(i)/rate;float l=0.38f*std::sin(6.283185307179586*251*t)+0.15f*noise(rng),r=0.22f*std::cos(6.283185307179586*719*t)+0.13f*noise(rng);
   if(i<1300){l=r=0;} if(i==1400){l=1;r=-1;} if(i>4000&&i<6000)r=-l;if(i>8000&&i<9000)r=l;
   float mono=mode?1.f:float(i%2048)/2048.f;
   Separator::Stems o{};std::array<float,2> d{};s->processSample(l,r,mono,quality,o,d);
   if(std::fwrite(o.data(),sizeof(float),6,f)!=6)return 4;
  }
 }
 std::fclose(f);
 // Benchmark only DSP, precompute input outside measured callbacks.
 constexpr int N=256, groups=11250, instances=4;
 std::vector<std::unique_ptr<SpectralAnalyzer>> analyzers;std::vector<std::unique_ptr<Separator>> engines;
 for(int j=0;j<instances;++j){analyzers.emplace_back(std::make_unique<SpectralAnalyzer>());engines.emplace_back(std::make_unique<Separator>(*analyzers.back()));engines.back()->prepare(48000);}
 std::array<std::array<float,2>,N> signal{};for(auto&v:signal)v={noise(rng)*.35f,noise(rng)*.35f};
 std::vector<double> elapsed;elapsed.reserve(groups);double checksum=0;int misses=0;
 for(int k=0;k<groups;++k){auto start=std::chrono::steady_clock::now();for(auto& e:engines)for(auto v:signal){Separator::Stems o{};std::array<float,2>d{};e->processSample(v[0],v[1],0.f,1,o,d);checksum+=o[1][0]+o[2][1];}auto us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();if(us>1e6*N/48000.)++misses;elapsed.push_back(us);}
 std::sort(elapsed.begin(),elapsed.end());double sum=0;for(auto us:elapsed)sum+=us;
 std::cout<<"groups="<<groups<<" mean_us="<<sum/groups<<" p99_us="<<elapsed[static_cast<size_t>(.99*(groups-1))]<<" max_us="<<elapsed.back()<<" misses="<<misses<<" checksum="<<checksum<<"\n";
}
