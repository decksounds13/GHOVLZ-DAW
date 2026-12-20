#pragma once
#include "core/Types.h"
#include <atomic>
#include <cstdint>
#include <memory>

namespace ghovlz {

// One audio producer, one display consumer. The source ticket also invalidates
// in-flight blocks after a target change. No transform or UI work in the mixer.
class ScopeFeed {
public:
    struct Sample {float inL,inR,outL,outR;uint32_t epoch;};
    static constexpr uint32_t capacity=32768;
    void listen(uint32_t id) {
        if(id && !samples_) samples_=std::make_unique<Sample[]>(capacity);
        ++epoch_;
        target_.store((uint64_t(epoch_)<<32)|id,std::memory_order_release);
        tail_.store(head_.load(std::memory_order_acquire),std::memory_order_release);
    }
    uint64_t ticket() const {return target_.load(std::memory_order_acquire);}
    uint32_t gaps() const {return gaps_.load(std::memory_order_relaxed);}
    template<class Consumer> void drain(Consumer&& consume) {
        auto r=tail_.load(std::memory_order_relaxed);
        const auto end=head_.load(std::memory_order_acquire);
        for(;r!=end;++r) {
            const Sample& sample=samples_[r&(capacity-1)];
            if(sample.epoch==epoch_) consume(sample);
        }
        tail_.store(r,std::memory_order_release);
    }
    // Input and output are paired within a single processBlock. The display
    // cannot read any of the input until the paired output is published.
    void begin(uint64_t ticket,const AudioBuffer& audio) noexcept {
        auto w=head_.load(std::memory_order_relaxed);
        pending_=0;
        if(uint32_t(audio.frames)>capacity-(w-tail_.load(std::memory_order_acquire))) {
            gaps_.fetch_add(1,std::memory_order_relaxed);
            return;
        }
        pending_=audio.frames;
        for(int i=0;i<audio.frames;++i) {
            auto& frame=samples_[(w+i)&(capacity-1)];
            frame.inL=audio.ch(0)[i]; frame.inR=audio.ch(1)[i]; frame.epoch=uint32_t(ticket>>32);
        }
    }
    void end(const AudioBuffer& audio) noexcept {
        if(!pending_ || pending_!=audio.frames) return;
        const auto w=head_.load(std::memory_order_relaxed);
        for(int i=0;i<audio.frames;++i) {
            auto& frame=samples_[(w+i)&(capacity-1)];
            frame.outL=audio.ch(0)[i]; frame.outR=audio.ch(1)[i];
        }
        head_.store(w+pending_,std::memory_order_release);
        pending_=0;
    }
private:
    std::unique_ptr<Sample[]> samples_;
    std::atomic<uint64_t> target_{0};
    std::atomic<uint32_t> head_{0},tail_{0},gaps_{0};
    uint32_t epoch_=0;
    int pending_=0;
};
} // namespace ghovlz
