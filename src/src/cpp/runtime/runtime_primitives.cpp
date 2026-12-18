/*
 * Module: Selects scalar runtime primitive implementations while preserving
 * the public value and range contracts.
 */

#include "axiom/runtime_primitives.hpp"
#include "axiom/crc32.hpp"
#include <algorithm>
#include <stdexcept>

#ifdef AXIOM_RUNTIME_REWRITE
// Named scalar entry points are independent of function/export order.
// Each trampoline resets AOT call depth and follows the host x64 ABI.
extern "C" std::int64_t axiom_cabi_Faxiom_vm_crc32_stepiii(std::int64_t crc, std::int64_t byte);
extern "C" std::int64_t axiom_cabi_Faxiom_vm_miniii(std::int64_t a, std::int64_t b);
extern "C" std::int64_t axiom_cabi_Faxiom_vm_maxiii(std::int64_t a, std::int64_t b);
extern "C" std::int64_t axiom_cabi_Faxiom_vm_byte_notii(std::int64_t byte);
extern "C" std::int64_t axiom_cabi_Faxiom_vm_byte_shiftiibi(std::int64_t byte, std::int64_t count,
                                                            bool left);
extern "C" std::int64_t axiom_cabi_Faxiom_vm_compare_bytesiiii(std::int64_t a, std::int64_t b,
                                                               std::int64_t count);
extern "C" std::int64_t axiom_cabi_Faxiom_vm_find_characteriiiiii(std::int64_t first,
                                                                  std::int64_t second,
                                                                  std::int64_t candidates,
                                                                  std::int64_t pattern,
                                                                  std::int64_t width);
#endif

namespace axiom::detail {
#if defined(AXIOM_RUNTIME_REWRITE) && defined(AXIOM_RUNTIME_EXPERIMENTAL_KERNELS)
#define AXIOM_SELECT_KERNELS 1
#endif
std::uint32_t runtime_crc32_step(std::uint32_t crc, std::uint8_t byte) noexcept {
#ifdef AXIOM_SELECT_KERNELS
    return static_cast<std::uint32_t>(axiom_cabi_Faxiom_vm_crc32_stepiii(crc, byte));
#else
    return crc32_table[(crc ^ byte) & 255u] ^ (crc >> 8);
#endif
}

std::int64_t runtime_min(std::int64_t a, std::int64_t b) noexcept {
#ifdef AXIOM_SELECT_KERNELS
    return axiom_cabi_Faxiom_vm_miniii(a, b);
#else
    return std::min(a, b);
#endif
}

std::int64_t runtime_max(std::int64_t a, std::int64_t b) noexcept {
#ifdef AXIOM_SELECT_KERNELS
    return axiom_cabi_Faxiom_vm_maxiii(a, b);
#else
    return std::max(a, b);
#endif
}

std::uint8_t runtime_byte_not(std::uint8_t byte) noexcept {
#ifdef AXIOM_SELECT_KERNELS
    return static_cast<std::uint8_t>(axiom_cabi_Faxiom_vm_byte_notii(byte));
#else
    return static_cast<std::uint8_t>(byte ^ 255u);
#endif
}

std::uint8_t runtime_byte_shift(std::uint8_t byte, std::uint64_t count, bool left) noexcept {
#ifdef AXIOM_SELECT_KERNELS
    // Saturation preserves the >=8 rule without passing non-Axiom integers over the ABI.
    const auto bounded = static_cast<std::int64_t>(count < 8 ? count : 8);
    return static_cast<std::uint8_t>(axiom_cabi_Faxiom_vm_byte_shiftiibi(byte, bounded, left));
#else
    if (count >= 8)
        return 0;
    return static_cast<std::uint8_t>(left ? byte << count : byte >> count);
#endif
}

#ifdef AXIOM_SELECT_KERNELS
namespace {
std::uint32_t pack_text(std::string_view text, std::size_t start, std::size_t count) noexcept {
    std::uint32_t word{};
    count = std::min(count, text.size() - start);
    for (std::size_t index = 0; index < count; ++index)
        word |= static_cast<std::uint32_t>(static_cast<unsigned char>(text[start + index]))
                << (index * 8);
    return word;
}
} // namespace
#endif

int runtime_compare_text(std::string_view a, std::string_view b) noexcept {
#ifdef AXIOM_SELECT_KERNELS
    const auto common = std::min(a.size(), b.size());
    for (std::size_t offset = 0; offset < common;) {
        const auto count = std::min<std::size_t>(4, common - offset);
        const auto order = axiom_cabi_Faxiom_vm_compare_bytesiiii(pack_text(a, offset, count),
                                                                  pack_text(b, offset, count),
                                                                  static_cast<std::int64_t>(count));
        if (order != 0)
            return order < 0 ? -1 : 1;
        offset += count;
    }
    return a.size() == b.size() ? 0 : a.size() < b.size() ? -1 : 1;
#else
    const auto order = a.compare(b);
    return order == 0 ? 0 : order < 0 ? -1 : 1;
#endif
}

int runtime_compare_strings(const std::string &a, const std::string &b) noexcept {
    return runtime_compare_text(std::string_view(a), std::string_view(b));
}

RuntimeTextMatch runtime_find_character(std::string_view text, std::string_view pattern,
                                        std::size_t start) {
#ifdef AXIOM_SELECT_KERNELS
    if (!pattern.empty() && pattern.size() <= 4) {
        if (pattern.size() > text.size() || start > text.size() - pattern.size())
            return {};
        const auto last = text.size() - pattern.size();
        const auto packed_pattern = pack_text(pattern, 0, pattern.size());
        for (auto base = start; base <= last;) {
            const auto candidates = std::min<std::size_t>(4, last - base + 1);
            const auto tail = base + std::min<std::size_t>(4, text.size() - base);
            const auto encoded = axiom_cabi_Faxiom_vm_find_characteriiiiii(
                pack_text(text, base, 4), pack_text(text, tail, 3),
                static_cast<std::int64_t>(candidates), packed_pattern,
                static_cast<std::int64_t>(pattern.size()));
            if (encoded >= 0) {
                const auto position = static_cast<std::size_t>(encoded & 3);
                const auto next = static_cast<std::size_t>(encoded >> 2);
                if (position >= candidates || next != position + pattern.size() ||
                    next > text.size() - base)
                    throw std::logic_error("invalid Axiom text match result");
                return {base + position, base + next};
            }
            if (encoded != -1)
                throw std::logic_error("invalid Axiom text match sentinel");
            base += candidates;
        }
        return {};
    }
#endif
    const auto found = text.find(pattern, start);
    return found == std::string_view::npos ? RuntimeTextMatch{}
                                           : RuntimeTextMatch{found, found + pattern.size()};
}

bool runtime_uses_axiom() noexcept {
#ifdef AXIOM_SELECT_KERNELS
    return true;
#else
    return false;
#endif
}
} // namespace axiom::detail
