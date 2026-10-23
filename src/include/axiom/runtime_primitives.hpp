#pragma once
#include <cstdint>

namespace axiom::detail {
// Inputs are validated unsigned scalars. No VM state, allocation or callbacks cross this ABI.
std::uint32_t runtime_crc32_step(std::uint32_t crc, std::uint8_t byte) noexcept;
bool runtime_uses_axiom() noexcept;
} // namespace axiom::detail
