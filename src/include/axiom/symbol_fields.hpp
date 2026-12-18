/*
 * Module: Shared definitions of library symbol-table fields.
 */

#pragma once
#include <string>

namespace axiom::detail {
// A pipe is a legal operator name but the separator in .symbol records.
inline std::string encode_symbol_field(std::string value) {
    for (std::size_t at = 0; (at = value.find('|', at)) != std::string::npos; at += 3)
        value.replace(at, 1, "%7C");
    return value;
}

inline std::string decode_symbol_field(std::string value) {
    for (std::size_t at = 0; (at = value.find("%7C", at)) != std::string::npos; ++at)
        value.replace(at, 3, "|");
    return value;
}
} // namespace axiom::detail
