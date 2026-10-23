#include "axiom/runtime_primitives.hpp"
#include <algorithm>

#ifdef AXIOM_RUNTIME_REWRITE
// Named scalar entry points are independent of function/export order.
// Each trampoline resets AOT call depth and follows the host x64 ABI.
extern "C" std::int64_t axiom_cabi_Faxiom_vm_crc32_stepiii(std::int64_t crc, std::int64_t byte);
extern "C" std::int64_t axiom_cabi_Faxiom_vm_miniii(std::int64_t a, std::int64_t b);
extern "C" std::int64_t axiom_cabi_Faxiom_vm_maxiii(std::int64_t a, std::int64_t b);
extern "C" std::int64_t axiom_cabi_Faxiom_vm_byte_notii(std::int64_t byte);
extern "C" std::int64_t axiom_cabi_Faxiom_vm_byte_shiftiibi(std::int64_t byte, std::int64_t count,
                                                            bool left);
#endif

namespace axiom::detail {
std::uint32_t runtime_crc32_step(std::uint32_t crc, std::uint8_t byte) noexcept {
#ifdef AXIOM_RUNTIME_REWRITE
    return static_cast<std::uint32_t>(axiom_cabi_Faxiom_vm_crc32_stepiii(crc, byte));
#else
    crc ^= byte;
    for (unsigned bit = 0; bit < 8; ++bit)
        crc = (crc >> 1) ^ ((crc & 1u) ? UINT32_C(0xedb88320) : 0u);
    return crc;
#endif
}

std::int64_t runtime_min(std::int64_t a, std::int64_t b) noexcept {
#ifdef AXIOM_RUNTIME_REWRITE
    return axiom_cabi_Faxiom_vm_miniii(a, b);
#else
    return std::min(a, b);
#endif
}

std::int64_t runtime_max(std::int64_t a, std::int64_t b) noexcept {
#ifdef AXIOM_RUNTIME_REWRITE
    return axiom_cabi_Faxiom_vm_maxiii(a, b);
#else
    return std::max(a, b);
#endif
}

std::uint8_t runtime_byte_not(std::uint8_t byte) noexcept {
#ifdef AXIOM_RUNTIME_REWRITE
    return static_cast<std::uint8_t>(axiom_cabi_Faxiom_vm_byte_notii(byte));
#else
    return static_cast<std::uint8_t>(byte ^ 255u);
#endif
}

std::uint8_t runtime_byte_shift(std::uint8_t byte, std::uint64_t count, bool left) noexcept {
#ifdef AXIOM_RUNTIME_REWRITE
    // Saturation preserves the >=8 rule without passing non-Axiom integers over the ABI.
    const auto bounded = static_cast<std::int64_t>(count < 8 ? count : 8);
    return static_cast<std::uint8_t>(axiom_cabi_Faxiom_vm_byte_shiftiibi(byte, bounded, left));
#else
    if (count >= 8)
        return 0;
    return static_cast<std::uint8_t>(left ? byte << count : byte >> count);
#endif
}

bool runtime_uses_axiom() noexcept {
#ifdef AXIOM_RUNTIME_REWRITE
    return true;
#else
    return false;
#endif
}
} // namespace axiom::detail
