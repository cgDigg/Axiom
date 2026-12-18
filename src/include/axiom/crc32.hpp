/*
 * Module: CRC32 helpers used for binary integrity and runtime checksums.
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#if defined(AXIOM_RUNTIME_REWRITE) && defined(AXIOM_RUNTIME_EXPERIMENTAL_KERNELS)
#include "axiom/runtime_primitives.hpp"
#endif

namespace axiom::detail {
// CRC-32/IEEE (reflected polynomial, initial and final XOR 0xffffffff).
// Parameters correspond to the gzip CRC described by RFC 1952.
inline constexpr auto crc32_table = [] {
    std::array<std::uint32_t, 256> table{};
    for (std::size_t index = 0; index < table.size(); ++index) {
        auto value = static_cast<std::uint32_t>(index);
        for (unsigned bit = 0; bit < 8; ++bit) {
            value = (value >> 1) ^ ((value & 1u) ? UINT32_C(0xedb88320) : 0u);
        }
        table[index] = value;
    }
    return table;
}();

template <class ByteAt> inline std::uint32_t crc32_ieee(std::size_t length, ByteAt byte_at) {
    if (length > 65536)
        throw std::length_error("crc32 List<byte> exceeds 65536 elements");
    std::uint32_t crc = UINT32_MAX;
    for (std::size_t index = 0; index < length; ++index) {
        // Validate before narrowing, including negative signed input supplied
        // by a VM host (which becomes a large unsigned value here).
        const auto byte = static_cast<std::uint64_t>(byte_at(index));
        if (byte > 255)
            throw std::invalid_argument("crc32 requires byte values in 0..255");
#if defined(AXIOM_RUNTIME_REWRITE) && defined(AXIOM_RUNTIME_EXPERIMENTAL_KERNELS)
        crc = runtime_crc32_step(crc, static_cast<std::uint8_t>(byte));
#else
        crc = crc32_table[(crc ^ static_cast<std::uint32_t>(byte)) & 255u] ^ (crc >> 8);
#endif
    }
    return crc ^ UINT32_MAX;
}
} // namespace axiom::detail
