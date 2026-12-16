#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

// Worker-only, centered low-pass resampling. One shared fractional coordinate
// for both channels and both A/B streams; no cumulative fractional drift.
class PreviewResampler final
{
public:
    static constexpr int phases=512;
    static bool validRate(std::uint32_t rate) noexcept { return rate>=8000 && rate<=192000; }
    static std::int64_t outputLength(std::int64_t frames,std::uint32_t input,std::uint32_t output) noexcept
    {
        if(frames<=0 || !validRate(input) || !validRate(output) || frames>std::int64_t(input)*3600) return 0;
        return (frames*output+input-1)/input;
    }
    PreviewResampler(std::uint32_t input,std::uint32_t output)
        : inputRate(input),outputRate(output)
    {
        if(!validRate(input)||!validRate(output)||input==output)return;
        const double ratio=static_cast<double>(input)/output;
        // Increase the number of taps when downsampling: a fixed source-rate
        // kernel loses anti-alias rejection at extreme rate ratios.
        radius=static_cast<int>(std::ceil(32.0*std::max(1.0,ratio)));
        const double cutoff=0.90*std::min(1.0,1.0/ratio);
        coefficients.resize(static_cast<std::size_t>(phases+1)*taps());
        constexpr double pi=3.14159265358979323846;
        for(int phase=0;phase<=phases;++phase){
            const double frac=static_cast<double>(phase)/phases;
            double sum=0.0;
            auto* row=coefficients.data()+static_cast<std::size_t>(phase)*taps();
            for(int j=0;j<taps();++j){
                const double x=static_cast<double>(j-radius+1)-frac;
                const double u=x/radius;
                const double window=std::abs(u)<=1.0?0.42+0.5*std::cos(pi*u)+0.08*std::cos(2.0*pi*u):0.0;
                const double a=pi*cutoff*x;
                const double sinc=std::abs(a)<1e-12?1.0:std::sin(a)/a;
                row[j]=static_cast<float>(cutoff*sinc*window); sum+=row[j];
            }
            for(int j=0;j<taps();++j)row[j]=static_cast<float>(row[j]/sum);
        }
    }
    bool identity() const noexcept { return radius==0; }
    int margin() const noexcept { return radius; }
    std::int64_t sourceIndex(std::int64_t outputIndex) const noexcept
    { return (outputIndex*inputRate)/outputRate; }
    template<class Reader> float sample(std::int64_t index,Reader&& read) const noexcept
    {
        const auto coordinate=index*inputRate;
        const auto base=coordinate/outputRate;
        if(identity())return read(base);
        const auto fraction=coordinate%outputRate;
        const auto phaseScaled=fraction*phases;
        const auto phase=static_cast<int>(phaseScaled/outputRate);
        const float alpha=static_cast<float>(phaseScaled%outputRate)/static_cast<float>(outputRate);
        const auto* a=coefficients.data()+static_cast<std::size_t>(phase)*taps();
        const auto* b=a+taps();
        double sum=0.0;
        for(int j=0;j<taps();++j){
            const float weight=a[j]+alpha*(b[j]-a[j]);
            sum+=static_cast<double>(weight)*read(base+j-radius+1);
        }
        return static_cast<float>(sum);
    }
private:
    std::uint32_t inputRate,outputRate;
    int radius=0;
    int taps() const noexcept { return 2*radius; }
    std::vector<float> coefficients;
};
