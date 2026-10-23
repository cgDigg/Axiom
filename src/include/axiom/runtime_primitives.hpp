#pragma once
#include <cstdint>

namespace axiom::detail {
// Only scalar values cross this ABI: no VM state, allocation or callbacks.
std::uint32_t runtime_crc32_step(std::uint32_t crc, std::uint8_t byte) noexcept;
std::int64_t runtime_min(std::int64_t a, std::int64_t b) noexcept;
std::int64_t runtime_max(std::int64_t a, std::int64_t b) noexcept;
std::uint8_t runtime_byte_not(std::uint8_t byte) noexcept;
// Count is nonnegative; byte input is validated before narrowing.
std::uint8_t runtime_byte_shift(std::uint8_t byte, std::uint64_t count, bool left) noexcept;
bool runtime_uses_axiom() noexcept;
} // namespace axiom::detail
