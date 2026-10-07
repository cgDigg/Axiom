#pragma once
#include <bit>
#include <cstdint>
#include <stdexcept>
#include <string_view>

namespace axiom::detail {
constexpr bool is_bitwise(std::string_view operation) {
    return operation == "&" || operation == "|" || operation == "^";
}

// Operate on explicit 64-bit two's-complement patterns, not host int widths.
constexpr std::int64_t bitwise_value(std::string_view operation,
    std::int64_t left, std::int64_t right) {
    const auto a = std::bit_cast<std::uint64_t>(left);
    const auto b = std::bit_cast<std::uint64_t>(right);
    std::uint64_t result{};
    if (operation == "&") result = a & b;
    else if (operation == "|") result = a | b;
    else if (operation == "^") result = a ^ b;
    else throw std::invalid_argument("unknown bitwise operation");
    return std::bit_cast<std::int64_t>(result);
}
}
