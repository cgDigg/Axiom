/*
 * Module: Checked shift semantics for supported scalar value representations.
 */

#pragma once
#include <bit>
#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <string>

namespace axiom::detail {
constexpr std::uint64_t shifted_bits(std::uint64_t value, std::int64_t count, bool left,
                                     unsigned width = 64) {
    if (count < 0)
        throw std::invalid_argument("shift count cannot be negative");
    if (count >= width)
        return 0;
    const auto result =
        left ? value << static_cast<unsigned>(count) : value >> static_cast<unsigned>(count);
    return width == 8 ? result & 255 : result;
}

inline std::string shifted_str(const std::string &value, std::int64_t count, bool left) {
    if (count < 0)
        throw std::invalid_argument("shift count cannot be negative");
    const auto width = std::max<std::size_t>(512, value.size());
    std::string result(width, '\0');
    if (static_cast<std::uint64_t>(count) >= width * 8)
        return result;
    const auto bytes = static_cast<std::size_t>(count / 8);
    const auto bits = static_cast<unsigned>(count % 8);
    const auto get = [&](std::size_t index) -> unsigned {
        return index < value.size() ? static_cast<unsigned char>(value[index]) : 0;
    };
    for (std::size_t index = 0; index < width; ++index) {
        unsigned byte{};
        if (left) {
            const auto source = index + bytes;
            if (source < width)
                byte = get(source) << bits;
            if (bits && source + 1 < width)
                byte |= get(source + 1) >> (8 - bits);
        } else if (index >= bytes) {
            const auto source = index - bytes;
            byte = get(source) >> bits;
            if (bits && source > 0)
                byte |= get(source - 1) << (8 - bits);
        }
        result[index] = static_cast<char>(byte & 255);
    }
    return result;
}
} // namespace axiom::detail
