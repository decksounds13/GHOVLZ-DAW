#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>

namespace ghovlz::asio {

// ASIO PCM type numbers have two banks with the same layout. The first
// bank is MSB first, the second LSB first. DSD and reserved IDs are invalid.
inline constexpr bool supported(int type) noexcept {
    const unsigned code = static_cast<unsigned>(type);
    const unsigned kind = code & 15u;
    return code < 32 && (kind <= 4 || (kind >= 8 && kind <= 11));
}

namespace detail {
// Byte access also works for packed 24-bit and unaligned driver buffers.
template<int Bytes>
inline auto load(const unsigned char* p, bool little) noexcept {
    using Word = std::conditional_t<Bytes == 8, std::uint64_t, std::uint32_t>;
    Word value = 0;
    for (int k = 0; k < Bytes; ++k)
        value |= Word(p[little ? k : Bytes - k - 1]) << (8 * k);
    return value;
}

template<int Bytes, class Word>
inline void store(unsigned char* p, bool little, Word value) noexcept {
    for (int k = 0; k < Bytes; ++k)
        p[little ? k : Bytes - k - 1] = static_cast<unsigned char>(value >> (8 * k));
}

inline constexpr unsigned bits(int kind) noexcept {
    constexpr unsigned widths[] = {16, 24, 32, 0, 0, 0, 0, 0, 16, 18, 20, 24};
    return widths[kind];
}
} // namespace detail

inline float read(const void* buffer, int type, int frame) noexcept {
    if (!buffer || frame < 0 || !supported(type)) return 0.f;
    const auto* data = static_cast<const unsigned char*>(buffer);
    const auto index = static_cast<std::size_t>(frame);
    const bool little = type >= 16;
    const int kind = type & 15;
    if (kind == 3) {
        const float value = std::bit_cast<float>(detail::load<4>(data + 4 * index, little));
        return std::isfinite(value) ? value : 0.f;
    }
    if (kind == 4) {
        const double value = std::bit_cast<double>(detail::load<8>(data + 8 * index, little));
        return std::abs(value) <= (std::numeric_limits<float>::max)() ? float(value) : 0.f;
    }
    const auto raw = kind == 0 ? detail::load<2>(data + 2 * index, little)
                   : kind == 1 ? detail::load<3>(data + 3 * index, little)
                               : detail::load<4>(data + 4 * index, little);
    // Narrow PCM in a 32-bit word is right-aligned. Ignore any padding
    // supplied by a driver and recover the sign from the valid bits.
    const std::uint32_t sign = std::uint32_t{1} << (detail::bits(kind) - 1);
    const auto sample = std::int64_t(raw & (sign - 1)) - std::int64_t(raw & sign);
    return float(sample) / float(sign);
}

inline void write(void* buffer, int type, int frame, float value) noexcept {
    if (!buffer || frame < 0 || !supported(type)) return;
    auto* data = static_cast<unsigned char*>(buffer);
    const auto index = static_cast<std::size_t>(frame);
    const bool little = type >= 16;
    const int kind = type & 15;
    value = std::isfinite(value) ? std::clamp(value, -1.f, 1.f) : 0.f;
    if (kind == 3) {
        detail::store<4>(data + 4 * index, little, std::bit_cast<std::uint32_t>(value));
    } else if (kind == 4) {
        detail::store<8>(data + 8 * index, little, std::bit_cast<std::uint64_t>(double(value)));
    } else {
        // Round in a wider type. +1.0 must saturate at INT_MAX even when
        // float(INT_MAX) rounds up to 2^31. The cast sign-extends short PCM.
        const auto scale = std::int64_t{1} << (detail::bits(kind) - 1);
        const auto sample = static_cast<std::int64_t>(double(value) * scale + (value < 0 ? -.5 : .5));
        const auto raw = static_cast<std::uint32_t>((std::min)(sample, scale - 1));
        if (kind == 0) detail::store<2>(data + 2 * index, little, raw);
        else if (kind == 1) detail::store<3>(data + 3 * index, little, raw);
        else detail::store<4>(data + 4 * index, little, raw);
    }
}

inline constexpr int chooseFrames(int requested, int minimum, int maximum,
                                  int preferred, int granularity) noexcept {
    if (minimum <= 0 || maximum < minimum || preferred < minimum ||
        preferred > maximum || granularity < -1) return 0;
    if (minimum == maximum || granularity == 0) return preferred;
    const int target = std::clamp(requested > 0 ? requested : preferred, minimum, maximum);
    std::int64_t lower = minimum, upper;
    if (granularity == -1) {
        while (2 * lower <= target) lower *= 2;
        upper = lower * 2;
    } else {
        lower += ((target - minimum) / granularity) * granularity;
        upper = lower + granularity;
    }
    // In a tie prefer the shorter period for live monitoring.
    return int(upper <= maximum && upper - target < target - lower ? upper : lower);
}

} // namespace ghovlz::asio
