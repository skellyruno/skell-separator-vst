#include "../Source/dsp/shared/StereoEvidence.h"
#include <cassert>
#include <limits>
#include <random>
#include <iostream>

// Original overflow-safe reference. The candidate's inputs are finite floats;
// even their squared covariance terms fit comfortably in finite double range.
struct Reference {
    double ll=0,rr=0,age=0,alpha=0;
    std::complex<double> lr{};
    float update(std::complex<float> l,std::complex<float> r){
        if(!std::isfinite(l.real())||!std::isfinite(l.imag())||!std::isfinite(r.real())||!std::isfinite(r.imag()))return 1.f;
        const std::complex<double> a=l,b=r;
        ll+=alpha*(std::norm(a)-ll);rr+=alpha*(std::norm(b)-rr);
        lr+=alpha*(a*std::conj(b)-lr);age+=alpha*(1.-age);
        const auto trace=ll+rr;if(trace<1e-18)return 1.f;
        const auto spread=std::hypot(ll-rr,2.*std::abs(lr));
        return static_cast<float>(1.-.5*age*(1.-std::sqrt(std::clamp(1.-spread/trace,0.,1.))));
    }
};
int main(){
    std::mt19937 rng(319);std::uniform_real_distribution<float> rand(-1.f,1.f);
    float worst=0;unsigned count=0;
    for(double rate:{8000.,44100.,48000.,96000.,192000.,384000.}){
        skellnative::spatial::StereoEvidence<1> actual;actual.prepare(rate,256);
        Reference reference;reference.alpha=1.-std::exp(-256./(rate*.060));
        for(int i=0;i<60000;++i){
            if(i%10000==0){actual.reset();reference=Reference{};reference.alpha=1.-std::exp(-256./(rate*.060));}
            float scale=std::pow(10.f,static_cast<float>((i/1000)%75-37));
            std::complex<float> l(rand(rng)*scale,rand(rng)*scale),r(rand(rng)*scale,rand(rng)*scale);
            if(i%11==0)r=l;else if(i%13==0)r=-l;else if(i%17==0)r={};
            if(i%101==0)l={std::numeric_limits<float>::max(),-std::numeric_limits<float>::max()};
            if(i%103==0)r={std::numeric_limits<float>::quiet_NaN(),0};
            const float a=actual.update(0,l,r),b=reference.update(l,r);
            assert(std::isfinite(a)&&a>=.5f&&a<=1.f);
            worst=std::max(worst,std::abs(a-b));++count;
            assert(std::abs(a-b)<=2e-6f);
        }
    }
    std::cout<<count<<" covariance comparisons; maximum float difference "<<worst<<'\n';
}
