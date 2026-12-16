#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <algorithm>

// Single producer and consumer. A generation-tagged atomic cursor protects
// seek/play/pause/EOF from a stale callback overwriting a newer UI command.
class FileAuditionQueue final
{
public:
    struct Frame {
        std::array<float,2> original{}, processed{};
        std::int64_t index=0;
        std::uint32_t generation=0;
    };
    static constexpr std::uint32_t capacity=8192;
    // One atomic snapshot for the worker: seek, generation and loop policy.
    struct Request { std::uint32_t generation; std::int64_t index; bool loop; };
    Request request() const noexcept {
        const auto v=requested.load(std::memory_order_acquire);
        return {token(v),static_cast<std::int64_t>(v&positionMask),(v&loopMask)!=0};
    }
    void configure(std::int64_t frames,std::uint32_t rate) noexcept
    {
        pause();
        length.store(std::clamp<std::int64_t>(frames,0,positionMask),std::memory_order_release);
        sampleRate.store(rate,std::memory_order_release);
        seek(0);
    }
    // Message thread only. A seek publishes the new cursor before the request;
    // a consumer with the old generation can never update that new cursor.
    void seek(std::int64_t index) noexcept
    {
        const auto pos=static_cast<std::uint64_t>(std::clamp<std::int64_t>(index,0,duration()));
        auto old=cursor.load(std::memory_order_acquire);
        std::uint64_t next;
        do {
            const auto gen=static_cast<std::uint32_t>(token(old)+1u);
            next=(std::uint64_t(gen)<<32)|pos|(old&loopMask);
            if(pos<static_cast<std::uint64_t>(duration()))next|=old&playMask;
        }while(!cursor.compare_exchange_weak(old,next,std::memory_order_acq_rel,std::memory_order_acquire));
        requested.store(next&~playMask,std::memory_order_release);
    }
    std::int64_t seekIndex() const noexcept { return request().index; }
    std::uint32_t generation() const noexcept { return request().generation; }
    std::int64_t duration() const noexcept { return length.load(std::memory_order_acquire); }
    std::int64_t currentPosition() const noexcept { return static_cast<std::int64_t>(cursor.load(std::memory_order_acquire)&positionMask); }
    std::uint32_t rate() const noexcept { return sampleRate.load(std::memory_order_acquire); }
    void play() noexcept {
        auto old=cursor.load(std::memory_order_acquire);
        while((old&positionMask)<static_cast<std::uint64_t>(duration())&&!(old&playMask))
            if(cursor.compare_exchange_weak(old,old|playMask,std::memory_order_acq_rel,std::memory_order_acquire))return;
    }
    void pause() noexcept { cursor.fetch_and(~playMask,std::memory_order_acq_rel); }
    bool isPlaying() const noexcept { return (cursor.load(std::memory_order_acquire)&playMask)!=0; }
    // Message thread only. Changing loop policy invalidates prefetched wraps,
    // retaining the exact consumer position even if the callback advances.
    void setLoop(bool v) noexcept {
        auto old=cursor.load(std::memory_order_acquire);
        std::uint64_t next;
        do {
            if(((old&loopMask)!=0)==v)return;
            const auto gen=static_cast<std::uint32_t>(token(old)+1u);
            next=(std::uint64_t(gen)<<32)|(old&(playMask|positionMask))|(v?loopMask:0);
        }while(!cursor.compare_exchange_weak(old,next,std::memory_order_acq_rel,std::memory_order_acquire));
        requested.store(next&~playMask,std::memory_order_release);
    }
    bool isLooping() const noexcept { return (cursor.load(std::memory_order_acquire)&loopMask)!=0; }
    void setProcessed(bool v) noexcept { processedSelected.store(v,std::memory_order_release); }
    bool isProcessed() const noexcept { return processedSelected.load(std::memory_order_acquire); }
    std::uint32_t freeFrames() const noexcept
    { return capacity-(write.load(std::memory_order_relaxed)-read.load(std::memory_order_acquire)); }
    bool push(const Frame& f) noexcept
    {
        const auto w=write.load(std::memory_order_relaxed);
        if(f.generation!=generation()||w-read.load(std::memory_order_acquire)>=capacity)return false;
        slots[w%capacity]=f;
        write.store(w+1u,std::memory_order_release);
        return true;
    }
    void discardStale(std::uint32_t gen) noexcept
    {
        if(gen!=generation())return;
        const auto start=read.load(std::memory_order_relaxed);
        const auto end=write.load(std::memory_order_acquire);
        auto r=start;
        // Inspect only the published snapshot. Producer cannot recycle these
        // slots until the final release, which replaces per-frame atomics.
        while(r!=end){
            const auto age=gen-slots[r%capacity].generation;
            // A concurrent seek may already have published newer frames.
            // Never discard those using an obsolete consumer token.
            if(age==0||age>=0x80000000u)break;
            ++r;
        }
        if(r!=start)read.store(r,std::memory_order_release);
    }
    bool consume(Frame& f,std::uint32_t gen) noexcept
    {
        auto old=cursor.load(std::memory_order_acquire);
        if(!(old&playMask)||token(old)!=gen||gen!=generation())return false;
        const auto r=read.load(std::memory_order_relaxed);
        if(r==write.load(std::memory_order_acquire)||slots[r%capacity].generation!=gen)return false;
        const auto sample=slots[r%capacity];
        if(sample.index!=static_cast<std::int64_t>(old&positionMask))return false;
        const auto end=duration();
        auto next=(std::uint64_t(gen)<<32)|playMask|(old&loopMask);
        if(sample.index+1>=end){
            if(!(old&loopMask))next=(std::uint64_t(gen)<<32)|static_cast<std::uint64_t>(end);
        }else next|=static_cast<std::uint64_t>(sample.index+1);
        // Never consume or move the cursor when a seek or pause wins the race.
        if(!cursor.compare_exchange_strong(old,next,std::memory_order_acq_rel,std::memory_order_acquire))return false;
        read.store(r+1u,std::memory_order_release);
        f=sample;
        return true;
    }
private:
    // 30 position bits cover the one-hour / 192 kHz preview limit.
    static constexpr std::uint64_t playMask=1ULL<<31,loopMask=1ULL<<30,positionMask=loopMask-1;
    static std::uint32_t token(std::uint64_t v) noexcept { return static_cast<std::uint32_t>(v>>32); }
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free &&
                  std::atomic<std::uint64_t>::is_always_lock_free &&
                  std::atomic<std::int64_t>::is_always_lock_free &&
                  std::atomic<bool>::is_always_lock_free,"File audition requires lock-free atomics");
    std::array<Frame,capacity> slots{};
    std::atomic<std::uint32_t> read{0},write{0},sampleRate{0};
    std::atomic<std::uint64_t> requested{0},cursor{0};
    std::atomic<std::int64_t> length{0};
    std::atomic<bool> processedSelected{true};
};
