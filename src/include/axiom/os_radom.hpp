/*
 * Module: Platform-independent bounded random-number helper.
 */

#pragma once

#include <cstdint>
#include <atomic>
#include <stdexcept>
#if defined(_MSC_VER) && (defined(_M_IX86) || defined(_M_X64))
#include <intrin.h>
#elif defined(__i386__) || defined(__x86_64__)
#include <x86intrin.h>
#else
#include <chrono>
#endif

namespace axiom::detail {
inline std::uint32_t os_radom_bound(std::int64_t bound) {
    if (bound <= 0 || bound > 4294967295LL) {
        throw std::invalid_argument("os.radom bound must be in 1..4294967295");
    }
    return static_cast<std::uint32_t>(bound);
}

inline std::uint64_t os_timestamp_counter() noexcept {
#if (defined(_MSC_VER) && (defined(_M_IX86) || defined(_M_X64))) || defined(__i386__) ||           \
    defined(__x86_64__)
    // The intrinsic combines EDX:EAX into the full unsigned 64-bit counter.
    // Unlike MSVC's 32-bit inline assembly, it also works in x64 builds.
    return __rdtsc();
#else
    return static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
#endif
}

// SplitMix64's public-domain reference by Sebastiano Vigna:
// https://prng.di.unimi.it/splitmix64.c
inline std::uint64_t os_radom_mix(std::uint64_t value) noexcept {
    value = (value ^ (value >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    value = (value ^ (value >> 27)) * UINT64_C(0x94d049bb133111eb);
    return value ^ (value >> 31);
}

inline std::uint64_t os_radom_next() noexcept {
    static std::atomic<std::uint64_t> state{os_timestamp_counter()};
    constexpr auto increment = UINT64_C(0x9e3779b97f4a7c15);
    return os_radom_mix(state.fetch_add(increment, std::memory_order_relaxed) + increment);
}

template <class Next> inline std::int64_t os_radom_sample(std::int64_t bound, Next next) {
    const auto divisor = static_cast<std::uint64_t>(os_radom_bound(bound));
    // Discard the incomplete bucket: the accepted 64-bit interval has a
    // length exactly divisible by bound. Unsigned subtraction wraps by design.
    const auto threshold = (std::uint64_t{0} - divisor) % divisor;
    for (;;) {
        const auto bits = next();
        if (bits >= threshold) {
            return static_cast<std::int64_t>(bits % divisor);
        }
    }
}

// A timestamp-seeded, thread-safe PRNG. Not cryptographically secure.
inline std::int64_t os_radom(std::int64_t bound) {
    return os_radom_sample(bound, [] {
        return os_radom_next();
    });
}
} // namespace axiom::detail
