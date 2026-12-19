/*
 * Module: C ABI regular-expression operations used by the std::re source library.
 * Results are copied by Axiom's foreign-function bridge before the next call.
 */
#include "AxiomStd.hpp"
#include <regex>
#include <string>
#include <string_view>

namespace {
thread_local std::string regex_result;
}

AXIOM_C_EXPORT Axiom::Bool axre_valid(Axiom::Str pattern) {
    try {
        (void)std::regex(pattern);
        return true;
    } catch (...) {
        return false;
    }
}

AXIOM_C_EXPORT Axiom::Int axre_bound(Axiom::Str pattern, Axiom::Str text,
                                    Axiom::Int offset, Axiom::Bool end) {
    const std::string_view input(text);
    if (offset < 0 || static_cast<std::uint64_t>(offset) > input.size())
        return -1;
    try {
        const std::regex expression(pattern);
        std::match_results<std::string_view::const_iterator> match;
        const auto begin = input.begin() + static_cast<std::ptrdiff_t>(offset);
        const auto flags = offset == 0 ? std::regex_constants::match_default
                                       : std::regex_constants::match_prev_avail;
        if (!std::regex_search(begin, input.end(), match, expression, flags))
            return -1;
        return offset + match.position() + (end ? match.length() : 0);
    } catch (...) {
        return -2;
    }
}

AXIOM_C_EXPORT Axiom::Bool axre_fullmatch(Axiom::Str pattern, Axiom::Str text) {
    try {
        return std::regex_match(text, std::regex(pattern));
    } catch (...) {
        return false;
    }
}

AXIOM_C_EXPORT Axiom::Str axre_sub(Axiom::Str pattern, Axiom::Str replacement, Axiom::Str text) {
    try {
        regex_result = std::regex_replace(std::string(text), std::regex(pattern), replacement);
        return regex_result.c_str();
    } catch (...) {
        return nullptr;
    }
}

AXIOM_C_EXPORT Axiom::Bool _Faxre_validsb(Axiom::Str pattern) {
    return axre_valid(pattern);
}
AXIOM_C_EXPORT Axiom::Int _Faxre_boundssibi(Axiom::Str pattern, Axiom::Str text,
                                           Axiom::Int offset, Axiom::Bool end) {
    return axre_bound(pattern, text, offset, end);
}
AXIOM_C_EXPORT Axiom::Bool _Faxre_fullmatchssb(Axiom::Str pattern, Axiom::Str text) {
    return axre_fullmatch(pattern, text);
}
AXIOM_C_EXPORT Axiom::Str _Faxre_subssss(Axiom::Str pattern, Axiom::Str replacement,
                                        Axiom::Str text) {
    return axre_sub(pattern, replacement, text);
}
