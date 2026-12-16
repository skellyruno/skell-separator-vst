#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>

namespace skellnative::spatial {
// Covariance-derived width evidence, not source identity or dereverberation.
// Reuses an existing positive-frequency STFT; one update per bin per frame.
// Fixed memory, no allocation, no additional latency. Same-thread use.
template<std::size_t Bins> class StereoEvidence {
public:
    static_assert(Bins>0&&Bins<=2049,"bounded spectrum");
    void prepare(double rate,std::size_t hop) noexcept {
        rate=std::isfinite(rate)?std::clamp(rate,8000.,384000.):48000.;
        hop=std::clamp(hop,std::size_t{1},std::size_t{4096});
        alpha_=1.-std::exp(-static_cast<double>(hop)/(rate*.060));
        reset();
    }
    void reset() noexcept {states_={};}
    // Returns scale for the existing side-magnitude cue. Coherent stereo
    // width (including antiphase and hard-panned signals) is not diffuseness.
    float update(std::size_t k,std::complex<float> l,std::complex<float> r) noexcept {
        if(k>=Bins)return 1.f;
        if(!finite(l)||!finite(r))return 1.f;
        auto& s=states_[k];
        const std::complex<double> a=l,b=r;
        s.ll+=alpha_*(std::norm(a)-s.ll);s.rr+=alpha_*(std::norm(b)-s.rr);
        s.lr+=alpha_*(a*std::conj(b)-s.lr);
        s.age+=alpha_*(1.-s.age);
        const double trace=s.ll+s.rr;
        if(trace<1e-18)return 1.f;
        // The normalized smaller eigenvalue of the 2x2 covariance, in [0,1].
        // Finite float STFT inputs imply covariance magnitudes <= O(FLT_MAX^2),
        // well inside the range where these double squares are representable.
        // The covariance update is a convex average (alpha in [0,1]).
        const double delta=s.ll-s.rr;
        const double real=s.lr.real(),imag=s.lr.imag();
        const double spread=std::sqrt(delta*delta+4.*(real*real+imag*imag));
        const double diffuse=std::clamp(1.-spread/trace,0.,1.);
        // Conservative blend: preserve at least half the legacy side cue;
        // fade in with covariance warmup to avoid onset discontinuities.
        return static_cast<float>(1.-.5*s.age*(1.-std::sqrt(diffuse)));
    }
private:
    static bool finite(std::complex<float> z) noexcept {return std::isfinite(z.real())&&std::isfinite(z.imag());}
    struct State {double ll{},rr{},age{};std::complex<double> lr{};};
    std::array<State,Bins> states_{};
    double alpha_=.08;
};
} // namespace skellnative::spatial
