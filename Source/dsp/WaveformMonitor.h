#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>

// Single producer (audio callback) and single consumer (editor message thread).
// No locks, heap allocations, blocking, or read-index changes by producer.
class WaveformMonitor final
{
public:
    struct Envelope {
        float inputMin=0, inputMax=0, outputMin=0, outputMax=0;
        std::uint32_t generation=0, sequence=0;
    };
    static constexpr std::uint32_t capacity=2048, bucketSamples=256;
    void enable(bool enabled) noexcept
    {
        const auto old = requested.load(std::memory_order_relaxed);
        if (static_cast<bool>(old & 1u) != enabled)
            requested.store(old+1u,std::memory_order_release);
    }
    std::uint32_t generation() const noexcept { return requested.load(std::memory_order_acquire); }
    void resetProducer() noexcept { count=0; ++sequence; }
    bool beginBlock() noexcept
    {
        const auto token = requested.load(std::memory_order_acquire);
        if (token != activeGeneration) { activeGeneration=token; count=0; ++sequence; }
        return (token & 1u) != 0;
    }
    void sample(float inL,float inR,float outL,float outR) noexcept
    {
        const float lo=std::min(inL,inR), hi=std::max(inL,inR);
        const float outLo=std::min(outL,outR), outHi=std::max(outL,outR);
        if (count==0) { current.inputMin=lo; current.inputMax=hi; current.outputMin=outLo; current.outputMax=outHi; }
        else {
            current.inputMin=std::min(current.inputMin,lo); current.inputMax=std::max(current.inputMax,hi);
            current.outputMin=std::min(current.outputMin,outLo); current.outputMax=std::max(current.outputMax,outHi);
        }
        if (++count != bucketSamples) return;
        count=0; current.generation=activeGeneration; current.sequence=++sequence;
        const auto w=write.load(std::memory_order_relaxed);
        if (w-read.load(std::memory_order_acquire)>=capacity) return;
        slots[w % capacity]=current;
        write.store(w+1u,std::memory_order_release);
    }
    bool pop(Envelope& result) noexcept
    {
        const auto r=read.load(std::memory_order_relaxed);
        if (r==write.load(std::memory_order_acquire)) return false;
        result=slots[r % capacity];
        read.store(r+1u,std::memory_order_release);
        return true;
    }
private:
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free, "monitor requires lock-free indices");
    std::array<Envelope,capacity> slots {};
    std::atomic<std::uint32_t> requested{0}, read{0}, write{0};
    std::uint32_t activeGeneration=0, sequence=0, count=0;
    Envelope current;
};
