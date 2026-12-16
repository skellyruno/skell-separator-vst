#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <algorithm>

// One file-decoding producer, one host audio consumer. All storage is fixed;
// only the message thread issues configure/seek commands. No ref-counting,
// heap allocation, locks or file access in the callback.
class FileAuditionQueue final
{
public:
    struct Frame {
        std::array<float,2> original{}, processed{};
        std::int64_t index=0;
        std::uint32_t generation=0;
    };
    static constexpr std::uint32_t capacity=8192;
    void configure(std::int64_t frames, std::uint32_t rate) noexcept
    {
        pause();
        length.store(std::max<std::int64_t>(0,frames),std::memory_order_release);
        sampleRate.store(rate,std::memory_order_release);
        seek(0);
    }
    void seek(std::int64_t index) noexcept
    {
        index=std::clamp<std::int64_t>(index,0,duration());
        requestedIndex.store(index,std::memory_order_relaxed);
        position.store(index,std::memory_order_relaxed);
        requestGeneration.fetch_add(1,std::memory_order_release);
    }
    std::int64_t seekIndex() const noexcept { return requestedIndex.load(std::memory_order_relaxed); }
    std::uint32_t generation() const noexcept { return requestGeneration.load(std::memory_order_acquire); }
    std::int64_t duration() const noexcept { return length.load(std::memory_order_acquire); }
    std::int64_t currentPosition() const noexcept { return position.load(std::memory_order_relaxed); }
    std::uint32_t rate() const noexcept { return sampleRate.load(std::memory_order_acquire); }
    void play() noexcept { if(duration()>0)playing.store(true,std::memory_order_release); }
    void pause() noexcept { playing.store(false,std::memory_order_release); }
    bool isPlaying() const noexcept { return playing.load(std::memory_order_acquire); }
    void setLoop(bool v) noexcept { loop.store(v,std::memory_order_release); }
    bool isLooping() const noexcept { return loop.load(std::memory_order_acquire); }
    void setProcessed(bool v) noexcept { processedSelected.store(v,std::memory_order_release); }
    bool isProcessed() const noexcept { return processedSelected.load(std::memory_order_acquire); }
    std::uint32_t freeFrames() const noexcept
    { return capacity-(write.load(std::memory_order_relaxed)-read.load(std::memory_order_acquire)); }
    bool push(const Frame& f) noexcept
    {
        const auto w=write.load(std::memory_order_relaxed);
        if(f.generation!=generation() || w-read.load(std::memory_order_acquire)>=capacity)return false;
        slots[w%capacity]=f;
        write.store(w+1u,std::memory_order_release);
        return true;
    }
    // Consumer only. Retire old seeks without modifying the producer index.
    void discardStale(std::uint32_t token) noexcept
    {
        for(std::uint32_t n=0;n<capacity;++n) {
            if(token!=generation())return;
            const auto r=read.load(std::memory_order_relaxed);
            if(r==write.load(std::memory_order_acquire) || slots[r%capacity].generation==token)return;
            read.store(r+1u,std::memory_order_release);
        }
    }
    bool consume(Frame& f,std::uint32_t token) noexcept
    {
        if(!isPlaying() || token!=generation())return false;
        const auto r=read.load(std::memory_order_relaxed);
        if(r==write.load(std::memory_order_acquire) || slots[r%capacity].generation!=token)return false;
        f=slots[r%capacity];
        read.store(r+1u,std::memory_order_release);
        if(token!=generation())return false;
        const auto next=f.index+1;
        if(next>=duration()) {
            if(isLooping())position.store(0,std::memory_order_relaxed);
            else { position.store(duration(),std::memory_order_relaxed); pause(); }
        } else position.store(next,std::memory_order_relaxed);
        return true;
    }
private:
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free &&
                  std::atomic<std::int64_t>::is_always_lock_free &&
                  std::atomic<bool>::is_always_lock_free,"File audition requires lock-free atomics");
    std::array<Frame,capacity> slots{};
    std::atomic<std::uint32_t> read{0},write{0},requestGeneration{0},sampleRate{0};
    std::atomic<std::int64_t> length{0},requestedIndex{0},position{0};
    std::atomic<bool> playing{false},loop{false},processedSelected{true};
};
