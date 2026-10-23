#include "axiom/runtime_primitives.hpp"

#ifdef AXIOM_RUNTIME_REWRITE
// This module deliberately has one public Axiom function: AOT export ordinal zero.
// Its scalar export trampoline resets AOT call depth and follows the host x64 ABI.
extern "C" std::int64_t axiom_export_0(std::int64_t crc, std::int64_t byte);
#endif

namespace axiom::detail {
std::uint32_t runtime_crc32_step(std::uint32_t crc, std::uint8_t byte) noexcept {
#ifdef AXIOM_RUNTIME_REWRITE
    return static_cast<std::uint32_t>(axiom_export_0(crc, byte));
#else
    crc ^= byte;
    for (unsigned bit = 0; bit < 8; ++bit)
        crc = (crc >> 1) ^ ((crc & 1u) ? UINT32_C(0xedb88320) : 0u);
    return crc;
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
