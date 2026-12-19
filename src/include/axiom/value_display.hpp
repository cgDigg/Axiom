/*
 * Module: Value formatting helpers used by interactive inspection interfaces.
 */

#pragma once
#include "bytecode.hpp"
#include "language.hpp"
#include <algorithm>
#include <bit>
#include <iomanip>
#include <limits>
#include <ostream>
#include <sstream>
#include <string>
#include <unordered_set>

// Shared value display for the debugger and the source REPL.
// Text and hexadecimal forms are shown separately: `<kind> <text> | hex <bytes>`.
// Objects are shown as structs followed by their associated member functions.
namespace axiom::display {
struct Options {
    const char *empty_text{"<empty>"};
    std::size_t max_elements{32};
    unsigned max_depth{4};
    bool include_debug_metadata{};
};

inline std::string hex_bytes(const std::string &text) {
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (std::size_t index = 0; index < text.size(); ++index)
        out << (index ? " " : "") << std::setw(2)
            << static_cast<unsigned>(static_cast<unsigned char>(text[index]));
    return out.str();
}

inline std::string hex_word(std::uint64_t value) {
    std::ostringstream out;
    out << "0x" << std::hex << std::setfill('0') << std::setw(16) << value;
    return out.str();
}

inline std::string escaped(const std::string &text) {
    std::string output = "\"";
    constexpr char digits[] = "0123456789abcdef";
    for (const unsigned char c : text) {
        if (c == '\n')
            output += "\\n";
        else if (c == '\r')
            output += "\\r";
        else if (c == '\t')
            output += "\\t";
        else if (c == 0)
            output += "\\0";
        else if (c == '\\' || c == '"') {
            output += '\\';
            output += static_cast<char>(c);
        } else if (c < 32 || c == 127) {
            output += "\\x";
            output += digits[c >> 4];
            output += digits[c & 15];
        } else
            output += static_cast<char>(c);
    }
    return output + '"';
}

inline void write(std::ostream &out, const bytecode::Program &program, const Value &value,
                  const Options &options = {}, unsigned depth = 0);

inline std::string field_label(const bytecode::Program &program, const std::string &type,
                               std::size_t index) {
    for (const auto &record : program.debug_records) {
        if (record.symbol != type || record.column != index ||
            !record.annotations.starts_with("@field "))
            continue;
        std::istringstream input(record.annotations.substr(7));
        std::string name, field_type;
        if (input >> std::quoted(name) >> std::quoted(field_type))
            return name + ": " + field_type;
    }
    return "member[" + std::to_string(index) + "]";
}

inline void write_methods(std::ostream &out, const bytecode::Program &program,
                          const std::string &type, bool include_debug_metadata = true) {
    out << " methods: ";
    bool any = false;
    auto add = [&](const std::string &method) {
        out << (any ? ", " : "") << method;
        any = true;
    };
    std::unordered_set<std::string> visited, signatures;
    for (auto owner = type; !owner.empty() && visited.insert(owner).second;) {
        std::string base;
        bool described = false;
        for (const auto &record : program.debug_records) {
            if (!include_debug_metadata || record.symbol != owner)
                continue;
            if (record.annotations.starts_with("@type "))
                base = record.annotations.substr(6);
            if (record.annotations.starts_with("@method ")) {
                described = true;
                auto signature = record.annotations.substr(8);
                if (signatures.insert(signature).second)
                    add(signature);
            }
        }
        if (!described) {
            const auto marker = space_symbol(owner) + std::string(symbol_separator) + "_F";
            for (const auto &function : program.functions)
                if (function.symbol.starts_with(marker) || function.symbol.starts_with("_NI" + marker))
                    add(function.name + "()");
        }
        owner = std::move(base);
    }
    if (!any)
        out << "<none available>";
}

inline void write_object(std::ostream &out, const bytecode::Program &program,
                         const ObjectValue &object, const Options &options, unsigned depth) {
    out << "struct " << object.type_name << " {";
    if (depth >= options.max_depth) {
        out << " ... }";
        return;
    }
    const auto count = std::min(options.max_elements, object.members.size());
    for (std::size_t index = 0; index < count; ++index) {
        const auto label = options.include_debug_metadata
                               ? field_label(program, object.type_name, index)
                               : "member[" + std::to_string(index) + "]";
        out << (index ? ", " : " ") << label << " = ";
        write(out, program, object.members[index], options, depth + 1);
    }
    if (count < object.members.size())
        out << (count ? ", ..." : " ...");
    out << (object.members.empty() ? "}" : " }");
    write_methods(out, program, object.type_name, options.include_debug_metadata);
}

inline void write(std::ostream &out, const bytecode::Program &program, const Value &value,
                  const Options &options, unsigned depth) {
    std::visit(
        [&](const auto &item) {
            using T = std::decay_t<decltype(item)>;
            if constexpr (std::is_same_v<T, std::monostate>)
                out << options.empty_text;
            else if constexpr (std::is_same_v<T, bool>)
                out << "bool " << (item ? "true" : "false") << " | hex " << (item ? "0x01" : "0x00");
            else if constexpr (std::is_same_v<T, std::int64_t>)
                out << "int " << item << " | hex " << hex_word(static_cast<std::uint64_t>(item));
            else if constexpr (std::is_same_v<T, std::uint64_t>)
                out << "unsigned int " << item << " | hex " << hex_word(item);
            else if constexpr (std::is_same_v<T, double>) {
                out << "float " << std::setprecision(std::numeric_limits<double>::max_digits10)
                    << item << " | hex " << hex_word(std::bit_cast<std::uint64_t>(item));
            } else if constexpr (std::is_same_v<T, std::string>)
                out << "str " << escaped(item) << " | hex(" << item.size() << ") " << hex_bytes(item);
            else if constexpr (std::is_same_v<T, FunctionValue>)
                out << "function " << item.index << " | hex " << hex_word(item.index);
            else if constexpr (std::is_same_v<T, std::shared_ptr<ArrayValue>>) {
                if (!item)
                    out << options.empty_text;
                else if (depth >= options.max_depth)
                    out << "array[" << item->elements.size() << "] ...";
                else {
                    out << "array[" << item->elements.size() << "] [";
                    const auto shown = std::min(options.max_elements, item->elements.size());
                    for (std::size_t index = 0; index < shown; ++index) {
                        out << (index ? ", " : " ");
                        write(out, program, item->elements[index], options, depth + 1);
                    }
                    if (shown < item->elements.size())
                        out << ", ...";
                    out << (item->elements.empty() ? "]" : " ]");
                }
            } else {
                if (!item)
                    out << options.empty_text;
                else if (item->type_name.starts_with("__axiom_nullable_") &&
                         item->members.size() == 2) {
                    const auto *present = std::get_if<bool>(&item->members[0]);
                    if (present && *present && depth < options.max_depth)
                        write(out, program, item->members[1], options, depth + 1);
                    else
                        out << options.empty_text;
                } else
                    write_object(out, program, *item, options, depth);
            }
        },
        value);
}

inline std::string to_string(const bytecode::Program &program, const Value &value,
                             const Options &options = {}) {
    std::ostringstream out;
    write(out, program, value, options);
    return out.str();
}
} // namespace axiom::display
