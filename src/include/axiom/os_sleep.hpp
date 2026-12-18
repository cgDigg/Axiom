/*
 * Module: Portable millisecond sleep implementation.
 */

#pragma once

#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <thread>

namespace axiom::detail {
inline std::chrono::milliseconds os_sleep_duration(std::int64_t milliseconds) {
    // Validate before converting: host/extension callers can supply values
    // outside Axiom's int range, even though source literals cannot.
    if (milliseconds < 0 || milliseconds > 4294967296LL) {
        throw std::invalid_argument("os.sleep milliseconds must be in 0..4294967296");
    }
    return std::chrono::milliseconds{milliseconds};
}

inline void os_sleep(std::int64_t milliseconds) {
    const auto duration = os_sleep_duration(milliseconds);
    if (duration.count() == 0)
        return;
    // Blocks only the current thread; the OS may resume it later than requested.
    // A 64-bit duration avoids narrowing large values to a 32-bit OS timeout.
    std::this_thread::sleep_for(duration);
}
} // namespace axiom::detail
