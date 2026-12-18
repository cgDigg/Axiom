/*
 * Module: Portable byte serialization and reconstruction helpers.
 */

#pragma once
#include <bit>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace axiom::detail {
static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559 &&
                  std::numeric_limits<double>::digits == 53 &&
                  std::numeric_limits<double>::max_exponent == 1024,
              "binary float conversion requires IEEE 754 binary64");
using BinaryBytes = std::vector<std::uint64_t>;

inline void validate_bytes(const BinaryBytes &bytes) {
    if (bytes.size() > 65536)
        throw std::length_error("byte list exceeds 65536 elements");
    for (auto byte : bytes)
        if (byte > 255)
            throw std::invalid_argument("byte list values must be in 0..255");
}

inline void validate_binary_int(std::int64_t value) {
    if (value < -4294967296LL || value > 4294967296LL)
        throw std::invalid_argument("binary int value outside Axiom int range");
}

inline BinaryBytes encode_word(std::uint64_t bits) {
    BinaryBytes result(8);
    for (unsigned index = 0; index < 8; ++index)
        result[index] = (bits >> (index * 8)) & 255;
    return result;
}

inline std::uint64_t decode_word(const BinaryBytes &bytes) {
    validate_bytes(bytes);
    if (bytes.size() != 8)
        throw std::invalid_argument("int/float conversion requires exactly 8 bytes");
    std::uint64_t bits{};
    for (unsigned index = 0; index < 8; ++index)
        bits |= bytes[index] << (index * 8);
    return bits;
}

inline BinaryBytes encode_int(std::int64_t value) {
    validate_binary_int(value);
    return encode_word(std::bit_cast<std::uint64_t>(value));
}

inline std::int64_t decode_int(const BinaryBytes &bytes) {
    const auto value = std::bit_cast<std::int64_t>(decode_word(bytes));
    validate_binary_int(value);
    return value;
}

inline BinaryBytes encode_float(double value) {
    static_assert(sizeof(double) == 8);
    return encode_word(std::bit_cast<std::uint64_t>(value));
}

inline double decode_float(const BinaryBytes &bytes) {
    return std::bit_cast<double>(decode_word(bytes));
}

inline std::uint64_t decode_single(const BinaryBytes &bytes, bool boolean = false) {
    validate_bytes(bytes);
    if (bytes.size() != 1)
        throw std::invalid_argument("bool/byte conversion requires exactly 1 byte");
    if (boolean && bytes[0] > 1)
        throw std::invalid_argument("binary bool must be 0 or 1");
    return bytes[0];
}

inline BinaryBytes encode_text(const std::string &text, std::size_t limit = 65536) {
    if (text.size() > limit)
        throw std::length_error("text exceeds binary conversion capacity");
    BinaryBytes result;
    result.reserve(text.size());
    for (unsigned char byte : text)
        result.push_back(byte);
    return result;
}

inline std::string decode_text(const BinaryBytes &bytes, std::size_t limit = 65536) {
    validate_bytes(bytes);
    if (bytes.size() > limit)
        throw std::length_error("byte list exceeds target text capacity");
    std::string result;
    result.reserve(bytes.size());
    for (auto byte : bytes)
        result.push_back(static_cast<char>(byte));
    return result;
}
} // namespace axiom::detail
