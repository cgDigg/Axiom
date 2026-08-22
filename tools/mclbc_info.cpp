#include "mclang/bytecode.hpp"

#include <cstdint>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

std::optional<std::string> scalar_name(char code) {
    switch (code) {
        case 'i': return "int";
        case 'f': return "float";
        case 's': return "str";
        case 'b': return "bool";
        case 'y': return "byte";
        case 'v': return "void";
        default: return std::nullopt;
    }
}

std::string encoded(std::string_view value) {
    return "encoded[" + std::string(value) + "]";
}

std::optional<std::pair<std::string, std::size_t>> builtin_at(std::string_view codes,
                                                              std::size_t offset) {
    if (offset >= codes.size()) return std::nullopt;
    const auto base = scalar_name(codes[offset]);
    if (!base) return std::nullopt;
    std::size_t used = 1;
    std::string type = *base;
    if (offset + used < codes.size() && codes[offset + used] == 'a') {
        type += "[]";
        ++used;
    }
    return std::pair{type, used};
}

std::size_t explicit_parameter_count(const mclang::bytecode::Function& function) {
    const bool has_self = (function.flags & 1u) != 0;
    if (has_self && function.parameter_count != 0) return function.parameter_count - 1;
    return function.parameter_count;
}

std::optional<std::pair<std::string, std::size_t>> return_type(
    std::string_view signature, std::uint32_t kind) {
    // TypeKind order from mclang/language.hpp.
    const char expected[] = {'i', 'f', 'b', 's', 'y'};
    if (kind <= 4) {
        if (!signature.empty() && signature.back() == expected[kind])
            return std::pair{*scalar_name(expected[kind]), std::size_t{1}};
        return std::nullopt;
    }
    if (kind == 7 && !signature.empty() && signature.back() == 'v')
        return std::pair{std::string{"void"}, std::size_t{1}};
    if (kind == 6 && signature.size() >= 2 && signature.back() == 'a') {
        const auto base = scalar_name(signature[signature.size() - 2]);
        if (base && *base != "void") return std::pair{*base + "[]", std::size_t{2}};
    }
    return std::nullopt;
}

struct Signature {
    std::vector<std::string> parameters;
    std::string result;
};

Signature decode_signature(const mclang::bytecode::Function& function) {
    const auto marker = function.symbol.rfind("_F");
    if (marker == std::string::npos) return {{encoded("")}, encoded(function.symbol)};
    const auto start = marker + 2 + function.name.size();
    if (start > function.symbol.size()) return {{encoded("")}, encoded(function.symbol)};
    const std::string_view codes(function.symbol.data() + start, function.symbol.size() - start);
    const auto result = return_type(codes, function.return_type);
    const auto count = explicit_parameter_count(function);

    if (!result || result->second > codes.size()) {
        return {{count == 0 ? std::string{} : encoded(codes)}, encoded(codes)};
    }

    const auto parameter_codes = codes.substr(0, codes.size() - result->second);
    Signature signature{{}, result->first};
    std::size_t offset = 0;
    for (std::size_t index = 0; index < count; ++index) {
        const auto type = builtin_at(parameter_codes, offset);
        if (!type) {
            signature.parameters.push_back(encoded(parameter_codes.substr(offset)));
            while (++index < count) signature.parameters.push_back(encoded("?"));
            offset = parameter_codes.size();
            break;
        }
        signature.parameters.push_back(type->first);
        offset += type->second;
    }
    if (offset != parameter_codes.size()) {
        if (signature.parameters.empty()) signature.parameters.push_back(encoded(parameter_codes));
        else signature.parameters.back() = encoded(parameter_codes);
    }
    return signature;
}

std::string join(const std::vector<std::string>& values) {
    std::ostringstream output;
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (index != 0) output << ',';
        output << values[index];
    }
    return output.str();
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: mclbc-info <file.mclbc>\n";
        return 2;
    }
    try {
        const auto program = mclang::bytecode::read_file(argv[1]);
        for (const auto& function : program.functions) {
            const auto signature = decode_signature(function);
            std::cout << "name=" << function.name
                      << " parameters=(" << join(signature.parameters) << ')'
                      << " return=" << signature.result
                      << " address=" << function.code_offset
                      << " variables=" << function.local_count
                      << " instructions=" << function.code_count << '\n';
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "mclbc-info: " << error.what() << '\n';
        return 1;
    }
}

