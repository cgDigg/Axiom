/*
 * Module: Metadata for deferred dependency resolution.
 */

#pragma once
#include <stdexcept>
#include <string>
#include <string_view>

namespace axiom::detail {
inline constexpr std::string_view dynamic_import_prefix = "dimport|";

struct DynamicImportSpec {
    std::string alias;
    std::string path;
};

inline bool valid_dynamic_alias(std::string_view alias) {
    const auto letter = [](char value) {
        return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') || value == '_';
    };
    if (alias.empty() || !letter(alias.front()))
        return false;
    for (const auto character : alias)
        if (!letter(character) && !(character >= '0' && character <= '9'))
            return false;
    return true;
}

inline bool is_dynamic_import(std::string_view value) {
    return value.starts_with(dynamic_import_prefix);
}

inline std::string dynamic_import_dependency(std::string_view alias, std::string_view path) {
    if (!valid_dynamic_alias(alias) || path.empty() || path.find('|') != path.npos ||
        path.find('\0') != path.npos) {
        throw std::invalid_argument("invalid dynamic import alias or library path");
    }
    return std::string(dynamic_import_prefix) + std::string(alias) + '|' + std::string(path);
}

inline DynamicImportSpec parse_dynamic_import(std::string_view value) {
    if (!is_dynamic_import(value)) {
        throw std::invalid_argument("invalid dynamic import dependency");
    }
    value.remove_prefix(dynamic_import_prefix.size());
    const auto separator = value.find('|');
    if (separator == value.npos) {
        throw std::invalid_argument("invalid dynamic import dependency");
    }
    DynamicImportSpec result{std::string(value.substr(0, separator)),
                             std::string(value.substr(separator + 1))};
    (void)dynamic_import_dependency(result.alias, result.path);
    return result;
}
} // namespace axiom::detail
