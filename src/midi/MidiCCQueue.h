#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace ghovlz {
struct MidiCC {
    int channel, cc, value;
};

// One MIDI input callback producer and one UI consumer. During normal use preserve
// every event, including short button taps. During UI stalls coalesce further
// moves by controller so a fader's final position always makes it through.
class MidiCCQueue {
    static_assert(std::atomic<uint32_t>::is_always_lock_free);
    static constexpr uint32_t fifoLimit = 512, keys = 16 * 120;
    // At most fifoLimit uncompressed entries, one pending token per key,
    // and one token concurrently being retired by the reader.
    std::array<uint32_t, 4096> ring{};
    std::array<std::atomic<uint32_t>, keys> latest{};
    alignas(64) std::atomic<uint32_t> write{0};
    alignas(64) std::atomic<uint32_t> read{0};

public:
    bool push(int status, int cc, int value) noexcept {
        // CC 120..127 are channel-mode messages, not assignable controls.
        if (status < 0xb0 || status > 0xbf || cc < 0 || cc >= 120 || value < 0 || value > 127)
            return false;
        const uint32_t key = uint32_t((status & 15) * 120 + cc);
        const auto w = write.load(std::memory_order_relaxed);
        uint32_t token = uint32_t(value);
        if (w - read.load(std::memory_order_acquire) >= fifoLimit || latest[key].load(std::memory_order_relaxed)) {
            if (latest[key].exchange(token + 1, std::memory_order_acq_rel)) return true;
            token = 128;
        }
        ring[w % ring.size()] = (key << 8) | token;
        write.store(w + 1, std::memory_order_release);
        return true;
    }

    bool pop(MidiCC& out) noexcept {
        const auto r = read.load(std::memory_order_relaxed);
        if (r == write.load(std::memory_order_acquire)) return false;
        const auto token = ring[r % ring.size()];
        const int key = int(token >> 8);
        int value = int(token & 255);
        if (value == 128) value = int(latest[key].exchange(0, std::memory_order_acq_rel)) - 1;
        out = {key / 120, key % 120, value};
        read.store(r + 1, std::memory_order_release);
        return true;
    }

    // Only called with the MIDI port closed and callbacks stopped.
    void reset() noexcept {
        read.store(0, std::memory_order_relaxed);
        write.store(0, std::memory_order_relaxed);
        for (auto& value : latest) value.store(0, std::memory_order_relaxed);
    }
};
} // namespace ghovlz
