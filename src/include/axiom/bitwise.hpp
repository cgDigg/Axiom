/*
 * Module: Bitwise scalar operations shared by the compiler and execution
 * engines.
 */

#pragma once
#include <bit>
#include <cstdint>
#include <stdexcept>
#include <string_view>

namespace axiom::detail {
constexpr bool is_bitwise(std::string_view operation) {
    return operation == "&" || operation == "|" || operation == "^" || operation == "!";
}

constexpr std::int64_t bitnot_value(std::int64_t input, bool byte = false) {
    if (byte) {
        if (input < 0 || input > 255)
            throw std::out_of_range("byte value outside 0..255");
        return input ^ 255;
    }
    return std::bit_cast<std::int64_t>(~std::bit_cast<std::uint64_t>(input));
}

// Operate on explicit 64-bit two's-complement patterns, not host int widths.
constexpr std::int64_t bitwise_value(std::string_view operation, std::int64_t left,
                                     std::int64_t right) {
    const auto a = std::bit_cast<std::uint64_t>(left);
    const auto b = std::bit_cast<std::uint64_t>(right);
    std::uint64_t result{};
    if (operation == "&")
        result = a & b;
    else if (operation == "|")
        result = a | b;
    else if (operation == "^")
        result = a ^ b;
    else
        throw std::invalid_argument("unknown bitwise operation");
    return std::bit_cast<std::int64_t>(result);
}
} // namespace axiom::detail
