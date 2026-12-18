/*
 * Module: Shared interfaces to scalar primitive algorithms.
 */

#pragma once
#include <cstdint>
#include <string_view>
#include <string>

namespace axiom::detail {
// Only scalar values cross this ABI: no VM state, allocation or callbacks.
std::uint32_t runtime_crc32_step(std::uint32_t crc, std::uint8_t byte) noexcept;
std::int64_t runtime_min(std::int64_t a, std::int64_t b) noexcept;
std::int64_t runtime_max(std::int64_t a, std::int64_t b) noexcept;
std::uint8_t runtime_byte_not(std::uint8_t byte) noexcept;
// Count is nonnegative; byte input is validated before narrowing.
std::uint8_t runtime_byte_shift(std::uint8_t byte, std::uint64_t count, bool left) noexcept;
// Unsigned-byte lexical order, normalized to -1/0/1 (not Unicode collation).
int runtime_compare_text(std::string_view a, std::string_view b) noexcept;
// Keep view temporaries out of the large, recursive Debug VM dispatch frame.
int runtime_compare_strings(const std::string &a, const std::string &b) noexcept;

struct RuntimeTextMatch {
    std::size_t position{std::string_view::npos};
    std::size_t next{std::string_view::npos};
};

// The Axiom backend handles 1..4-byte patterns. Other lengths retain C++ find semantics.
RuntimeTextMatch runtime_find_character(std::string_view text, std::string_view pattern,
                                        std::size_t start = 0);
// Reports the selected execution backend, not merely whether candidate objects are linked.
bool runtime_uses_axiom() noexcept;
} // namespace axiom::detail
