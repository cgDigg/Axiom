#include "axiom/language.hpp"
#include "axiom/library_paths.hpp"
#include "axiom/lto.hpp"
#include "axiom/assembler.hpp"
#include "axiom/dynamic_import.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <cmath>
#include <functional>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <limits>
#include <optional>
#include <regex>
#include <sstream>
#include <type_traits>
#include <unordered_set>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#include <csignal>
#include <csetjmp>
#endif

#include "axiom/os_command.hpp"
#include "axiom/os_radom.hpp"
#include "axiom/os_sleep.hpp"
#include "axiom/crc32.hpp"
#include "axiom/runtime_primitives.hpp"
#include "axiom/binary_bytes.hpp"
#include "axiom/bitwise.hpp"
#include "axiom/shifts.hpp"
#include "axiom/symbol_fields.hpp"

namespace axiom {
namespace {
Type symbol_type(std::string text);
}

const Type Type::unsigned_integer{TypeKind::integer, "unsigned int", std::nullopt};
const Type Type::unsigned_floating{TypeKind::floating, "unsigned float", std::nullopt};
const Type Type::integer{TypeKind::integer, "int", std::nullopt};
const Type Type::floating{TypeKind::floating, "float", std::nullopt};
const Type Type::boolean{TypeKind::boolean, "bool", std::nullopt};
const Type Type::string{TypeKind::string, "str", std::nullopt};
const Type Type::byte{TypeKind::byte, "byte", std::nullopt};
const Type Type::void_type{TypeKind::void_type, "void", std::nullopt};

Type Type::custom(std::string value) {
    if (value.empty())
        throw SourceError("custom type name is empty");
    constexpr std::string_view prefix = "__axiom_model_";
    if (value.starts_with(prefix)) {
        const auto separator = value.find('_', prefix.size());
        const auto length = std::stoul(value.substr(prefix.size(), separator - prefix.size()));
        const auto begin = separator + 1;
        const auto argument_begin = begin + length + 1;
        if (separator == std::string::npos || argument_begin > value.size() ||
            value.at(begin + length) != '_' || (value.size() - argument_begin) % 2 != 0)
            throw SourceError("invalid model type encoding");
        std::string argument;
        for (auto offset = argument_begin; offset < value.size(); offset += 2) {
            unsigned encoded_byte{};
            const auto parsed =
                std::from_chars(value.data() + offset, value.data() + offset + 2, encoded_byte, 16);
            if (parsed.ec != std::errc{} || parsed.ptr != value.data() + offset + 2)
                throw SourceError("invalid model type encoding");
            argument += static_cast<char>(encoded_byte);
        }
        return Type::model(value.substr(begin, length), symbol_type(argument));
    }
    return {TypeKind::custom, std::move(value), std::nullopt};
}

Type Type::model(std::string base, Type argument) {
    if (argument == Type::void_type)
        throw SourceError("model requires a non-void type argument");
    const auto display = argument.display();
    std::string encoded = "__axiom_model_" + std::to_string(base.size()) + "_" + base + "_";
    for (const auto character : display) {
        static constexpr char digits[] = "0123456789abcdef";
        const auto value = static_cast<unsigned char>(character);
        encoded += digits[value >> 4];
        encoded += digits[value & 15];
    }
    Type result{TypeKind::custom, std::move(encoded), std::nullopt};
    result.model_name = std::move(base);
    result.signature.push_back(std::move(argument));
    return result;
}

Type Type::array(Type element, std::optional<std::uint32_t> size) {
    if (element.kind == TypeKind::void_type)
        throw SourceError("void array is invalid");
    Type result{TypeKind::array, element.display(), size, element.qualifier};
    result.allowed_types = element.allowed_types;
    result.signature.push_back(std::move(element));
    return result;
}

Type Type::list(Type element) {
    if (element.kind == TypeKind::void_type)
        throw SourceError("void list is invalid");
    if (element.is_list())
        throw SourceError("nested List is not allowed");
    Type result{TypeKind::list, element.display(), std::nullopt, element.qualifier};
    result.allowed_types = element.allowed_types;
    result.signature.push_back(std::move(element));
    return result;
}

Type Type::generic(std::vector<std::string> allowed) {
    Type result{TypeKind::generic, "auto", std::nullopt};
    result.allowed_types = std::move(allowed);
    return result;
}

Type Type::handle(Type element) {
    if (element == void_type || element.is_handle())
        throw SourceError("handle requires a non-handle, non-void target type");
    Type result{TypeKind::handle, element.display(), std::nullopt, element.qualifier};
    result.allowed_types = element.allowed_types;
    result.signature.push_back(std::move(element));
    return result;
}

Type Type::container(std::vector<std::string> allowed) {
    Type result{TypeKind::container, "container", std::nullopt};
    result.allowed_types = std::move(allowed);
    return result;
}

Type Type::function_handle(std::vector<Type> signature) {
    if (signature.empty())
        throw SourceError("fhandle requires an explicit return type");
    std::function<bool(const Type &)> generic = [&](const Type &type) {
        if (type.is_generic())
            return true;
        if (type.is_array() || type.is_handle())
            return generic(type.element_type());
        return std::any_of(type.signature.begin(), type.signature.end(), generic);
    };
    Type result{TypeKind::fhandle, "fhandle<", std::nullopt};
    for (std::size_t index = 0; index < signature.size(); ++index) {
        if (generic(signature[index]) || (index && signature[index] == void_type)) {
            throw SourceError("fhandle signature requires concrete types and non-void parameters");
        }
        if (index)
            result.name += ",";
        result.name += signature[index].display();
    }
    result.name += ">";
    result.signature = std::move(signature);
    return result;
}

Type Type::nullable(Type element) {
    if (element == void_type || element.is_nullable() || element.is_handle())
        throw SourceError("nullable requires a non-void, non-handle, non-nullable type");
    Type result{TypeKind::nullable, element.display(), std::nullopt};
    result.signature.push_back(std::move(element));
    return result;
}

Type Type::element_type() const {
    if (is_nullable() || ((is_array() || is_handle()) && !signature.empty()))
        return signature.at(0);
    if (!is_array() && !is_handle())
        throw SourceError("type has no element type");
    std::function<Type(std::string)> parse = [&](std::string value) -> Type {
        if (value.ends_with("?"))
            return nullable(parse(value.substr(0, value.size() - 1)));
        if (value.starts_with("fhandle<"))
            return symbol_type(std::move(value));
        if (value.starts_with("List<") && value.ends_with(">"))
            return list(parse(value.substr(5, value.size() - 6)));
        if (value.starts_with("handle<") && value.ends_with(">"))
            return handle(parse(value.substr(7, value.size() - 8)));
        if (value.starts_with("container<") && value.ends_with(">")) {
            std::vector<std::string> allowed;
            std::stringstream input(value.substr(10, value.size() - 11));
            for (std::string item; std::getline(input, item, ',');)
                allowed.push_back(std::move(item));
            return container(std::move(allowed));
        }
        if (value == "container")
            return container();
        if (value.starts_with("auto<") && value.ends_with(">")) {
            std::vector<std::string> allowed;
            std::stringstream input(value.substr(5, value.size() - 6));
            for (std::string item; std::getline(input, item, ',');)
                allowed.push_back(std::move(item));
            return generic(std::move(allowed));
        }
        if (value == "auto")
            return generic();
        if (value.ends_with("]")) {
            auto open = value.rfind('[');
            if (open == std::string::npos)
                throw SourceError("invalid array element type");
            auto size = value.substr(open + 1, value.size() - open - 2);
            return array(parse(value.substr(0, open)),
                         size.empty() ? std::nullopt
                                      : std::optional<std::uint32_t>{
                                            static_cast<std::uint32_t>(std::stoul(size))});
        }
        if (value == "unsigned int")
            return unsigned_integer;
        if (value == "unsigned float")
            return unsigned_floating;
        if (value == "int")
            return integer;
        if (value == "float")
            return floating;
        if (value == "bool")
            return boolean;
        if (value == "str")
            return string;
        if (value == "byte")
            return byte;
        if (value == "void")
            return void_type;
        return custom(std::move(value));
    };
    auto result = parse(name);
    result.qualifier = qualifier;
    return result;
}

std::string Type::display() const {
    if (!model_name.empty())
        return model_name + "<" + signature.at(0).display() + ">";
    if (is_nullable())
        return name + "?";
    if (kind == TypeKind::array)
        return name + "[" + (length ? std::to_string(*length) : std::string{}) + "]";
    if (kind == TypeKind::list)
        return "List<" + name + ">";
    if (kind == TypeKind::handle)
        return "handle<" + name + ">";
    if ((kind == TypeKind::generic || kind == TypeKind::container) && !allowed_types.empty()) {
        std::string result = kind == TypeKind::generic ? "auto<" : "container<";
        for (std::size_t index = 0; index < allowed_types.size(); ++index) {
            if (index)
                result += ",";
            result += allowed_types[index];
        }
        return result + ">";
    }
    return name;
}

bool Type::operator==(const Type &other) const noexcept {
    return kind == other.kind && name == other.name && length == other.length &&
           allowed_types == other.allowed_types;
}

std::string type_code(const Type &type) {
    if (type == Type::unsigned_integer)
        return "__axiom_unsigned_i";
    if (type == Type::unsigned_floating)
        return "__axiom_unsigned_f";
    if (type.is_nullable()) {
        const auto code = type_code(type.element_type());
        return "__axiom_nullable_" + std::to_string(code.size()) + "_" + code;
    }
    if (type.is_fhandle()) {
        std::string result = "q";
        for (const auto &item : type.signature) {
            const auto code = type_code(item);
            result += std::to_string(code.size()) + "_" + code;
        }
        return result + "z";
    }
    if (type.is_list())
        return type_code(type.element_type()) + "l";
    if (type.kind == TypeKind::array)
        return type_code(type.element_type()) + "a";
    if (type.is_handle())
        return type_code(type.element_type()) + "h";
    if (type.is_container()) {
        std::string result = "c";
        for (const auto &allowed : type.allowed_types) {
            result += std::to_string(allowed.size()) + "_";
            for (unsigned char value : allowed)
                result += std::isalnum(value) ? static_cast<char>(value) : '_';
        }
        return result + "z";
    }
    switch (type.kind) {
    case TypeKind::integer:
        return "i";
    case TypeKind::floating:
        return "f";
    case TypeKind::boolean:
        return "b";
    case TypeKind::string:
        return "s";
    case TypeKind::byte:
        return "y";
    case TypeKind::custom:
        return type.name;
    case TypeKind::void_type:
        return "v";
    case TypeKind::array:
    case TypeKind::list:
    case TypeKind::generic:
    case TypeKind::handle:
    case TypeKind::container:
    case TypeKind::fhandle:
    case TypeKind::nullable:
        break;
    }
    throw SourceError("unsupported symbol type: " + type.display());
}

std::string space_symbol(std::string_view name) {
    if (name.empty())
        throw SourceError("space symbol requires a name");
    return "_C" + std::string(name);
}

std::string function_symbol(std::string_view name, const std::vector<Type> &parameters,
                            const Type &result, std::string_view owner, bool non_type_owner) {
    if (name.empty())
        throw SourceError("function symbol requires a name");
    std::string symbol = "_F" + std::string(name);
    for (const auto &type : parameters)
        symbol += type_code(type);
    symbol += type_code(result);
    if (owner.empty())
        return symbol;
    return std::string(non_type_owner ? "_NI" : "") + space_symbol(owner) +
           std::string(symbol_separator) + symbol;
}

std::string ast_function_symbol(const FunctionAst &function) {
    if (!function.external_symbol.empty())
        return function.external_symbol;
    std::vector<Type> parameters;
    for (const auto &parameter : function.parameters)
        parameters.push_back(parameter.type);
    auto name = function.name == "=" ? std::string("$assign") : function.name;
    if (function.self_parameter_index)
        name += *function.self_parameter_index == 0 ? "$self_left" : "$self_right";
    try {
        return function_symbol(name, parameters, function.result, function.owner,
                               function.non_type_owner);
    } catch (const SourceError &error) {
        throw SourceError("cannot generate symbol for " + function.name + ": " + error.message(),
                          function.line, function.column);
    }
}

namespace {
bool contains_generic(const Type &type) {
    if (!type.model_name.empty())
        return contains_generic(type.signature.at(0));
    return type.is_generic() || ((type.is_array() || type.is_handle() || type.is_nullable()) &&
                                 contains_generic(type.element_type()));
}

std::optional<std::string_view> binary_operator_spelling(std::string_view name) {
    static constexpr std::array<std::string_view, 25> names{
        "+",  "-",   "*",  "/",   "%", "==", "!=", "<", ">",  "<=", ">=", "=<", "=>",
        "[]", "and", "or", "not", "&", "|",  "^",  "!", "<<", ">>", "()", "="};
    for (auto candidate : names)
        if (name == candidate ||
            (name.starts_with("nsp_") && name.size() > candidate.size() &&
             name.ends_with(candidate) && name[name.size() - candidate.size() - 1] == '_'))
            return candidate;
    return std::nullopt;
}

bool is_binary_operator_name(std::string_view name) {
    auto op = binary_operator_spelling(name);
    return op && *op != "not" && *op != "!" && *op != "()";
}

bool is_unary_operator_name(std::string_view name) {
    auto op = binary_operator_spelling(name);
    return op && (*op == "not" || *op == "!" || *op == "+" || *op == "-" || *op == "()");
}

bool is_unary_expression(std::string_view op) {
    return op == "not" || op == "!" || op == "u+" || op == "u-" || op == "()";
}

std::string unary_spelling(const std::string &op) {
    return op == "u+" || op == "u-" ? op.substr(1) : op;
}

bool is_null_operator_name(std::string_view name) {
    return name == "null" || (name.starts_with("nsp_") && name.ends_with("_null"));
}

bool is_single_utf8_character(std::string_view value) {
    if (value.empty())
        return false;

    const auto first = static_cast<unsigned char>(value.front());
    std::size_t width{};
    if (first <= 0x7f)
        width = 1;
    else if (first >= 0xc2 && first <= 0xdf)
        width = 2;
    else if (first >= 0xe0 && first <= 0xef)
        width = 3;
    else if (first >= 0xf0 && first <= 0xf4)
        width = 4;
    else
        return false;

    if (value.size() != width)
        return false;
    for (std::size_t index = 1; index < width; ++index) {
        const auto byte = static_cast<unsigned char>(value[index]);
        if (byte < 0x80 || byte > 0xbf)
            return false;
    }
    if (width == 3 && first == 0xe0 && static_cast<unsigned char>(value[1]) < 0xa0)
        return false;
    if (width == 3 && first == 0xed && static_cast<unsigned char>(value[1]) >= 0xa0)
        return false;
    if (width == 4 && first == 0xf0 && static_cast<unsigned char>(value[1]) < 0x90)
        return false;
    if (width == 4 && first == 0xf4 && static_cast<unsigned char>(value[1]) > 0x8f)
        return false;
    return true;
}

std::optional<bytecode::Constant> fold_binary(const std::string &op, const bytecode::Constant &left,
                                              const bytecode::Constant &right,
                                              bool byte_operand = false);
constexpr std::int64_t axiom_int_min = -4294967296LL;
constexpr std::int64_t axiom_int_max = 4294967296LL;
constexpr std::size_t axiom_str_max = std::numeric_limits<std::uint32_t>::max();
constexpr std::size_t axiom_call_depth_max = 32;

bool unsigned_literal(const Type &target, Expr &source) {
    auto *literal = dynamic_cast<LiteralExpr *>(&source);
    if (!literal || !target.is_unsigned_numeric())
        return false;
    if (target == Type::unsigned_integer) {
        const auto *integer = std::get_if<std::int64_t>(&literal->value);
        if (!integer || *integer < 0 || *integer > bytecode::unsigned_integer_max)
            return false;
    } else {
        const auto *floating = std::get_if<double>(&literal->value);
        if (!floating || !std::isfinite(*floating) || *floating < 0.0)
            return false;
    }
    source.inferred = target;
    return true;
}

void check_signed_literal(const LiteralExpr &literal) {
    if (!literal.wide_integer_spelling.empty())
        throw SourceError("int literal out of range: " + literal.wide_integer_spelling,
                          literal.line, literal.column);
}

static double number(const Value &v) {
    if (auto *i = std::get_if<std::int64_t>(&v))
        return static_cast<double>(*i);
    if (auto *f = std::get_if<double>(&v))
        return *f;
    throw SourceError("numeric value required");
}

bytecode::OpCode unsigned_opcode(std::string_view operation) {
    using bytecode::OpCode;
    static const std::unordered_map<std::string_view, OpCode> operations{
        {"+", OpCode::ADD},    {"-", OpCode::LSUB},   {"*", OpCode::multiply},
        {"/", OpCode::divide}, {"%", OpCode::modulo}, {"//", OpCode::floor_divide},
        {"&", OpCode::BITAND}, {"|", OpCode::BITOR},  {"^", OpCode::BITXOR}};
    return operations.at(operation);
}

Value evaluate_unsigned(bytecode::OpCode operation, bool floating, const Value &left,
                        const Value &right) {
    using bytecode::OpCode;
    if (floating) {
        const double r = number(right);
        const double l = operation == OpCode::nop ? 0.0 : number(left);
        double result = r;
        switch (operation) {
        case OpCode::ADD:
            result = l + r;
            break;
        case OpCode::LSUB:
            result = l - r;
            break;
        case OpCode::multiply:
            result = l * r;
            break;
        case OpCode::divide:
            if (r == 0.0)
                throw SourceError("division by zero");
            result = l / r;
            break;
        default:
            break;
        }
        if (!std::isfinite(result) || result < 0.0)
            throw SourceError("unsigned float result is out of range");
        return result == 0.0 ? 0.0 : result;
    }
    const auto *right_integer = std::get_if<std::int64_t>(&right);
    const auto *left_integer = std::get_if<std::int64_t>(&left);
    const auto valid = [](std::int64_t value) {
        return value >= 0 && value <= bytecode::unsigned_integer_max;
    };
    if (!right_integer || !valid(*right_integer) ||
        (operation != OpCode::nop && (!left_integer || !valid(*left_integer))))
        throw SourceError("unsigned int operand is out of range");
    const auto r = *right_integer;
    const auto l = left_integer ? *left_integer : 0;
    auto result = r;
    switch (operation) {
    case OpCode::ADD:
        result = l + r;
        break;
    case OpCode::LSUB:
        result = l - r;
        break;
    case OpCode::multiply:
        if (r != 0 && l > bytecode::unsigned_integer_max / r)
            throw SourceError("unsigned int result is out of range");
        result = l * r;
        break;
    case OpCode::floor_divide:
    case OpCode::modulo:
        if (r == 0)
            throw SourceError("division by zero");
        result = operation == OpCode::modulo ? l % r : l / r;
        break;
    case OpCode::BITAND:
        result = l & r;
        break;
    case OpCode::BITOR:
        result = l | r;
        break;
    case OpCode::BITXOR:
        result = l ^ r;
        break;
    default:
        break;
    }
    if (!valid(result))
        throw SourceError("unsigned int result is out of range");
    return result;
}

std::int64_t checked_axiom_int(long double value) {
    if (!std::isfinite(value) || value < axiom_int_min || value > axiom_int_max)
        throw SourceError("int value out of range");
    return static_cast<std::int64_t>(value);
}

bool is_shift(std::string_view op) {
    return op == "<<" || op == ">>";
}

std::uint8_t shift_kind(const Type &type) {
    using K = bytecode::ShiftKind;
    return static_cast<std::uint8_t>(type == Type::byte       ? K::byte
                                     : type == Type::floating ? K::floating
                                     : type == Type::boolean  ? K::boolean
                                     : type == Type::string   ? K::string
                                                              : K::integer);
}

bytecode::Constant shift_scalar(const bytecode::Constant &value, std::int64_t count, bool left,
                                std::uint8_t kind) {
    if (count < 0)
        throw SourceError("shift count cannot be negative");
    using K = bytecode::ShiftKind;
    switch (static_cast<K>(kind)) {
    case K::integer: {
        const auto bits = std::bit_cast<std::uint64_t>(std::get<std::int64_t>(value));
        return checked_axiom_int(static_cast<long double>(
            std::bit_cast<std::int64_t>(detail::shifted_bits(bits, count, left))));
    }
    case K::byte: {
        const auto input = std::get<std::int64_t>(value);
        if (input < 0 || input > 255)
            throw SourceError("byte value outside 0..255");
        return static_cast<std::int64_t>(detail::runtime_byte_shift(
            static_cast<std::uint8_t>(input), static_cast<std::uint64_t>(count), left));
    }
    case K::floating:
        return std::bit_cast<double>(detail::shifted_bits(
            std::bit_cast<std::uint64_t>(std::get<double>(value)), count, left));
    case K::boolean:
        return detail::shifted_bits(std::get<bool>(value) ? 1 : 0, count, left, 8) != 0;
    case K::string:
        return detail::shifted_str(std::get<std::string>(value), count, left);
    }
    throw SourceError("invalid shift operand kind");
}

Value shift_value(const Value &value, const Value &count, bool left, std::uint8_t kind) {
    const auto *n = std::get_if<std::int64_t>(&count);
    if (!n)
        throw SourceError("shift count must be an initialized integer");
    bytecode::Constant scalar;
    if (const auto *integer = std::get_if<std::int64_t>(&value))
        scalar = *integer;
    else if (const auto *floating = std::get_if<double>(&value))
        scalar = *floating;
    else if (const auto *boolean = std::get_if<bool>(&value))
        scalar = *boolean;
    else if (const auto *text = std::get_if<std::string>(&value))
        scalar = *text;
    else
        throw SourceError("shift operand is uninitialized or unsupported");
    auto result = shift_scalar(scalar, *n, left, kind);
    return std::visit(
        [](const auto &item) -> Value {
            return item;
        },
        result);
}

std::string lower_namespace_name(std::string name) {
    if (name == "std::ioput")
        return "ioput";
    if (name.find("::") == std::string::npos)
        return name;
    std::string result = "nsp_";
    for (std::size_t position{}; position < name.size();) {
        if (position + 1 < name.size() && name[position] == ':' && name[position + 1] == ':') {
            result.push_back('_');
            position += 2;
        } else
            result.push_back(name[position++]);
    }
    return result;
}

constexpr std::uint32_t native_flag = 0x80000000u;
constexpr std::uint32_t external_flag = 0x40000000u;
constexpr std::uint32_t c_external_flag = 0x20000000u;

const std::vector<std::string> &native_names() {
    static const std::vector<std::string> names = []() {
        std::vector<std::string> result{
            "string.init",      "string.size",    "string.index", "string.paste",  "string.equal",
            "string.not_equal", "string.int_str", "file.init",    "file.read",     "file.write",
            "file.overwrite",   "file.size",      "file.binary",  "file.bread",    "file.bwrite",
            "file.boverwrite",  "oiput.printf",   "oiput.input",  "cpp.abs",       "cpp.sqrt",
            "cpp.pow",          "cpp.min",        "cpp.max",      "cpp.to_string", "cpp.stoi",
            "cpp.stod"};
        const std::array types{"int", "float", "str", "bool", "byte", "string"};
        for (auto source : types) {
            for (auto target : types) {
                if (source != target) {
                    result.push_back(std::string("object.convert.") + source + "." + target);
                }
            }
        }
        result.push_back("cpp.sin");
        result.push_back("cpp.cos");
        result.push_back("Error.init");
        result.push_back("string.upper");
        result.push_back("string.lower");
        result.push_back("string.cut");
        result.push_back("os.argv");
        result.push_back("os.platform");
        // Append only: existing AXBIN native IDs must remain unchanged.
        result.push_back("os.command");
        result.push_back("os.radom");
        result.push_back("os.sleep");
        result.push_back("cpp.crc32");
        result.push_back("string.bytes");
        for (const auto *type : {"int", "float", "bool", "byte", "str"})
            result.push_back(std::string("object.binary.encode.") + type);
        for (const auto *type : {"int", "float", "bool", "byte", "str", "string"})
            result.push_back(std::string("object.binary.decode.") + type);
        result.push_back("string.init_int");
        result.push_back("runtime.import");
        for (const auto *name :
             {"str.upper", "str.lower", "str.cut", "str.bytes", "str.size", "str.index",
              "str.from_int", "str.paste", "str.printf", "str.input", "file.read_str",
              "file.write_str", "file.overwrite_str", "str.copy", "str.empty"})
            result.push_back(name);
        return result;
    }();
    return names;
}

std::uint32_t native_id(const std::string &name) {
    auto found = std::find(native_names().begin(), native_names().end(), name);
    if (found == native_names().end())
        throw SourceError("unknown native function: " + name);
    return static_cast<std::uint32_t>(std::distance(native_names().begin(), found));
}

Type named_type(std::string_view name) {
    if (name == "unsigned int")
        return Type::unsigned_integer;
    if (name == "unsigned float")
        return Type::unsigned_floating;
    if (name == "int")
        return Type::integer;
    if (name == "float")
        return Type::floating;
    if (name == "str")
        return Type::string;
    if (name == "bool")
        return Type::boolean;
    if (name == "byte")
        return Type::byte;
    if (name == "string")
        return Type::custom("string");
    throw SourceError("unknown native type");
}

void install_std(ModuleAst &module) {
    if (std::any_of(module.spaces.begin(), module.spaces.end(), [](const SpaceAst &space) {
            return space.name == "string";
        }))
        return;
    auto method = [](std::string owner, std::string name, Type result, std::vector<Type> types,
                     std::string native, Visibility visibility) {
        FunctionAst function;
        function.owner = std::move(owner);
        function.name = std::move(name);
        function.result = std::move(result);
        function.native_name = std::move(native);
        function.visibility = visibility;
        for (std::size_t index = 0; index < types.size(); ++index)
            function.parameters.push_back({"arg" + std::to_string(index), std::move(types[index])});
        return function;
    };
    SpaceAst string_space;
    string_space.name = "string";
    string_space.methods.push_back(method("string", "init", Type::integer, {Type::string},
                                          "string.init", Visibility::public_access));
    string_space.methods.push_back(
        method("string", "size", Type::integer, {}, "string.size", Visibility::public_access));
    string_space.methods.push_back(method("string", "index", Type::string, {Type::integer},
                                          "string.index", Visibility::public_access));
    string_space.methods.push_back(method("string", "upper", Type::custom("string"), {},
                                          "string.upper", Visibility::public_access));
    string_space.methods.push_back(method("string", "lower", Type::custom("string"), {},
                                          "string.lower", Visibility::public_access));
    string_space.methods.push_back(method("string", "cut", Type::list(Type::custom("string")),
                                          {Type::custom("string")}, "string.cut",
                                          Visibility::public_access));
    string_space.methods.push_back(method("string", "paste", Type::custom("string"),
                                          {Type::custom("string"), Type::custom("string")},
                                          "string.paste", Visibility::static_access));
    string_space.methods.push_back(method("string", "int_str", Type::custom("string"),
                                          {Type::integer}, "string.int_str",
                                          Visibility::static_access));
    string_space.methods.push_back(method("string", "init", Type::integer, {Type::integer},
                                          "string.init_int", Visibility::public_access));
    string_space.methods.push_back(method("string", "bytes", Type::list(Type::byte), {},
                                          "string.bytes", Visibility::public_access));
    auto string_operator = [&](std::string name, Type result, std::string native) {
        FunctionAst function;
        function.name = std::move(name);
        function.result = std::move(result);
        function.native_name = std::move(native);
        function.operator_result = true;
        function.visibility = Visibility::public_access;
        function.parameters = {{"left", Type::custom("string")}, {"right", Type::custom("string")}};
        module.functions.push_back(std::move(function));
    };
    string_operator("+", Type::custom("string"), "string.paste");
    string_operator("==", Type::boolean, "string.equal");
    string_operator("!=", Type::boolean, "string.not_equal");
    SpaceAst file;
    file.name = "file";
    file.methods.push_back(method("file", "init", Type::integer, {Type::string}, "file.init",
                                  Visibility::public_access));
    file.methods.push_back(
        method("file", "read", Type::string, {}, "file.read_str", Visibility::public_access));
    file.methods.push_back(method("file", "write", Type::integer, {Type::string}, "file.write_str",
                                  Visibility::public_access));
    file.methods.push_back(method("file", "overwrite", Type::integer, {Type::string},
                                  "file.overwrite_str", Visibility::public_access));
    file.methods.push_back(
        method("file", "size", Type::integer, {}, "file.size", Visibility::public_access));
    file.methods.push_back(
        method("file", "binary", Type::boolean, {}, "file.binary", Visibility::public_access));
    file.methods.push_back(method("file", "bread", Type::list(Type::byte), {}, "file.bread",
                                  Visibility::public_access));
    file.methods.push_back(method("file", "bwrite", Type::integer, {Type::list(Type::byte)},
                                  "file.bwrite", Visibility::public_access));
    file.methods.push_back(method("file", "boverwrite", Type::integer, {Type::list(Type::byte)},
                                  "file.boverwrite", Visibility::public_access));
    SpaceAst output;
    output.name = "oiput";
    output.non_type = true;
    output.methods.push_back(method("oiput", "printf", Type::integer, {Type::string}, "str.printf",
                                    Visibility::static_access));
    output.methods.push_back(method("oiput", "input", Type::string, {Type::string}, "str.input",
                                    Visibility::static_access));
    SpaceAst input_output;
    input_output.name = "ioput";
    input_output.non_type = true;
    input_output.methods.push_back(method("ioput", "printf", Type::integer, {Type::string},
                                          "str.printf", Visibility::static_access));
    input_output.methods.push_back(method("ioput", "input", Type::string, {Type::string},
                                          "str.input", Visibility::static_access));
    for (auto *space : {&output, &input_output}) {
        space->methods.push_back(method(space->name, "byte_int", Type::integer, {Type::byte},
                                        "object.convert.byte.int", Visibility::static_access));
        space->methods.push_back(method(space->name, "int_byte", Type::byte, {Type::integer},
                                        "object.convert.int.byte", Visibility::static_access));
    }
    auto conversion_operator = [&](Type source, Type target, std::string native) {
        FunctionAst function;
        function.name = "()";
        function.result = std::move(target);
        function.parameters = {{"value", std::move(source)}};
        function.operator_result = true;
        function.visibility = Visibility::public_access;
        function.native_name = std::move(native);
        module.functions.push_back(std::move(function));
    };
    const std::array names{"int", "float", "str", "bool", "byte", "string"};
    for (auto source : names)
        for (auto target : names)
            if (source != target)
                conversion_operator(named_type(source), named_type(target),
                                    std::string("object.convert.") + source + "." + target);
    conversion_operator(Type::custom("string"), Type::list(Type::byte), "string.bytes");
    for (const auto *name : {"int", "float", "bool", "byte", "str"})
        conversion_operator(named_type(name), Type::list(Type::byte),
                            std::string("object.binary.encode.") + name);
    for (auto name : names)
        conversion_operator(Type::list(Type::byte), named_type(name),
                            std::string("object.binary.decode.") + name);

    module.spaces.push_back(std::move(string_space));
    module.spaces.push_back(std::move(file));
    module.spaces.push_back(std::move(output));
    module.spaces.push_back(std::move(input_output));
    if (std::none_of(module.spaces.begin(), module.spaces.end(), [](const SpaceAst &space) {
            return space.name == "List";
        })) {
        SpaceAst list;
        list.name = "List";
        list.non_type = true;
        list.list_template = true;
        module.spaces.push_back(std::move(list));
    }
    for (auto &space : module.spaces)
        for (auto &function : space.methods)
            function.non_type_owner = space.non_type;
}

void install_cpp(ModuleAst &module) {
    if (std::any_of(module.spaces.begin(), module.spaces.end(), [](const SpaceAst &space) {
            return space.name == "cpp";
        }))
        return;
    auto method = [](std::string name, Type result, std::vector<Type> types, std::string native) {
        FunctionAst function;
        function.owner = "cpp";
        function.name = std::move(name);
        function.result = std::move(result);
        function.native_name = std::move(native);
        function.visibility = Visibility::static_access;
        function.non_type_owner = true;
        for (std::size_t index = 0; index < types.size(); ++index)
            function.parameters.push_back({"arg" + std::to_string(index), std::move(types[index])});
        return function;
    };
    SpaceAst cpp;
    cpp.name = "cpp";
    cpp.non_type = true;
    auto crc32 = method("crc32", Type::integer, {Type::list(Type::byte)}, "cpp.crc32");
    crc32.parameters.front().name = "a";
    cpp.methods.push_back(std::move(crc32));
    SpaceMember pi;
    pi.name = "PI";
    pi.type = Type::floating;
    pi.visibility = Visibility::static_access;
    pi.constant = true;
    auto pi_value = std::make_unique<LiteralExpr>();
    pi_value->value = 3.1415926535;
    pi.initializer = std::move(pi_value);
    cpp.members.push_back(std::move(pi));
    cpp.methods.push_back(method("abs", Type::integer, {Type::integer}, "cpp.abs"));
    cpp.methods.push_back(method("sqrt", Type::floating, {Type::floating}, "cpp.sqrt"));
    cpp.methods.push_back(method("sqrt", Type::floating, {Type::integer}, "cpp.sqrt"));
    for (const auto &left : std::array{Type::integer, Type::floating})
        for (const auto &right : std::array{Type::integer, Type::floating})
            cpp.methods.push_back(method("pow", Type::floating, {left, right}, "cpp.pow"));
    cpp.methods.push_back(method("min", Type::integer, {Type::integer, Type::integer}, "cpp.min"));
    cpp.methods.push_back(method("max", Type::integer, {Type::integer, Type::integer}, "cpp.max"));
    cpp.methods.push_back(method("to_string", Type::string, {Type::integer}, "cpp.to_string"));
    cpp.methods.push_back(method("stoi", Type::integer, {Type::string}, "cpp.stoi"));
    cpp.methods.push_back(method("stod", Type::floating, {Type::string}, "cpp.stod"));
    cpp.methods.push_back(method("sin", Type::floating, {Type::floating}, "cpp.sin"));
    cpp.methods.push_back(method("sin", Type::floating, {Type::integer}, "cpp.sin"));
    cpp.methods.push_back(method("cos", Type::floating, {Type::floating}, "cpp.cos"));
    cpp.methods.push_back(method("cos", Type::floating, {Type::integer}, "cpp.cos"));
    module.spaces.push_back(std::move(cpp));
    if (std::none_of(module.spaces.begin(), module.spaces.end(), [](const SpaceAst &space) {
            return space.name == "List";
        })) {
        SpaceAst list;
        list.name = "List";
        list.non_type = true;
        list.list_template = true;
        module.spaces.push_back(std::move(list));
    }
}

void install_os(ModuleAst &module) {
    if (std::any_of(module.spaces.begin(), module.spaces.end(), [](const SpaceAst &space) {
            return space.name == "os";
        }))
        return;
    auto method = [](std::string name, Type result, std::string native) {
        FunctionAst function;
        function.owner = "os";
        function.name = std::move(name);
        function.result = std::move(result);
        function.native_name = std::move(native);
        function.visibility = Visibility::static_access;
        function.non_type_owner = true;
        return function;
    };
    SpaceAst os;
    os.name = "os";
    os.non_type = true;
    os.methods.push_back(method("argv", Type::list(Type::string), "os.argv"));
    os.methods.push_back(method("platform", Type::string, "os.platform"));
    auto command = method("command", Type::integer, "os.command");
    command.parameters.push_back({"command", Type::string});
    os.methods.push_back(std::move(command));
    auto radom = method("radom", Type::integer, "os.radom");
    radom.parameters.push_back({"bound", Type::integer});
    os.methods.push_back(std::move(radom));
    auto sleep = method("sleep", Type::void_type, "os.sleep");
    sleep.parameters.push_back({"a", Type::integer});
    os.methods.push_back(std::move(sleep));
    module.spaces.push_back(std::move(os));
    if (std::none_of(module.spaces.begin(), module.spaces.end(), [](const SpaceAst &space) {
            return space.name == "List";
        })) {
        SpaceAst list;
        list.name = "List";
        list.non_type = true;
        list.list_template = true;
        module.spaces.push_back(std::move(list));
    }
}

std::string interpolation_text(const Value &value) {
    if (const auto *text = std::get_if<std::string>(&value))
        return *text;
    if (const auto *integer = std::get_if<std::int64_t>(&value))
        return std::to_string(*integer);
    if (const auto *floating = std::get_if<double>(&value))
        return std::to_string(*floating);
    if (const auto *boolean = std::get_if<bool>(&value))
        return *boolean ? "true" : "false";
    if (const auto *object = std::get_if<std::shared_ptr<ObjectValue>>(&value);
        object && *object && (*object)->type_name == "string")
        return (*object)->native_state;
    throw SourceError("interpolation requires int, float, bool, byte, str or string");
}

void install_core(ModuleAst &module) {
    if (std::none_of(module.spaces.begin(), module.spaces.end(), [](const auto &space) {
            return space.name == "List";
        })) {
        SpaceAst list;
        list.name = "List";
        list.non_type = true;
        list.list_template = true;
        module.spaces.push_back(std::move(list));
    }
    auto scalar = [&](std::string name, Type result, std::vector<Type> parameters,
                      std::string native, bool op = false) {
        FunctionAst function;
        function.name = std::move(name);
        function.result = std::move(result);
        function.native_name = std::move(native);
        function.operator_result = op;
        for (std::size_t n = 0; n < parameters.size(); ++n)
            function.parameters.push_back({"arg" + std::to_string(n), parameters[n]});
        module.functions.push_back(std::move(function));
    };
    scalar("$str_upper", Type::string, {Type::string}, "str.upper");
    scalar("$str_lower", Type::string, {Type::string}, "str.lower");
    scalar("$str_cut", Type::list(Type::string), {Type::string, Type::string}, "str.cut");
    scalar("$str_bytes", Type::list(Type::byte), {Type::string}, "str.bytes");
    scalar("$str_size", Type::integer, {Type::string}, "str.size");
    scalar("$str_index", Type::string, {Type::string, Type::integer}, "str.index");
    scalar("[]", Type::string, {Type::string, Type::integer}, "str.index", true);
    scalar("$str_paste", Type::string, {Type::string, Type::string}, "str.paste");
    scalar("$str_int_str", Type::string, {Type::integer}, "str.from_int");
    scalar("str", Type::string, {Type::integer}, "str.from_int");
    scalar("str", Type::string, {Type::string}, "str.copy");
    scalar("str", Type::string, {}, "str.empty");
    auto conversion = [&](Type source, Type target, std::string native) {
        const auto symbol = function_symbol("()", {source}, target);
        if (std::none_of(module.functions.begin(), module.functions.end(), [&](const auto &f) {
                return !f.generic_template && f.model_parameter.empty() &&
                       !contains_generic(f.result) &&
                       std::none_of(f.parameters.begin(), f.parameters.end(),
                                    [](const auto &p) {
                                        return contains_generic(p.type);
                                    }) &&
                       ast_function_symbol(f) == symbol;
            }))
            scalar("()", target, {source}, std::move(native), true);
    };
    for (const auto *name : {"int", "float", "bool", "byte"}) {
        conversion(named_type(name), Type::string, std::string("object.convert.") + name + ".str");
        conversion(Type::string, named_type(name), std::string("object.convert.str.") + name);
    }
    conversion(Type::string, Type::list(Type::byte), "object.binary.encode.str");
    conversion(Type::list(Type::byte), Type::string, "object.binary.decode.str");

    for (const auto *name : {"int", "float", "bool", "byte", "string"}) {
        if (std::string_view(name) == "string" &&
            std::none_of(module.spaces.begin(), module.spaces.end(), [](const auto &space) {
                return space.name == "string";
            }))
            continue;
        FunctionAst function;
        function.name = "$interpolate";
        function.result = Type::string;
        function.visibility = Visibility::private_access;
        function.parameters.push_back({"value", named_type(name)});
        function.native_name = std::string("object.convert.") + name + ".str";
        module.functions.push_back(std::move(function));
    }
    for (const auto count : {1u, 2u}) {
        FunctionAst function;
        function.name = "import";
        function.result = Type::void_type;
        function.native_name = "runtime.import";
        function.parameters.push_back({"path", Type::string});
        if (count == 2)
            function.parameters.push_back({"alias", Type::string});
        module.functions.push_back(std::move(function));
    }
    auto core =
        Parser(
            Lexer(
                "class Error{value message:override str;func init:public void(str message){self.message=message;return;}}"
                "class NullReferenceException{extends Error;func init:public void(str message){self.message=message;return;}}")
                .scan())
            .parse();
    for (auto &space : core.spaces) {
        space.methods.front().native_name = "Error.init";
        space.methods.front().body.clear();
        module.spaces.push_back(std::move(space));
    }
}
} // namespace

Lexer::Lexer(std::string_view source) : source_(source) {
}

std::vector<Token> Lexer::scan() {
    std::vector<Token> out;
    auto add = [&](TokenKind k, std::string s, std::uint32_t l, std::uint32_t c) {
        out.push_back({k, std::move(s), l, c});
    };
    const auto ascii_letter = [](char value) {
        return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z');
    };
    const auto ascii_digit = [](char value) {
        return value >= '0' && value <= '9';
    };
    const auto identifier_part = [&](char value) {
        return ascii_letter(value) || ascii_digit(value) || value == '_';
    };
    auto advance = [&]() {
        char c = source_[position_++];
        if (c == '\n') {
            ++line_;
            column_ = 1;
        } else
            ++column_;
        return c;
    };
    // Find hole boundaries without treating braces in strings or comments as syntax.
    std::function<void(unsigned)> skip_hole, skip_interpolation;
    auto skip_quoted = [&]() {
        const auto line = line_, column = column_;
        const char quote = advance();
        while (position_ < source_.size()) {
            const auto character = advance();
            if (character == quote)
                return;
            if (character == '\\' && position_ < source_.size())
                advance();
        }
        throw SourceError("unterminated string in interpolation", line, column);
    };
    skip_interpolation = [&](unsigned depth) {
        if (depth > 64)
            throw SourceError("interpolation nesting exceeds 64", line_, column_);
        advance(); // $
        advance(); // "
        while (position_ < source_.size()) {
            const auto character = advance();
            if (character == '"')
                return;
            if (character == '\\' && position_ < source_.size()) {
                advance();
                continue;
            }
            if ((character == '{' || character == '}') && position_ < source_.size() &&
                source_[position_] == character) {
                advance();
                continue;
            }
            if (character == '{')
                skip_hole(depth + 1);
            else if (character == '}')
                throw SourceError("unescaped '}' in interpolation", line_, column_ - 1);
        }
        throw SourceError("unterminated interpolated string", line_, column_);
    };
    skip_hole = [&](unsigned depth) {
        if (depth > 64)
            throw SourceError("interpolation nesting exceeds 64", line_, column_);
        while (position_ < source_.size()) {
            const char character = source_[position_];
            if (character == '$' && source_.substr(position_, 2) == "$\"")
                skip_interpolation(depth + 1);
            else if (character == '"' || character == '\'')
                skip_quoted();
            else if (character == '#' || (source_.substr(position_, 2) == "//" &&
                                          source_.substr(position_, 3) != "//=")) {
                while (position_ < source_.size() && source_[position_] != '\n')
                    advance();
            } else {
                advance();
                if (character == '}')
                    return;
                if (character == '{')
                    skip_hole(depth + 1);
            }
        }
        throw SourceError("unterminated interpolation expression", line_, column_);
    };
    while (position_ < source_.size()) {
        char c = source_[position_];
        if (c == '/') {
            auto end = position_ + 1;
            while (end < source_.size() && (source_[end] == ' ' || source_[end] == '\t'))
                ++end;
            if (end < source_.size() && (source_[end] == '\n' || source_[end] == '\r')) {
                advance();
                while (position_ < end)
                    advance();
                if (source_[position_] == '\r')
                    advance();
                if (position_ < source_.size() && source_[position_] == '\n')
                    advance();
                continue;
            }
        }
        if (std::isspace(static_cast<unsigned char>(c))) {
            advance();
            continue;
        }
        auto line = line_, column = column_;
        if (source_.substr(position_, 2) == "$\"") {
            advance();
            advance();
            add(TokenKind::symbol, "(", line, column);
            std::string literal;
            auto flush = [&]() {
                if (literal.size() > axiom_str_max)
                    throw SourceError("interpolation text exceeds compiler size limit", line,
                                      column);
                add(TokenKind::string, std::move(literal), line, column);
                literal.clear();
            };
            bool closed{};
            while (position_ < source_.size()) {
                const char character = advance();
                if (character == '"') {
                    closed = true;
                    break;
                }
                if (character == '\\' && position_ < source_.size()) {
                    const char escaped = advance();
                    literal += escaped == 'n'   ? '\n'
                               : escaped == 'r' ? '\r'
                               : escaped == 't' ? '\t'
                               : escaped == '0' ? '\0'
                                                : escaped;
                    continue;
                }
                if ((character == '{' || character == '}') && position_ < source_.size() &&
                    source_[position_] == character) {
                    advance();
                    literal += character;
                    continue;
                }
                if (character == '}')
                    throw SourceError("unescaped '}' in interpolation", line_, column_ - 1);
                if (character != '{') {
                    literal += character;
                    continue;
                }
                flush();
                const auto hole = position_;
                const auto hole_line = line_, hole_column = column_;
                skip_hole(1);
                std::vector<Token> tokens;
                try {
                    tokens = Lexer(source_.substr(hole, position_ - hole - 1)).scan();
                } catch (const SourceError &error) {
                    if (!error.has_location())
                        throw;
                    throw SourceError(error.message(), hole_line + error.line() - 1,
                                      error.column() + (error.line() == 1 ? hole_column - 1 : 0));
                }
                if (tokens.size() == 1)
                    throw SourceError("interpolation expression cannot be empty", hole_line,
                                      hole_column);
                add(TokenKind::symbol, "+", hole_line, hole_column);
                add(TokenKind::identifier, "$interpolate", hole_line, hole_column);
                add(TokenKind::symbol, "(", hole_line, hole_column);
                for (auto &token : tokens) {
                    if (token.kind == TokenKind::end)
                        break;
                    if (token.line == 1)
                        token.column += hole_column - 1;
                    token.line += hole_line - 1;
                    out.push_back(std::move(token));
                }
                add(TokenKind::symbol, ")", line_, column_ - 1);
                add(TokenKind::symbol, "+", line_, column_);
            }
            if (!closed)
                throw SourceError("unterminated interpolated string", line, column);
            flush();
            add(TokenKind::symbol, ")", line_, column_);
            if (position_ < source_.size() &&
                (source_[position_] == 'S' || source_[position_] == 's') &&
                (position_ + 1 == source_.size() || !identifier_part(source_[position_ + 1]))) {
                advance();
            }
            continue;
        }
        if (c == '/' && source_.substr(position_, 3) == "//=") {
            advance();
            advance();
            advance();
            add(TokenKind::symbol, "//=", line, column);
            continue;
        }
        if (c == '#' ||
            (c == '/' && position_ + 1 < source_.size() && source_[position_ + 1] == '/')) {
            while (position_ < source_.size() && source_[position_] != '\n')
                advance();
            continue;
        }
        if (ascii_letter(c) || c == '_') {
            std::string s;
            while (position_ < source_.size() && identifier_part(source_[position_]))
                s += advance();
            add(TokenKind::identifier, std::move(s), line, column);
            continue;
        }
        if (ascii_digit(c) ||
            (c == '.' && position_ + 1 < source_.size() && ascii_digit(source_[position_ + 1]))) {
            std::string s;
            bool f = false;
            const bool hex = c == '0' && position_ + 1 < source_.size() &&
                             (source_[position_ + 1] == 'x' || source_[position_ + 1] == 'X');
            if (hex) {
                while (position_ < source_.size() && identifier_part(source_[position_]))
                    s += advance();
            } else if (c == '.') {
                f = true;
                s = "0";
                s += advance();
                while (position_ < source_.size() && ascii_digit(source_[position_]))
                    s += advance();
            } else {
                while (position_ < source_.size() && ascii_digit(source_[position_]))
                    s += advance();
                if (position_ < source_.size() && source_[position_] == '.') {
                    f = true;
                    s += advance();
                    while (position_ < source_.size() && ascii_digit(source_[position_]))
                        s += advance();
                    if (s.back() == '.')
                        s += '0';
                }
            }
            if (position_ < source_.size() &&
                (ascii_letter(source_[position_]) || source_[position_] == '_')) {
                while (position_ < source_.size() && identifier_part(source_[position_]))
                    s += advance();
                throw SourceError("identifier cannot start with a digit: " + s, line, column);
            }
            if (f) {
                add(TokenKind::floating, std::move(s), line, column);
                continue;
            }
            const bool octal = !hex && s.size() > 1 && s.front() == '0';
            const int base = hex ? 16 : octal ? 8 : 10;
            const auto end = s.data() + s.size();
            std::int64_t value{};
            const auto result = std::from_chars(s.data() + (hex ? 2 : 0), end, value, base);
            if (result.ptr != end || result.ec == std::errc::invalid_argument) {
                if (hex)
                    throw SourceError("invalid hexadecimal integer literal: " + s, line, column);
                throw SourceError("invalid octal integer literal: " + s, line, column);
            }
            if (result.ec == std::errc::result_out_of_range ||
                value > bytecode::unsigned_integer_max)
                throw SourceError("int literal out of range: " + s, line, column);
            out.push_back({TokenKind::integer, std::move(s), line, column, value});
            continue;
        }
        if (c == '"' || c == '\'') {
            const char quote = advance();
            std::string value;
            while (position_ < source_.size() && source_[position_] != quote) {
                const char character = advance();
                if (character == '\\' && position_ < source_.size()) {
                    switch (const char escaped = advance()) {
                    case 'n':
                        value += '\n';
                        break;
                    case 't':
                        value += '\t';
                        break;
                    case 'r':
                        value += '\r';
                        break;
                    case '0':
                        value += '\0';
                        break;
                    default:
                        value += escaped;
                        break;
                    }
                } else {
                    value += character;
                }
            }
            if (position_ >= source_.size()) {
                throw SourceError("unterminated string", line, column);
            }
            advance();
            if (value.size() > axiom_str_max) {
                throw SourceError("string literal exceeds compiler size limit", line, column);
            }
            auto kind = TokenKind::string;
            if (position_ < source_.size() &&
                (source_[position_] == 's' || source_[position_] == 'S') &&
                (position_ + 1 == source_.size() || !identifier_part(source_[position_ + 1]))) {
                if (source_[position_] == 'S') {
                    kind = TokenKind::string_object;
                }
                advance();
            }
            add(kind, std::move(value), line, column);
            continue;
        }
        if (static_cast<unsigned char>(c) >= 0x80)
            throw SourceError("identifier names must use ASCII letters, digits, or '_'", line,
                              column);
        std::string s(1, advance());
        if (position_ < source_.size()) {
            std::string two = s + source_[position_];
            if (two == "<<" || two == ">>" || two == "==" || two == "!=" || two == "<=" ||
                two == ">=" || two == "=<" || two == "=>" || two == "::" || two == "++" ||
                two == "--" || two == "+=" || two == "-=" || two == "*=" || two == "/=") {
                s += advance();
            }
        }
        add(TokenKind::symbol, std::move(s), line, column);
    }
    out.push_back({TokenKind::end, "", line_, column_});
    return out;
}

Parser::Parser(std::vector<Token> tokens, const std::vector<TypeAlias> &aliases)
    : tokens_(std::move(tokens)) {
    for (std::size_t index = 0; index + 1 < tokens_.size(); ++index) {
        if (tokens_[index].kind != TokenKind::identifier ||
            (tokens_[index].text != "class" && tokens_[index].text != "enum" &&
             tokens_[index].text != "namespace"))
            continue;
        const auto next = index + 1 + (tokens_[index + 1].text == "unsigned" ? 1 : 0);
        if (next < tokens_.size())
            cast_type_names_.emplace(tokens_[next].text, true);
    }
    for (const auto &alias : aliases)
        if (!aliases_.emplace(alias.name, alias.type).second)
            throw SourceError("duplicate type alias: " + alias.name, alias.line, alias.column);
}

std::optional<Type> Parser::find_alias(std::string_view name) const {
    auto scope = namespace_prefix_;
    for (;;) {
        const auto found = aliases_.find(lower_namespace_name(scope + std::string(name)));
        if (found != aliases_.end())
            return found->second;
        if (scope.empty())
            return std::nullopt;
        scope.resize(scope.size() - 2);
        const auto parent = scope.rfind("::");
        scope = parent == std::string::npos ? std::string{} : scope.substr(0, parent + 2);
    }
}

std::string Parser::alias_receiver(std::string name) const {
    auto end = name.size();
    for (;;) {
        if (const auto alias = find_alias(name.substr(0, end)); alias && alias->is_custom())
            return alias->name + name.substr(end);
        if (end == 0)
            return name;
        const auto separator = name.rfind("::", end - 1);
        if (separator == std::string::npos)
            return name;
        end = separator;
    }
}

bool Parser::accept(std::string_view s) {
    // String literals never satisfy keyword or operator matches, even when
    // their content equals one, for example the a+"::"S expression.
    const auto &token = tokens_[current_];
    if (token.kind == TokenKind::string || token.kind == TokenKind::string_object)
        return false;
    if (token.text == s) {
        ++current_;
        return true;
    }
    return false;
}

const Token &Parser::expect(std::string_view s) {
    if (!accept(s))
        error(std::string("expected '") + std::string(s) + "'");
    return tokens_[current_ - 1];
}

std::string Parser::identifier() {
    if (tokens_[current_].kind != TokenKind::identifier)
        error("expected identifier");
    if (tokens_[current_].text == "None" || tokens_[current_].text == "unsigned" ||
        tokens_[current_].text == "rmtype" ||
        tokens_[current_].text.starts_with("__axiom_nullable_") ||
        tokens_[current_].text.starts_with("__axiom_unsigned_"))
        error("reserved identifier");
    return tokens_[current_++].text;
}

std::string Parser::qualified_identifier() {
    auto result = identifier();
    while (accept("::"))
        result += "::" + identifier();
    return lower_namespace_name(std::move(result));
}

void Parser::expect_list_close() {
    if (accept(">"))
        return;
    if (tokens_[current_].text == ">>") {
        if (speculative_splits_)
            speculative_splits_->emplace_back(current_, tokens_[current_]);
        tokens_[current_].text = ">";
        ++tokens_[current_].column;
        return;
    }
    if (tokens_[current_].text == ">=") {
        if (speculative_splits_)
            speculative_splits_->emplace_back(current_, tokens_[current_]);
        tokens_[current_].text = "=";
        ++tokens_[current_].column;
        return;
    }
    error("expected '>'");
}

[[noreturn]] void Parser::error(std::string_view msg) const {
    const auto &t = tokens_[current_];
    throw SourceError(std::string(msg), t.line, t.column);
}

Type Parser::type() {
    const bool unsigned_type = accept("unsigned");
    auto n = qualified_identifier();
    auto qualifier = std::string{};
    if (accept("$")) {
        qualifier = std::move(n);
        if (qualifier != "type" && qualifier != "class" && qualifier != "enum") {
            error("unknown type qualifier");
        }
        n = qualified_identifier();
    }

    Type result;
    if (n == "List" || n == "nsp_std_List") {
        if (!accept("<")) {
            error("List requires an element type");
        }
        result = Type::list(type());
        expect_list_close();
    } else if (n == "handle") {
        if (!accept("<")) {
            error("handle requires a target type");
        }
        result = Type::handle(type());
        expect_list_close();
    } else if (n == "fhandle") {
        expect("<");
        std::vector<Type> signature;
        signature.push_back(type());
        while (accept(","))
            signature.push_back(type());
        expect_list_close();
        result = Type::function_handle(std::move(signature));
    } else if (n == "container") {
        std::vector<std::string> allowed;
        if (accept("<")) {
            do {
                auto candidate = type();
                if (candidate.is_generic() || candidate.is_container() ||
                    candidate == Type::void_type || candidate.is_handle()) {
                    error("container constraint must be a concrete storable type");
                }
                if (std::find(allowed.begin(), allowed.end(), candidate.display()) !=
                    allowed.end()) {
                    error("duplicate container constraint type");
                }
                allowed.push_back(candidate.display());
            } while (accept(","));
            expect_list_close();
            if (allowed.empty()) {
                error("container constraint list cannot be empty");
            }
        }
        result = Type::container(std::move(allowed));
    } else if (n == "auto") {
        std::vector<std::string> allowed;
        if (accept("<")) {
            do {
                auto candidate = type();
                if (candidate.is_generic() || candidate == Type::void_type) {
                    error("auto constraint must be a concrete non-void type");
                }
                allowed.push_back(candidate.display());
            } while (accept(","));
            expect_list_close();
            if (allowed.empty()) {
                error("auto constraint list cannot be empty");
            }
        }
        result = Type::generic(std::move(allowed));
    } else {
        if (const auto parameter = model_types_.find(n); parameter != model_types_.end())
            result = parameter->second;
        else
            result = n == "int"                      ? Type::integer
                     : n == "float"                  ? Type::floating
                     : n == "bool"                   ? Type::boolean
                     : (n == "str" || n == "string") ? Type::string
                     : n == "byte"                   ? Type::byte
                     : n == "void"                   ? Type::void_type
                                                     : Type::custom(n);
        if (result.is_custom() && accept("<")) {
            auto argument = type();
            expect_list_close();
            const auto base = find_alias(n);
            result = Type::model(base && base->is_custom() ? base->name : n, std::move(argument));
        }
    }

    if (result.is_custom())
        if (const auto alias = find_alias(result.name))
            result = *alias;
    if (unsigned_type && result.is_custom() && qualifier.empty()) {
        // An imported alias is resolved when the source is parsed with its interfaces.
        result.name = "unsigned " + result.name;
    } else if (unsigned_type) {
        if (!qualifier.empty() || (result != Type::integer && result != Type::floating))
            error("unsigned requires int or float");
        result = result == Type::integer ? Type::unsigned_integer : Type::unsigned_floating;
    }
    if (!qualifier.empty()) {
        if (result.is_list() || result.is_generic() || result.is_handle() ||
            result.is_container() || result.is_fhandle()) {
            error("type qualifier cannot prefix this type");
        }
        result.qualifier = std::move(qualifier);
    }
    if (accept("[")) {
        if (tokens_[current_].kind != TokenKind::integer) {
            error("array length is required");
        }
        const auto raw = tokens_[current_++].integer_value;
        if (raw == 0 || raw > std::numeric_limits<std::uint32_t>::max()) {
            error("invalid array length");
        }
        expect("]");
        result = Type::array(std::move(result), static_cast<std::uint32_t>(raw));
    }
    if (accept("?"))
        result = Type::nullable(std::move(result));
    return result;
}

Visibility Parser::visibility() {
    if (accept("public"))
        return Visibility::public_access;
    if (accept("private"))
        return Visibility::private_access;
    if (accept("static"))
        return Visibility::static_access;
    if (accept("override"))
        return Visibility::override_access;
    error("expected visibility");
}

std::string Parser::model_parameter() {
    expect("<");
    auto parameter = identifier();
    if (parameter == "int" || parameter == "float" || parameter == "bool" || parameter == "byte" ||
        parameter == "str" || parameter == "void" || parameter == "auto")
        error("model parameter must have its own type name");
    expect_list_close();
    return parameter;
}

SpaceAst Parser::space(Visibility access, std::string model, bool allow_bodyless) {
    const auto start = tokens_[current_];
    expect("class");
    SpaceAst result;
    result.namespace_name = namespace_prefix_.empty()
                                ? std::string{}
                                : namespace_prefix_.substr(0, namespace_prefix_.size() - 2);
    result.unsigned_class = accept("unsigned");
    result.line = start.line;
    result.column = start.column;
    result.name = identifier();
    if (result.name == "str" || result.name == "string")
        error("str and string are reserved builtin type names");
    const auto saved_types = model_types_;
    result.model_parameter = std::move(model);
    if (!result.model_parameter.empty()) {
        const auto qualified = lower_namespace_name(namespace_prefix_ + result.name);
        aliases_.try_emplace(qualified, Type::custom(qualified));
        auto parameter = Type::generic();
        parameter.name = result.model_parameter;
        model_types_[result.model_parameter] = std::move(parameter);
    }
    result.visibility = access;
    if (allow_bodyless && accept(";")) {
        model_types_ = saved_types;
        return result;
    }
    expect("{");
    while (!accept("}")) {
        if (accept("extends")) {
            if (!result.base_name.empty()) {
                error("space can inherit only one base");
            }
            auto base = type();
            if (!base.is_custom())
                error("class base must be a class type");
            result.base_name = base.name;
            result.model_base = std::move(base);
            expect(";");
            continue;
        }
        if (tokens_[current_].text == "override") {
            error("class inheritance uses extends, not override");
        }
        if (accept("friend")) {
            const auto friend_start = tokens_[current_ - 1];
            FriendAst item;
            item.line = friend_start.line;
            item.column = friend_start.column;
            if (accept("func") || accept("function")) {
                item.kind = FriendKind::function;
            } else if (accept("class")) {
                item.kind = FriendKind::class_type;
            } else if (accept("method")) {
                item.kind = FriendKind::method;
            } else {
                error("friend requires func, class, or method");
            }
            if (!accept("::")) {
                error("friend target must use an absolute address beginning with '::'");
            }
            std::vector<std::string> parts{identifier()};
            while (accept("::")) {
                parts.push_back(identifier());
            }
            if (item.kind == FriendKind::method && parts.size() < 2) {
                error("friend method requires an absolute class and method address");
            }
            if (item.kind == FriendKind::method) {
                item.member = std::move(parts.back());
                parts.pop_back();
            }
            std::string target;
            for (std::size_t index = 0; index < parts.size(); ++index) {
                if (index != 0) {
                    target += "::";
                }
                target += parts[index];
            }
            item.target = lower_namespace_name(std::move(target));
            expect(";");
            result.friends.push_back(std::move(item));
            continue;
        }
        if (tokens_[current_].text == "value" || tokens_[current_].text == "const") {
            const auto member_start = tokens_[current_];
            const bool prefix_const = accept("const");
            if (!prefix_const)
                expect("value");
            SpaceMember member;
            member.line = member_start.line;
            member.column = member_start.column;
            member.name = identifier();
            expect(":");
            if (tokens_[current_].text == "public" || tokens_[current_].text == "private" ||
                tokens_[current_].text == "static" || tokens_[current_].text == "override") {
                member.visibility = visibility();
            }
            member.constant = prefix_const || accept("const");
            member.type = type();
            if (accept("=")) {
                member.initializer = expression();
            }
            expect(";");
            result.members.push_back(std::move(member));
        } else {
            auto method = function(false, true);
            method.owner = result.name;
            result.methods.push_back(std::move(method));
        }
    }
    result.non_type =
        std::none_of(result.methods.begin(), result.methods.end(), [](const FunctionAst &method) {
            return method.name == "init";
        });
    for (auto &method : result.methods) {
        method.non_type_owner = result.non_type;
        for (const auto &annotation : method.annotations)
            if (annotation.name == "withobj" &&
                (result.non_type || method.visibility == Visibility::static_access ||
                 method.name == "init" || method.name == "null" || method.operator_result))
                throw SourceError("@withobj requires an ordinary instance method", annotation.line,
                                  annotation.column);
    }
    model_types_ = saved_types;
    return result;
}

SpaceAst Parser::enumeration() {
    const auto start = tokens_[current_];
    expect("enum");
    SpaceAst result;
    result.line = start.line;
    result.column = start.column;
    result.name = identifier();
    result.non_type = true;
    result.enumeration = true;
    expect("{");
    std::int64_t next{};
    while (!accept("}")) {
        const auto member_start = tokens_[current_];
        SpaceMember member;
        member.line = member_start.line;
        member.column = member_start.column;
        member.name = identifier();
        member.visibility = Visibility::static_access;
        member.constant = true;
        std::int64_t value = next;
        if (accept("=")) {
            const bool negative = accept("-");
            if (tokens_[current_].kind != TokenKind::integer)
                error("enum value must be an integer literal");
            value = tokens_[current_].integer_value;
            if (value > axiom_int_max)
                error("enum value is out of range");
            ++current_;
            if (negative)
                value = -value;
        }
        auto initializer = std::make_unique<LiteralExpr>();
        initializer->value = value;
        member.initializer = std::move(initializer);
        result.members.push_back(std::move(member));
        if (accept("}"))
            break;
        expect(",");
        if (tokens_[current_].text == "}") {
            accept("}");
            break;
        }
        if (value == axiom_int_max)
            error("enum value is out of range");
        next = value + 1;
    }
    accept(";");
    return result;
}

ModuleAst Parser::parse() {
    ModuleAst m;
    auto import_declaration = [&]() {
        ImportAst item;
        if (accept("dimport")) {
            item.name = identifier();
            item.dynamic_path = item.name + ".axbin";
            if (accept("=")) {
                if (tokens_[current_].kind != TokenKind::string)
                    error("dimport library path must be a compile-time string literal");
                item.dynamic_path = tokens_[current_++].text;
            }
            std::string dependency;
            if (item.dynamic_path.size() > axiom_str_max)
                error("dimport library path exceeds compiler size limit");
            try {
                dependency = detail::dynamic_import_dependency(item.name, item.dynamic_path);
            } catch (const std::invalid_argument &exception) {
                error(exception.what());
            }
            SpaceAst dynamic_space;
            dynamic_space.name = item.name;
            dynamic_space.non_type = true;
            dynamic_space.dynamic_interface = true;
            dynamic_space.visibility = Visibility::public_access;
            if (accept("{")) {
                while (!accept("}")) {
                    dynamic_space.methods.push_back(dynamic_function(item.name, dependency));
                }
                accept(";");
            } else {
                expect(";");
            }
            m.spaces.push_back(std::move(dynamic_space));
            m.imports.push_back(std::move(item));
            return;
        }
        if (accept("from")) {
            auto source = identifier();
            item.source = source == "local"  ? ImportSource::local
                          : source == "std"  ? ImportSource::standard
                          : source == "file" ? ImportSource::file
                                             : ImportSource::automatic;
            if (item.source == ImportSource::automatic)
                error("from source must be local, std, or file");
            expect("import");
        } else
            expect("import");
        item.name = identifier();
        expect(";");
        m.imports.push_back(std::move(item));
    };
    if (accept("export")) {
        m.exported = true;
        accept(";");
    }
    while (tokens_[current_].text == "import" || tokens_[current_].text == "from" ||
           tokens_[current_].text == "dimport")
        import_declaration();
    std::function<void(std::string)> declarations = [&](std::string prefix) {
        while (tokens_[current_].kind != TokenKind::end && tokens_[current_].text != "}") {
            namespace_prefix_ = prefix;
            const auto declaration_start = current_;
            auto declaration_attributes = annotations();
            std::string class_model;
            if (accept("model")) {
                const auto declaration = current_ - 1;
                class_model = model_parameter();
                auto following_attributes = annotations();
                declaration_attributes.insert(declaration_attributes.end(),
                                              following_attributes.begin(),
                                              following_attributes.end());
                if (tokens_[current_].text != "class" && tokens_[current_].text != "public" &&
                    tokens_[current_].text != "private" && tokens_[current_].text != "static") {
                    current_ = declaration;
                    class_model.clear();
                }
            }
            const bool class_declaration =
                tokens_[current_].text == "class" ||
                ((tokens_[current_].text == "public" || tokens_[current_].text == "private" ||
                  tokens_[current_].text == "static") &&
                 tokens_[current_ + 1].text == "class");
            if (!declaration_attributes.empty() && !class_declaration &&
                tokens_[current_].text != "func" && tokens_[current_].text != "function" &&
                tokens_[current_].text != "model" && tokens_[current_].text != "@")
                error("declaration annotations require a function or class");
            if (class_declaration)
                for (const auto &attribute : declaration_attributes)
                    if (attribute.name != "database" && attribute.name != "datamove")
                        throw SourceError("class annotation must be @database or @datamove",
                                          attribute.line, attribute.column);
            if (accept("rmtype")) {
                const auto start = tokens_[current_];
                const auto name = identifier();
                if (name == "int" || name == "float" || name == "bool" || name == "byte" ||
                    name == "str" || name == "string" || name == "void" || name == "auto" ||
                    name == "List" || name == "handle" || name == "container" || name == "fhandle")
                    error("type alias cannot redefine a built-in type");
                expect("=");
                auto target = type();
                if (target.is_generic())
                    error("type alias requires a concrete type");
                expect(";");
                const auto qualified = lower_namespace_name(prefix + name);
                if (target.is_custom() && target.name == qualified)
                    throw SourceError("type alias cannot refer to itself: " + name, start.line,
                                      start.column);
                if (!aliases_.emplace(qualified, target).second)
                    throw SourceError("duplicate type alias: " + qualified, start.line,
                                      start.column);
                m.aliases.push_back({qualified, std::move(target), start.line, start.column});
                continue;
            }
            if (prefix.empty() &&
                (tokens_[current_].text == "import" || tokens_[current_].text == "from" ||
                 tokens_[current_].text == "dimport")) {
                import_declaration();
                continue;
            }
            if (prefix.empty() && accept("export")) {
                m.exported = true;
                accept(";");
                continue;
            }
            if (tokens_[current_].text == "export" || tokens_[current_].text == "import" ||
                tokens_[current_].text == "from")
                error("imports and export are only valid at file scope");
            if (accept("namespace")) {
                auto name = identifier();
                expect("{");
                declarations(prefix + name + "::");
                expect("}");
                continue;
            }
            if (tokens_[current_].text == "value" || tokens_[current_].text == "const") {
                const auto start = tokens_[current_];
                const bool prefix_const = accept("const");
                if (!prefix_const)
                    expect("value");
                GlobalAst global;
                global.line = start.line;
                global.column = start.column;
                global.name = identifier();
                expect(":");
                global.constant = prefix_const || accept("const");
                if (!global.constant)
                    error("global variable must be const");
                global.type = type();
                if (!accept("="))
                    error("global const requires initializer");
                global.initializer = expression();
                expect(";");
                global.namespace_name =
                    prefix.empty() ? std::string{} : prefix.substr(0, prefix.size() - 2);
                global.name = lower_namespace_name(prefix + global.name);
                m.globals.push_back(std::move(global));
                continue;
            }
            const bool bodyless_class = std::any_of(
                declaration_attributes.begin(), declaration_attributes.end(),
                [](const Annotation &attribute) { return attribute.name == "datamove"; });
            if (tokens_[current_].text == "enum") {
                auto item = enumeration();
                item.name = lower_namespace_name(prefix + item.name);
                aliases_.try_emplace(item.name, Type::custom(item.name));
                for (auto &member : item.members)
                    member.type = Type::custom(item.name);
                m.spaces.push_back(std::move(item));
            } else if (tokens_[current_].text == "class") {
                auto item = space(Visibility::public_access, class_model, bodyless_class);
                item.annotations = declaration_attributes;
                item.name = lower_namespace_name(prefix + item.name);
                aliases_.try_emplace(item.name, Type::custom(item.name));
                for (auto &method : item.methods) {
                    method.owner = item.name;
                    method.namespace_name =
                        prefix.empty() ? std::string{} : prefix.substr(0, prefix.size() - 2);
                }
                if (item.model_parameter.empty())
                    m.spaces.push_back(std::move(item));
                else
                    m.models.push_back(std::move(item));
            } else if ((tokens_[current_].text == "public" || tokens_[current_].text == "private" ||
                        tokens_[current_].text == "static") &&
                       tokens_[current_ + 1].text == "class") {
                auto access = visibility();
                auto item = space(access, class_model, bodyless_class);
                item.annotations = declaration_attributes;
                item.name = lower_namespace_name(prefix + item.name);
                for (auto &method : item.methods) {
                    method.owner = item.name;
                    method.namespace_name =
                        prefix.empty() ? std::string{} : prefix.substr(0, prefix.size() - 2);
                }
                if (item.model_parameter.empty())
                    m.spaces.push_back(std::move(item));
                else
                    m.models.push_back(std::move(item));
            } else {
                current_ = declaration_start;
                auto item = function();
                item.namespace_name =
                    prefix.empty() ? std::string{} : prefix.substr(0, prefix.size() - 2);
                item.name = lower_namespace_name(prefix + item.name);
                m.functions.push_back(std::move(item));
            }
        }
    };
    declarations("");
    return m;
}

std::vector<Annotation> Parser::annotations() {
    std::vector<Annotation> result;
    std::unordered_set<std::string> names;
    while (accept("@")) {
        auto token = tokens_[current_];
        auto name = identifier();
        if (name != "like" && name != "unlike" && name != "debug" && name != "hot" &&
            name != "unhot" && name != "withobj" && name != "agree" && name != "database" &&
            name != "datamove")
            throw SourceError("unknown annotation: @" + name, token.line, token.column);
        std::string argument;
        if (name == "agree" || name == "datamove") {
            expect("(");
            if (name == "datamove") {
                if (!accept("::"))
                    error("@datamove requires an absolute target beginning with '::'");
            } else
                accept("::");
            argument = identifier();
            while (accept("::"))
                argument += "::" + identifier();
            expect(")");
            argument = lower_namespace_name(argument);
        }
        if (!names.insert(name).second && name != "agree")
            throw SourceError("duplicate annotation: @" + name, token.line, token.column);
        result.push_back({name, token.line, token.column, argument});
    }
    if ((names.contains("like") && names.contains("unlike")) ||
        (names.contains("hot") && names.contains("unhot")))
        error("conflicting annotations");
    return result;
}

FunctionAst Parser::dynamic_function(const std::string &owner, const std::string &dependency) {
    auto declaration = function(true);
    if (declaration.inline_function || declaration.const_function || declaration.generic_template ||
        declaration.self_parameter_index || declaration.operator_result ||
        is_binary_operator_name(declaration.name) || is_unary_operator_name(declaration.name) ||
        declaration.name == "[]" || declaration.name == "null" || declaration.name == "init")
        error("dimport requires concrete, non-operator function signatures");
    auto supported_type = [](const Type &value) {
        return value == Type::integer || value == Type::floating || value == Type::boolean ||
               value == Type::byte || value == Type::string;
    };
    if (declaration.result != Type::void_type && !supported_type(declaration.result))
        error("dimport return type must be int, float, bool, byte, str or void");
    for (const auto &parameter : declaration.parameters)
        if (!supported_type(parameter.type))
            error("dimport parameters must be int, float, bool, byte or str");
    if (declaration.parameters.size() > 4)
        error("dimport supports at most four parameters");
    declaration.owner = owner;
    declaration.non_type_owner = !owner.empty();
    declaration.visibility = owner.empty() ? Visibility::public_access : Visibility::static_access;
    declaration.external_library = dependency;
    return declaration;
}

ModuleAst Parser::parse_interface(const std::string &library_name) {
    ModuleAst result;
    ImportAst dependency;
    dependency.name = library_name;
    dependency.dynamic_path = library_name + ".axbin";
    const auto descriptor =
        detail::dynamic_import_dependency(dependency.name, dependency.dynamic_path);
    result.imports.push_back(std::move(dependency));
    while (tokens_[current_].kind != TokenKind::end)
        result.functions.push_back(dynamic_function({}, descriptor));
    return result;
}

FunctionAst Parser::function(bool declaration, bool class_member) {
    const auto saved_types = model_types_;
    std::string model;
    if (accept("model"))
        model = model_parameter();
    auto attributes = annotations();
    if (accept("model")) {
        if (!model.empty())
            error("duplicate model parameter declaration");
        model = model_parameter();
    }
    for (const auto &a : attributes) {
        if (a.name == "agree")
            throw SourceError("@agree requires a local handle declaration", a.line, a.column);
        if (a.name == "withobj" && !class_member)
            throw SourceError("@withobj requires a class instance method", a.line, a.column);
        if (a.name == "like" || a.name == "unlike")
            throw SourceError("branch annotation requires if or while", a.line, a.column);
    }
    const auto start = tokens_[current_];
    if (!(accept("func") || accept("function")))
        error("expected function declaration");
    FunctionAst f;
    f.annotations = std::move(attributes);
    f.line = start.line;
    f.column = start.column;
    static const std::unordered_set<std::string> operator_names{
        "+",  "-",  "*",  "/", "%", "==", "!=", "<",  ">",  "<=",
        ">=", "=<", "=>", "&", "|", "^",  "!",  "<<", ">>", "="};
    if (tokens_[current_].kind == TokenKind::identifier)
        f.name = identifier();
    else if (accept("[")) {
        expect("]");
        f.name = "[]";
    } else if (accept("(")) {
        expect(")");
        f.name = "()";
    } else if (operator_names.contains(tokens_[current_].text))
        f.name = tokens_[current_++].text;
    else
        error("expected function name or operator");
    if (accept("<")) {
        --current_;
        if (!model.empty())
            error("duplicate model parameter declaration");
        model = model_parameter();
    }
    f.model_parameter = model;
    if (!model.empty()) {
        auto parameter = Type::generic();
        parameter.name = model;
        model_types_[model] = std::move(parameter);
    }
    if (accept(":")) {
        std::optional<Visibility> access;
        bool static_method{}, result_seen{};
        while (tokens_[current_].text != "(") {
            const auto token = tokens_[current_];
            const auto &modifier = token.text;
            if (modifier == "public" || modifier == "private" || modifier == "override") {
                if (access)
                    throw SourceError("duplicate or conflicting function visibility: " + modifier,
                                      token.line, token.column);
                access = visibility();
            } else if (modifier == "static" || modifier == "inline" || modifier == "const" ||
                       modifier == "operator") {
                auto &flag = modifier == "static"   ? static_method
                             : modifier == "inline" ? f.inline_function
                             : modifier == "const"  ? f.const_function
                                                    : f.operator_result;
                if (flag)
                    throw SourceError("duplicate function modifier: " + modifier, token.line,
                                      token.column);
                flag = true;
                ++current_;
            } else {
                if (result_seen)
                    error("expected a function modifier or '(' after return type");
                f.result = type();
                result_seen = true;
            }
        }
        if (!result_seen)
            error("function return type is required after ':'");
        if (static_method && access && *access != Visibility::public_access)
            error("static cannot be combined with private or override");
        f.visibility =
            static_method ? Visibility::static_access : access.value_or(Visibility::public_access);
    } else
        f.result = Type::integer;
    expect("(");
    if (!accept(")")) {
        do {
            if (tokens_[current_].text == "self" &&
                (tokens_[current_ + 1].text == "," || tokens_[current_ + 1].text == ")")) {
                if (f.self_parameter_index)
                    error("operator may contain only one self parameter");
                f.self_parameter_index = static_cast<std::uint32_t>(f.parameters.size());
                ++current_;
            } else {
                const auto parameter_start = tokens_[current_];
                const auto parameter_index = current_;
                auto first = tokens_[current_].text == "unsigned" ? std::string{} : identifier();
                Parameter p;
                p.line = parameter_start.line;
                p.column = parameter_start.column;
                if (accept(":")) {
                    p.name = first;
                    p.type = type();
                } else {
                    current_ = parameter_index;
                    p.type = type();
                    p.name = identifier();
                }
                f.parameters.push_back(std::move(p));
            }
        } while (accept(","));
        expect(")");
    }
    const bool allow_bodyless = std::any_of(
        f.annotations.begin(), f.annotations.end(),
        [](const Annotation &attribute) { return attribute.name == "datamove"; });
    if (declaration)
        expect(";");
    else if (!allow_bodyless || !accept(";"))
        f.body = block();
    f.generic_template =
        !f.model_parameter.empty() || contains_generic(f.result) ||
        std::any_of(f.parameters.begin(), f.parameters.end(), [](const Parameter &parameter) {
            return contains_generic(parameter.type);
        });
    model_types_ = saved_types;
    return f;
}

std::vector<StmtPtr> Parser::block() {
    expect("{");
    std::vector<StmtPtr> b;
    while (!accept("}")) {
        if (tokens_[current_].kind == TokenKind::end)
            error("unterminated block");
        b.push_back(statement());
    }
    return b;
}

StmtPtr Parser::statement() {
    auto attributes = annotations();
    const auto start = tokens_[current_];
    for (const auto &a : attributes)
        if (a.name == "database" || a.name == "datamove")
            throw SourceError("data annotations require a function or class declaration", a.line,
                              a.column);
        else if (a.name == "withobj")
            throw SourceError("@withobj requires a class instance method", a.line, a.column);
    const bool agreements =
        !attributes.empty() && std::all_of(attributes.begin(), attributes.end(), [](const auto &a) {
            return a.name == "agree";
        });
    if (agreements && start.text != "value")
        error("@agree requires a local handle declaration");
    if (!attributes.empty() && !agreements && start.text != "if" && start.text != "while" &&
        start.text != "{")
        error("statement annotations require if, while or a block");
    for (const auto &a : attributes)
        if ((a.name == "like" || a.name == "unlike") && start.text != "if" && start.text != "while")
            throw SourceError("branch annotation requires if or while", a.line, a.column);
    auto located = [&](StmtPtr statement) {
        statement->line = start.line;
        statement->column = start.column;
        statement->annotations = attributes;
        return statement;
    };
    if (accept("pass")) {
        expect(";");
        return located(std::make_unique<PassStmt>());
    }
    if (accept("asm")) {
        expect("{");
        auto statement = std::make_unique<AsmStmt>();
        auto line = start.line;
        while (tokens_[current_].text != "}") {
            const auto &token = tokens_[current_++];
            if (token.kind == TokenKind::end || token.text == "{")
                throw SourceError("expected closing brace for asm block", start.line, start.column);
            while (line < token.line) {
                statement->source += '\n';
                ++line;
            }
            statement->source += token.text + " ";
        }
        expect("}");
        return located(std::move(statement));
    }
    if (start.text == "{") {
        auto statement = std::make_unique<IfStmt>();
        auto condition = std::make_unique<LiteralExpr>();
        condition->value = true;
        statement->condition = std::move(condition);
        statement->then_body = block();
        return located(std::move(statement));
    }
    const bool prefix_const = accept("const");
    if (prefix_const || accept("value")) {
        auto s = std::make_unique<VariableStmt>();
        s->name = identifier();
        expect(":");
        s->constant = prefix_const || accept("const");
        s->managed = accept("gc");
        s->type = type();
        if (accept("="))
            s->initializer = expression();
        expect(";");
        return located(std::move(s));
    }
    if (accept("free")) {
        auto s = std::make_unique<FreeStmt>();
        s->name = identifier();
        if (accept("$")) {
            s->qualifier = std::move(s->name);
            s->name = identifier();
        }
        expect(";");
        return located(std::move(s));
    }
    if (accept("return")) {
        auto s = std::make_unique<ReturnStmt>();
        if (!accept(";")) {
            s->value = expression();
            expect(";");
        }
        return located(std::move(s));
    }
    if (accept("throw")) {
        auto s = std::make_unique<ThrowStmt>();
        s->value = expression();
        expect(";");
        return located(std::move(s));
    }
    if (accept("try")) {
        auto s = std::make_unique<TryStmt>();
        s->body = block();
        do {
            const auto &token = expect("catch");
            CatchClause clause;
            clause.line = token.line;
            clause.column = token.column;
            if (accept("(")) {
                if (!accept(")")) {
                    clause.error_type = type();
                    expect(")");
                }
            }
            clause.body = block();
            s->catches.push_back(std::move(clause));
        } while (tokens_[current_].text == "catch");
        return located(std::move(s));
    }
    if (accept("if")) {
        auto root = std::make_unique<IfStmt>();
        auto *branch = root.get();
        branch->condition = expression();
        accept(";");
        branch->then_body = block();
        while (accept("elif")) {
            auto next = std::make_unique<IfStmt>();
            next->condition = expression();
            accept(";");
            next->then_body = block();
            branch->else_body.push_back(std::move(next));
            branch = static_cast<IfStmt *>(branch->else_body.back().get());
        }
        if (accept("else"))
            branch->else_body = block();
        return located(std::move(root));
    }
    if (accept("compif")) {
        auto s = std::make_unique<CompIfStmt>();
        s->condition = expression();
        accept(";");
        s->then_body = block();
        if (accept("else"))
            s->else_body = block();
        return located(std::move(s));
    }
    if (accept("while")) {
        auto s = std::make_unique<WhileStmt>();
        s->condition = expression();
        accept(";");
        s->body = block();
        return located(std::move(s));
    }
    if (accept("loop")) {
        auto s = std::make_unique<LoopStmt>();
        s->body = block();
        return located(std::move(s));
    }
    if (accept("break")) {
        expect(";");
        return located(std::make_unique<BreakStmt>());
    }
    if (accept("continue")) {
        expect(";");
        return located(std::make_unique<ContinueStmt>());
    }
    if (accept("switch")) {
        auto s = std::make_unique<SwitchStmt>();
        expect("(");
        s->value = expression();
        expect(")");
        expect("{");
        while (!accept("}")) {
            expect("case");
            if (accept("default")) {
                if (!s->default_body.empty())
                    error("duplicate switch default");
                s->default_body = block();
                continue;
            }
            SwitchCase item;
            item.value = primary();
            if (!dynamic_cast<LiteralExpr *>(item.value.get()) &&
                !dynamic_cast<MemberExpr *>(item.value.get()))
                error("case requires a literal or enum member");
            item.body = block();
            s->cases.push_back(std::move(item));
        }
        return located(std::move(s));
    }
    auto left = expression();
    if (tokens_[current_].text == "+=" || tokens_[current_].text == "-=" ||
        tokens_[current_].text == "*=" || tokens_[current_].text == "/=" ||
        tokens_[current_].text == "//=") {
        const auto token = tokens_[current_++];
        auto update = std::make_unique<UpdateExpr>();
        update->line = token.line;
        update->column = token.column;
        update->target = std::move(left);
        update->calculation = std::make_unique<BinaryExpr>();
        update->calculation->op = token.text.substr(0, token.text.size() - 1);
        update->calculation->line = token.line;
        update->calculation->column = token.column;
        update->calculation->right = expression();
        auto statement = std::make_unique<ExprStmt>();
        statement->value = std::move(update);
        expect(";");
        return located(std::move(statement));
    }
    if (accept("=")) {
        auto s = std::make_unique<AssignStmt>();
        s->target = std::move(left);
        s->value = tokens_[current_].text == "(" ? init_list() : expression();
        expect(";");
        return located(std::move(s));
    }
    auto s = std::make_unique<ExprStmt>();
    s->value = std::move(left);
    expect(";");
    return located(std::move(s));
}

ExprPtr Parser::primary() {
    const auto start = tokens_[current_];
    if (accept("::")) {
        auto address = std::make_unique<NameExpr>();
        address->name = identifier();
        while (accept("::"))
            address->name += "::" + identifier();
        address->function_address = true;
        address->line = start.line;
        address->column = start.column;
        return address;
    }
    if (tokens_[current_].kind == TokenKind::symbol && (accept("++") || accept("--"))) {
        auto update = std::make_unique<UpdateExpr>();
        update->line = start.line;
        update->column = start.column;
        update->step = true;
        update->target = primary();
        update->calculation = std::make_unique<BinaryExpr>();
        update->calculation->op = start.text == "++" ? "+" : "-";
        update->calculation->line = start.line;
        update->calculation->column = start.column;
        return update;
    }
    if (accept("not") || accept("!")) {
        auto value = expression(start.text == "!" ? 5 : 3);
        auto literal = std::make_unique<LiteralExpr>();
        literal->value = false;
        auto result = std::make_unique<BinaryExpr>();
        result->op = start.text;
        result->left = std::move(value);
        result->right = std::move(literal);
        result->line = start.line;
        result->column = start.column;
        return result;
    }
    if (accept("+") || accept("-")) {
        auto value = primary();
        auto zero = std::make_unique<LiteralExpr>();
        zero->value = std::int64_t{0};
        auto result = std::make_unique<BinaryExpr>();
        result->op = "u" + start.text;
        result->left = std::move(value);
        result->right = std::move(zero);
        result->line = start.line;
        result->column = start.column;
        return result;
    }
    if (accept("*")) {
        auto result = std::make_unique<DerefExpr>();
        result->value = primary();
        return result;
    }
    ExprPtr result;
    if (accept("{")) {
        auto array = std::make_unique<ArrayLiteralExpr>();
        if (!accept("}")) {
            do {
                array->values.push_back(expression());
            } while (accept(","));
            expect("}");
        }
        result = std::move(array);
    } else {
        const auto token = tokens_[current_++];
        if (token.kind == TokenKind::integer) {
            auto e = std::make_unique<LiteralExpr>();
            e->value = token.integer_value;
            if (token.integer_value > axiom_int_max)
                e->wide_integer_spelling = token.text;
            result = std::move(e);
        } else if (token.kind == TokenKind::floating) {
            auto e = std::make_unique<LiteralExpr>();
            e->value = std::stod(token.text);
            result = std::move(e);
        } else if (token.kind == TokenKind::string || token.kind == TokenKind::string_object) {
            auto e = std::make_unique<LiteralExpr>();
            e->value = token.text;
            e->object_string = false;
            result = std::move(e);
        } else if (token.text == "true" || token.text == "false") {
            auto e = std::make_unique<LiteralExpr>();
            e->value = token.text == "true";
            result = std::move(e);
        } else if (token.text == "unsigned") {
            auto conversion = std::make_unique<CallExpr>();
            if (accept("int"))
                conversion->name = "$unsigned_int";
            else if (accept("float"))
                conversion->name = "$unsigned_float";
            else
                error("unsigned conversion requires int or float");
            expect("(");
            conversion->arguments.push_back(expression());
            expect(")");
            result = std::move(conversion);
        } else if (token.text == "None") {
            result = std::make_unique<NoneExpr>();
        } else if (token.text == "null") {
            auto e = std::make_unique<NullExpr>();
            if (accept(":"))
                e->explicit_type = type();
            result = std::move(e);
        } else if (token.text == "(") {
            const auto saved = current_;
            std::vector<std::pair<std::size_t, Token>> saved_closers;
            auto *previous_splits = speculative_splits_;
            speculative_splits_ = &saved_closers;
            std::optional<Type> target;
            try {
                auto candidate = type();
                expect(")");
                const auto &next = tokens_[current_];
                const auto &first = tokens_[saved].text;
                static const std::unordered_set<std::string> builtin_types{
                    "int",  "float", "str",     "string", "bool",
                    "byte", "void",  "fhandle", "handle", "container"};
                const bool known = builtin_types.contains(first) || find_alias(first) ||
                                   model_types_.contains(first) || first == "unsigned" ||
                                   first == "List" || cast_type_names_.contains(first) ||
                                   first == "class" || first == "type";
                const bool unambiguous = (next.kind == TokenKind::identifier &&
                                          next.text != "and" && next.text != "or") ||
                                         next.kind == TokenKind::integer ||
                                         next.kind == TokenKind::floating ||
                                         next.kind == TokenKind::string ||
                                         next.kind == TokenKind::string_object || next.text == "(";
                if (unambiguous ||
                    (known && (next.text == "+" || next.text == "-" || next.text == "*" ||
                               next.text == "!" || next.text == "++" || next.text == "--" ||
                               next.text == "::")))
                    target = std::move(candidate);
            } catch (const SourceError &) {
            }
            speculative_splits_ = previous_splits;
            if (target) {
                auto conversion = std::make_unique<BinaryExpr>();
                conversion->op = "()";
                conversion->cast_target = std::move(target);
                conversion->left = primary();
                auto dummy = std::make_unique<LiteralExpr>();
                dummy->value = false;
                conversion->right = std::move(dummy);
                result = std::move(conversion);
            } else {
                for (auto entry = saved_closers.rbegin(); entry != saved_closers.rend(); ++entry)
                    tokens_[entry->first] = std::move(entry->second);
                current_ = saved;
                result = expression();
                expect(")");
            }
        } else if (token.kind == TokenKind::identifier) {
            if (token.text == "List" && accept("<")) {
                auto e = std::make_unique<ListExpr>();
                e->element = type();
                expect_list_close();
                expect("(");
                expect(")");
                result = std::move(e);
            } else if (token.text == "handle" && accept("<")) {
                auto e = std::make_unique<HandleExpr>();
                e->element = type();
                expect_list_close();
                expect("(");
                e->value = expression();
                expect(")");
                result = std::move(e);
            } else {
                std::string name = token.text, qualifier;
                while (tokens_[current_].text == "::" &&
                       tokens_[current_ + 1].kind == TokenKind::identifier) {
                    current_ += 2;
                    name += "::" + tokens_[current_ - 1].text;
                }
                std::optional<Type> explicit_model;
                if (name != "std::List" && tokens_[current_].text == "<") {
                    const auto saved = current_;
                    std::vector<std::pair<std::size_t, Token>> saved_closers;
                    auto *previous_splits = speculative_splits_;
                    speculative_splits_ = &saved_closers;
                    try {
                        expect("<");
                        auto argument = type();
                        expect_list_close();
                        if (tokens_[current_].text == "(" || tokens_[current_].text == "::")
                            explicit_model =
                                Type::model(lower_namespace_name(name), std::move(argument));
                        else
                            current_ = saved;
                    } catch (const SourceError &) {
                        current_ = saved;
                    }
                    speculative_splits_ = previous_splits;
                    if (!explicit_model)
                        for (auto entry = saved_closers.rbegin(); entry != saved_closers.rend();
                             ++entry)
                            tokens_[entry->first] = std::move(entry->second);
                }
                if (name == "std::List" && accept("<")) {
                    auto list = std::make_unique<ListExpr>();
                    list->element = type();
                    expect_list_close();
                    expect("(");
                    expect(")");
                    result = std::move(list);
                } else if (accept("$")) {
                    qualifier = std::move(name);
                    name = identifier();
                    while (tokens_[current_].text == "::" &&
                           tokens_[current_ + 1].kind == TokenKind::identifier) {
                        current_ += 2;
                        name += "::" + tokens_[current_ - 1].text;
                    }
                }
                const auto alias = find_alias(name);
                if (!result && accept("(")) {
                    if (alias && alias->is_list()) {
                        auto list = std::make_unique<ListExpr>();
                        list->element = alias->element_type();
                        expect(")");
                        result = std::move(list);
                    } else if (alias && alias->is_handle()) {
                        auto handle = std::make_unique<HandleExpr>();
                        handle->element = alias->element_type();
                        handle->value = expression();
                        expect(")");
                        result = std::move(handle);
                    } else if (qualifier == "member") {
                        auto self = std::make_unique<NameExpr>();
                        self->name = "self";
                        auto e = std::make_unique<MethodCallExpr>();
                        e->receiver = std::move(self);
                        e->name = std::move(name);
                        e->implicit_receiver = true;
                        if (!accept(")")) {
                            do {
                                e->arguments.push_back(expression());
                            } while (accept(","));
                            expect(")");
                        }
                        result = std::move(e);
                    } else {
                        auto e = std::make_unique<CallExpr>();
                        e->model_type = explicit_model;
                        e->name = qualifier.empty() || qualifier == "class"
                                      ? alias_receiver(std::move(name))
                                      : std::move(name);
                        e->qualifier = std::move(qualifier);
                        if (!accept(")")) {
                            do {
                                e->arguments.push_back(expression());
                            } while (accept(","));
                            expect(")");
                        }
                        result = std::move(e);
                    }
                } else if (!result && explicit_model) {
                    auto value = std::make_unique<NameExpr>();
                    value->name = explicit_model->model_name;
                    value->model_type = explicit_model;
                    result = std::move(value);
                } else if (!result && qualifier == "member") {
                    auto self = std::make_unique<NameExpr>();
                    self->name = "self";
                    auto e = std::make_unique<MemberExpr>();
                    e->value = std::move(self);
                    e->name = std::move(name);
                    result = std::move(e);
                } else if (!result) {
                    if ((qualifier.empty() && name.find("::") != std::string::npos) ||
                        qualifier == "class" || qualifier == "enum" || qualifier == "type")
                        name = alias_receiver(std::move(name));
                    if (auto split = name.rfind("::"); split != std::string::npos) {
                        auto receiver = std::make_unique<NameExpr>();
                        receiver->name = name.substr(0, split);
                        receiver->model_type = explicit_model;
                        auto member = std::make_unique<MemberExpr>();
                        member->value = std::move(receiver);
                        member->name = name.substr(split + 2);
                        member->qualifier = std::move(qualifier);
                        member->scope_access = true;
                        result = std::move(member);
                    } else {
                        auto value = std::make_unique<NameExpr>();
                        value->model_type = explicit_model;
                        value->name = std::move(name);
                        value->qualifier = std::move(qualifier);
                        result = std::move(value);
                    }
                }
            }
        } else
            error("expected expression");
    }
    while (true) {
        if (accept("[")) {
            auto index = expression();
            if (accept(":")) {
                auto node = std::make_unique<SliceExpr>();
                node->value = std::move(result);
                node->lower = std::move(index);
                node->upper = expression();
                expect("]");
                result = std::move(node);
            } else {
                expect("]");
                auto node = std::make_unique<IndexExpr>();
                node->value = std::move(result);
                node->index = std::move(index);
                result = std::move(node);
            }
        } else if (tokens_[current_].text == "." || tokens_[current_].text == "::") {
            const bool scoped = accept("::");
            if (!scoped)
                expect(".");
            auto name = identifier();
            if (accept("(")) {
                auto node = std::make_unique<MethodCallExpr>();
                node->receiver = std::move(result);
                node->name = std::move(name);
                node->scope_access = scoped;
                if (!accept(")")) {
                    do {
                        node->arguments.push_back(expression());
                    } while (accept(","));
                    expect(")");
                }
                result = std::move(node);
            } else {
                auto node = std::make_unique<MemberExpr>();
                node->value = std::move(result);
                node->name = std::move(name);
                node->scope_access = scoped;
                result = std::move(node);
            }
        } else
            break;
    }
    if (tokens_[current_].kind == TokenKind::symbol &&
        (tokens_[current_].text == "++" || tokens_[current_].text == "--")) {
        const auto token = tokens_[current_++];
        auto update = std::make_unique<UpdateExpr>();
        update->line = token.line;
        update->column = token.column;
        update->step = true;
        update->postfix = true;
        update->target = std::move(result);
        update->calculation = std::make_unique<BinaryExpr>();
        update->calculation->op = token.text == "++" ? "+" : "-";
        update->calculation->line = token.line;
        update->calculation->column = token.column;
        result = std::move(update);
    }
    if (result && result->line == 0) {
        result->line = start.line;
        result->column = start.column;
    }
    return result;
}

ExprPtr Parser::expression(int minimum) {
    auto left = primary();
    static const std::unordered_map<std::string, int> precedence{
        {"or", 1}, {"and", 1}, {"==", 3}, {"!=", 3}, {"<", 3}, {">", 3}, {"<=", 3},
        {">=", 3}, {"=<", 3},  {"=>", 3}, {"&", 4},  {"|", 4}, {"^", 4}, {"<<", 4},
        {">>", 4}, {"+", 7},   {"-", 7},  {"*", 8},  {"/", 8}, {"%", 8}};
    while (true) {
        const auto found = precedence.find(tokens_[current_].text);
        if (found == precedence.end() || found->second < minimum)
            break;
        const auto operation = tokens_[current_++];
        auto right = expression(found->second + 1);
        auto binary = std::make_unique<BinaryExpr>();
        binary->line = operation.line;
        binary->column = operation.column;
        binary->op = operation.text;
        binary->left = std::move(left);
        binary->right = std::move(right);
        left = std::move(binary);
    }
    return left;
}

ExprPtr Parser::init_list() {
    expect("(");
    auto result = std::make_unique<InitListExpr>();
    if (!accept(")")) {
        do {
            result->arguments.push_back(expression());
        } while (accept(","));
        expect(")");
    }
    return result;
}

namespace {
Type substitute_generic(const Type &type, const Type &concrete, std::string_view parameter = {}) {
    if (!type.model_name.empty())
        return Type::model(type.model_name,
                           substitute_generic(type.signature.at(0), concrete, parameter));
    if (type.is_nullable())
        return Type::nullable(substitute_generic(type.element_type(), concrete, parameter));
    if (type.is_generic())
        return parameter.empty() || type.name == parameter ? concrete : type;
    if (type.kind == TypeKind::array && contains_generic(type.element_type()))
        return Type::array(substitute_generic(type.element_type(), concrete, parameter),
                           type.length);
    if (type.is_list() && contains_generic(type.element_type()))
        return Type::list(substitute_generic(type.element_type(), concrete, parameter));
    if (type.is_handle() && contains_generic(type.element_type()))
        return Type::handle(substitute_generic(type.element_type(), concrete, parameter));
    return type;
}

bool generic_accepts(const Type &generic, const Type &concrete) {
    if (concrete.name == "$None")
        return false;
    if (!contains_generic(generic))
        return generic == concrete;
    if (generic.is_generic())
        return generic.allowed_types.empty() ||
               std::find(generic.allowed_types.begin(), generic.allowed_types.end(),
                         concrete.display()) != generic.allowed_types.end();
    if (generic.kind != concrete.kind)
        return false;
    if (!generic.model_name.empty())
        return generic.model_name == concrete.model_name &&
               generic_accepts(generic.signature.at(0), concrete.signature.at(0));
    if (generic.kind == TypeKind::array && generic.length != concrete.length)
        return false;
    return generic_accepts(generic.element_type(), concrete.element_type());
}

bool bind_generic(const Type &pattern, const Type &actual, std::optional<Type> &binding) {
    if (actual.name == "$None")
        return false;
    if (pattern.is_generic()) {
        if (!generic_accepts(pattern, actual))
            return false;
        if (binding && *binding != actual)
            return false;
        binding = actual;
        return true;
    }
    if (!contains_generic(pattern))
        return pattern == actual;
    if (!pattern.model_name.empty())
        return pattern.model_name == actual.model_name &&
               bind_generic(pattern.signature.at(0), actual.signature.at(0), binding);
    if (pattern.kind != actual.kind ||
        (pattern.kind == TypeKind::array && pattern.length != actual.length))
        return false;
    return bind_generic(pattern.element_type(), actual.element_type(), binding);
}

ExprPtr clone_expression(const Expr *source, const Type *concrete = nullptr,
                         std::string_view generic_name = {}) {
    if (!source)
        return {};
    ExprPtr result;
    if (dynamic_cast<const NoneExpr *>(source)) {
        result = std::make_unique<NoneExpr>();
    } else if (auto *read = dynamic_cast<const NullableReadExpr *>(source)) {
        auto node = std::make_unique<NullableReadExpr>();
        node->value = clone_expression(read->value.get(), concrete, generic_name);
        node->presence = read->presence;
        result = std::move(node);
    } else if (auto *literal = dynamic_cast<const LiteralExpr *>(source)) {
        auto node = std::make_unique<LiteralExpr>();
        node->value = literal->value;
        node->object_string = literal->object_string;
        node->wide_integer_spelling = literal->wide_integer_spelling;
        result = std::move(node);
    } else if (auto *null_value = dynamic_cast<const NullExpr *>(source)) {
        auto node = std::make_unique<NullExpr>();
        if (null_value->explicit_type)
            node->explicit_type =
                substitute_generic(*null_value->explicit_type,
                                   concrete ? *concrete : *null_value->explicit_type, generic_name);
        node->resolved_symbol = null_value->resolved_symbol;
        node->resolved_origin = null_value->resolved_origin;
        node->builtin_default = null_value->builtin_default;
        result = std::move(node);
    } else if (auto *name = dynamic_cast<const NameExpr *>(source)) {
        auto node = std::make_unique<NameExpr>();
        node->name = name->name;
        node->qualifier = name->qualifier;
        node->function_address = name->function_address;
        node->resolved_symbol = name->resolved_symbol;
        result = std::move(node);
    } else if (auto *update = dynamic_cast<const UpdateExpr *>(source)) {
        auto node = std::make_unique<UpdateExpr>();
        node->target = clone_expression(update->target.get(), concrete, generic_name);
        auto calculation = clone_expression(update->calculation.get(), concrete, generic_name);
        node->calculation.reset(static_cast<BinaryExpr *>(calculation.release()));
        node->postfix = update->postfix;
        node->step = update->step;
        result = std::move(node);
    } else if (auto *binary = dynamic_cast<const BinaryExpr *>(source)) {
        auto node = std::make_unique<BinaryExpr>();
        node->op = binary->op;
        if (binary->cast_target)
            node->cast_target =
                concrete ? substitute_generic(*binary->cast_target, *concrete, generic_name)
                         : *binary->cast_target;
        node->resolved_symbol = binary->resolved_symbol;
        node->overloaded = binary->overloaded;
        node->receiver_right = binary->receiver_right;
        node->nullable_equality = binary->nullable_equality;
        node->none_test = binary->none_test;
        node->left = clone_expression(binary->left.get(), concrete, generic_name);
        node->right = clone_expression(binary->right.get(), concrete, generic_name);
        result = std::move(node);
    } else if (auto *call = dynamic_cast<const CallExpr *>(source)) {
        auto node = std::make_unique<CallExpr>();
        node->name = call->name;
        node->qualifier = call->qualifier;
        for (const auto &argument : call->arguments)
            node->arguments.push_back(clone_expression(argument.get(), concrete));
        result = std::move(node);
    } else if (auto *method = dynamic_cast<const MethodCallExpr *>(source)) {
        auto node = std::make_unique<MethodCallExpr>();
        node->receiver = clone_expression(method->receiver.get(), concrete, generic_name);
        node->name = method->name;
        node->scope_access = method->scope_access;
        node->implicit_receiver = method->implicit_receiver;
        for (const auto &argument : method->arguments)
            node->arguments.push_back(clone_expression(argument.get(), concrete));
        result = std::move(node);
    } else if (auto *initializers = dynamic_cast<const InitListExpr *>(source)) {
        auto node = std::make_unique<InitListExpr>();
        for (const auto &argument : initializers->arguments)
            node->arguments.push_back(clone_expression(argument.get(), concrete));
        result = std::move(node);
    } else if (auto *array = dynamic_cast<const ArrayLiteralExpr *>(source)) {
        auto node = std::make_unique<ArrayLiteralExpr>();
        for (const auto &value : array->values)
            node->values.push_back(clone_expression(value.get(), concrete));
        result = std::move(node);
    } else if (auto *list = dynamic_cast<const ListExpr *>(source)) {
        auto node = std::make_unique<ListExpr>();
        node->element =
            concrete ? substitute_generic(list->element, *concrete, generic_name) : list->element;
        result = std::move(node);
    } else if (auto *handle = dynamic_cast<const HandleExpr *>(source)) {
        auto node = std::make_unique<HandleExpr>();
        node->element = concrete ? substitute_generic(handle->element, *concrete, generic_name)
                                 : handle->element;
        node->value = clone_expression(handle->value.get(), concrete, generic_name);
        result = std::move(node);
    } else if (auto *deref = dynamic_cast<const DerefExpr *>(source)) {
        auto node = std::make_unique<DerefExpr>();
        node->value = clone_expression(deref->value.get(), concrete, generic_name);
        result = std::move(node);
    } else if (auto *slice = dynamic_cast<const SliceExpr *>(source)) {
        auto node = std::make_unique<SliceExpr>();
        node->value = clone_expression(slice->value.get(), concrete, generic_name);
        node->lower = clone_expression(slice->lower.get(), concrete, generic_name);
        node->upper = clone_expression(slice->upper.get(), concrete, generic_name);
        result = std::move(node);
    } else if (auto *index = dynamic_cast<const IndexExpr *>(source)) {
        auto node = std::make_unique<IndexExpr>();
        node->value = clone_expression(index->value.get(), concrete, generic_name);
        node->index = clone_expression(index->index.get(), concrete, generic_name);
        node->resolved_symbol = index->resolved_symbol;
        node->overloaded = index->overloaded;
        result = std::move(node);
    } else if (auto *size = dynamic_cast<const SizeExpr *>(source)) {
        auto node = std::make_unique<SizeExpr>();
        node->value = clone_expression(size->value.get(), concrete, generic_name);
        result = std::move(node);
    } else if (auto *member = dynamic_cast<const MemberExpr *>(source)) {
        auto node = std::make_unique<MemberExpr>();
        node->value = clone_expression(member->value.get(), concrete, generic_name);
        node->name = member->name;
        node->qualifier = member->qualifier;
        node->scope_access = member->scope_access;
        node->container_type = member->container_type;
        result = std::move(node);
    } else
        throw SourceError("cannot clone generic expression");
    if (source->model_type)
        result->model_type = concrete
                                 ? substitute_generic(*source->model_type, *concrete, generic_name)
                                 : *source->model_type;
    result->line = source->line;
    result->column = source->column;
    return result;
}

StmtPtr clone_statement(const Statement &source, const Type *concrete,
                        std::string_view generic_name);

std::vector<StmtPtr> clone_statements(const std::vector<StmtPtr> &source, const Type *concrete = nullptr,
                                      std::string_view generic_name = {}) {
    std::vector<StmtPtr> result;
    for (const auto &statement : source)
        result.push_back(clone_statement(*statement, concrete, generic_name));
    return result;
}

StmtPtr clone_statement(const Statement &source, const Type *concrete,
                        std::string_view generic_name = {}) {
    StmtPtr result;
    if (auto *variable = dynamic_cast<const VariableStmt *>(&source)) {
        auto node = std::make_unique<VariableStmt>();
        node->name = variable->name;
        node->type = concrete ? substitute_generic(variable->type, *concrete, generic_name)
                              : variable->type;
        node->constant = variable->constant;
        node->managed = variable->managed;
        node->initializer = clone_expression(variable->initializer.get(), concrete, generic_name);
        result = std::move(node);
    } else if (auto *assembly = dynamic_cast<const AsmStmt *>(&source)) {
        auto node = std::make_unique<AsmStmt>();
        node->source = assembly->source;
        node->referenced_locals = assembly->referenced_locals;
        node->boolean_locals = assembly->boolean_locals;
        result = std::move(node);
    } else if (auto *free_statement = dynamic_cast<const FreeStmt *>(&source)) {
        auto node = std::make_unique<FreeStmt>();
        node->name = free_statement->name;
        node->qualifier = free_statement->qualifier;
        result = std::move(node);
    } else if (auto *assignment = dynamic_cast<const AssignStmt *>(&source)) {
        auto node = std::make_unique<AssignStmt>();
        node->target = clone_expression(assignment->target.get(), concrete, generic_name);
        node->value = clone_expression(assignment->value.get(), concrete, generic_name);
        result = std::move(node);
    } else if (auto *return_statement = dynamic_cast<const ReturnStmt *>(&source)) {
        auto node = std::make_unique<ReturnStmt>();
        node->value = clone_expression(return_statement->value.get(), concrete, generic_name);
        result = std::move(node);
    } else if (auto *expression = dynamic_cast<const ExprStmt *>(&source)) {
        auto node = std::make_unique<ExprStmt>();
        node->value = clone_expression(expression->value.get(), concrete, generic_name);
        result = std::move(node);
    } else if (auto *branch = dynamic_cast<const IfStmt *>(&source)) {
        auto node = std::make_unique<IfStmt>();
        node->condition = clone_expression(branch->condition.get(), concrete, generic_name);
        node->then_body = clone_statements(branch->then_body, concrete, generic_name);
        node->else_body = clone_statements(branch->else_body, concrete, generic_name);
        result = std::move(node);
    } else if (auto *compile_branch = dynamic_cast<const CompIfStmt *>(&source)) {
        auto node = std::make_unique<CompIfStmt>();
        node->condition =
            clone_expression(compile_branch->condition.get(), concrete, generic_name);
        node->then_body = clone_statements(compile_branch->then_body, concrete, generic_name);
        node->else_body = clone_statements(compile_branch->else_body, concrete, generic_name);
        result = std::move(node);
    } else if (auto *while_statement = dynamic_cast<const WhileStmt *>(&source)) {
        auto node = std::make_unique<WhileStmt>();
        node->condition =
            clone_expression(while_statement->condition.get(), concrete, generic_name);
        node->body = clone_statements(while_statement->body, concrete, generic_name);
        result = std::move(node);
    } else if (auto *loop = dynamic_cast<const LoopStmt *>(&source)) {
        auto node = std::make_unique<LoopStmt>();
        node->body = clone_statements(loop->body, concrete, generic_name);
        result = std::move(node);
    } else if (dynamic_cast<const PassStmt *>(&source))
        result = std::make_unique<PassStmt>();
    else if (dynamic_cast<const BreakStmt *>(&source))
        result = std::make_unique<BreakStmt>();
    else if (dynamic_cast<const ContinueStmt *>(&source))
        result = std::make_unique<ContinueStmt>();
    else if (auto *switch_statement = dynamic_cast<const SwitchStmt *>(&source)) {
        auto node = std::make_unique<SwitchStmt>();
        node->value = clone_expression(switch_statement->value.get(), concrete, generic_name);
        node->equality_symbol = switch_statement->equality_symbol;
        for (const auto &item : switch_statement->cases) {
            SwitchCase entry;
            entry.value = clone_expression(item.value.get(), concrete, generic_name);
            entry.body = clone_statements(item.body, concrete, generic_name);
            node->cases.push_back(std::move(entry));
        }
        node->default_body =
            clone_statements(switch_statement->default_body, concrete, generic_name);
        result = std::move(node);
    } else if (auto *try_statement = dynamic_cast<const TryStmt *>(&source)) {
        auto node = std::make_unique<TryStmt>();
        node->body = clone_statements(try_statement->body, concrete, generic_name);
        for (const auto &clause : try_statement->catches) {
            CatchClause copy;
            copy.error_type = clause.error_type;
            copy.body = clone_statements(clause.body, concrete, generic_name);
            copy.line = clause.line;
            copy.column = clause.column;
            node->catches.push_back(std::move(copy));
        }
        result = std::move(node);
    } else if (auto *throw_statement = dynamic_cast<const ThrowStmt *>(&source)) {
        auto node = std::make_unique<ThrowStmt>();
        node->value = clone_expression(throw_statement->value.get(), concrete, generic_name);
        result = std::move(node);
    } else
        throw SourceError("cannot clone generic statement");
    result->line = source.line;
    result->column = source.column;
    result->annotations = source.annotations;
    return result;
}

struct GenericBindings {
    std::vector<std::optional<Type>> parameters;
    std::optional<Type> primary;
};

bool contains_model_parameter(const Type &type, std::string_view name) {
    if (type.is_generic())
        return type.name == name;
    if (!type.model_name.empty())
        return contains_model_parameter(type.signature.at(0), name);
    if (type.is_array() || type.is_handle() || type.is_nullable())
        return contains_model_parameter(type.element_type(), name);
    return false;
}

GenericBindings uniform_bindings(const FunctionAst &source, const Type &concrete) {
    GenericBindings result;
    result.parameters.resize(source.parameters.size());
    result.primary = concrete;
    for (std::size_t index = 0; index < source.parameters.size(); ++index)
        if (contains_generic(source.parameters[index].type))
            result.parameters[index] = concrete;
    return result;
}

Type specialized_parameter(const FunctionAst &source, std::size_t index,
                           const GenericBindings &bindings) {
    const auto &pattern = source.parameters[index].type;
    if (!contains_generic(pattern))
        return pattern;
    if (index >= bindings.parameters.size() || !bindings.parameters[index])
        return pattern;
    return substitute_generic(pattern, *bindings.parameters[index]);
}

FunctionAst specialize_function(const FunctionAst &source, const GenericBindings &bindings,
                                std::string_view class_parameter = {}) {
    if (!bindings.primary)
        throw SourceError("generic specialization has no primary binding");
    FunctionAst result;
    result.name = source.name;
    result.result = substitute_generic(source.result, *bindings.primary, class_parameter);
    result.owner = source.owner;
    result.native_name = source.native_name;
    result.external_library = source.external_library;
    result.external_symbol = source.external_symbol;
    result.namespace_name = source.namespace_name;
    result.origin = source.origin;
    result.source_path = source.source_path;
    result.generic_binding = *bindings.primary;
    result.self_parameter_index = source.self_parameter_index;
    result.non_type_owner = source.non_type_owner;
    result.c_external = source.c_external;
    result.operator_result = source.operator_result;
    result.visibility = source.visibility;
    result.line = source.line;
    result.column = source.column;
    for (std::size_t index = 0; index < source.parameters.size(); ++index) {
        const auto &parameter = source.parameters[index];
        result.parameters.push_back({parameter.name, specialized_parameter(source, index, bindings),
                                     parameter.line, parameter.column});
    }
    result.annotations = source.annotations;
    result.inline_function = source.inline_function;
    result.const_function = source.const_function;
    result.model_parameter = class_parameter.empty() ? std::string{} : source.model_parameter;
    result.body = clone_statements(source.body, &*bindings.primary, class_parameter);
    if (!class_parameter.empty()) {
        for (std::size_t index = 0; index < result.parameters.size(); ++index)
            result.parameters[index].type = substitute_generic(source.parameters[index].type,
                                                               *bindings.primary, class_parameter);
        result.generic_template = !result.model_parameter.empty() ||
                                  contains_generic(result.result) ||
                                  std::any_of(result.parameters.begin(), result.parameters.end(),
                                              [](const auto &parameter) {
                                                  return contains_generic(parameter.type);
                                              });
    }
    return result;
}
} // namespace

#include "compile_time.inc"
#include "model_classes.inc"
#include "declaration_moves.inc"

void TypeChecker::check(ModuleAst &module, bool require_main) {
    apply_declaration_moves(module);
    ModelClasses models(module);
    models.scan();
    for (const auto &space : module.spaces)
        for (const auto &method : space.methods) {
            if (method.name == "()" && method.result == Type::void_type)
                throw SourceError("conversion operator requires a value result", method.line,
                                  method.column);
            if (method.const_function && method.name == "init")
                throw SourceError("init cannot be const", method.line, method.column);
        }
    for (const auto &function : module.functions)
        if (function.const_function && function.name == "main")
            throw SourceError("main cannot be const", function.line, function.column);
    CompileTimeEngine compile_time(module);
    prepare_compile_time_globals(module);
    std::unordered_map<std::string, SpaceAst *> spaces;
    std::unordered_map<std::string, std::uint32_t> static_slots;
    std::uint32_t next_static_slot{};
    for (auto &space : module.spaces) {
        if (!spaces.emplace(space.name, &space).second)
            throw SourceError("duplicate space: " + space.name, space.line, space.column);
        std::unordered_set<std::string> friend_names;
        for (const auto &item : space.friends) {
            const auto key = std::to_string(static_cast<unsigned>(item.kind)) + ":" + item.target +
                             ":" + item.member;
            if (!friend_names.insert(key).second) {
                throw SourceError("duplicate friend declaration in " + space.name, item.line,
                                  item.column);
            }
        }
        std::unordered_map<std::string, bool> member_names;
        for (const auto &member : space.members)
            if (!member_names.emplace(member.name, true).second)
                throw SourceError("duplicate member: " + space.name + "." + member.name,
                                  member.line, member.column);
        std::unordered_map<std::string, bool> method_signatures;
        for (const auto &method : space.methods) {
            std::string symbol;
            if (method.generic_template) {
                symbol = space.name + "::" + method.name + "<generic>(";
                for (const auto &parameter : method.parameters)
                    symbol += parameter.type.display() + ",";
                symbol += method.self_parameter_index
                              ? (*method.self_parameter_index == 0 ? "self-left)" : "self-right)")
                              : ")";
            } else
                symbol = ast_function_symbol(method);
            if (!method_signatures.emplace(symbol, true).second)
                throw SourceError("duplicate method: " + symbol, method.line, method.column);
        }
    }
    for (auto &space : module.spaces)
        if (!space.base_name.empty() && !spaces.contains(space.base_name))
            throw SourceError("unknown base space: " + space.base_name, space.line, space.column);
    for (auto &space : module.spaces)
        if (!space.base_name.empty() && spaces.at(space.base_name)->enumeration)
            throw SourceError("enum cannot be inherited: " + space.base_name, space.line,
                              space.column);
    for (auto &space : module.spaces) {
        std::unordered_set<std::string> visited;
        for (auto *current = &space; current && !current->base_name.empty();
             current = spaces.at(current->base_name)) {
            if (!visited.insert(current->name).second)
                throw SourceError("circular space inheritance: " + space.name, space.line,
                                  space.column);
            if (current->base_name == space.name)
                throw SourceError("circular space inheritance: " + space.name, space.line,
                                  space.column);
        }
    }
    auto is_space_or_derived = [&](const Type &type, std::string_view base_name) {
        if (!type.is_custom())
            return false;
        for (auto *current = spaces.at(type.name); current;
             current = current->base_name.empty() ? nullptr : spaces.at(current->base_name))
            if (current->name == base_name)
                return true;
        return false;
    };
    std::function<std::vector<std::pair<SpaceAst *, SpaceMember *>>(SpaceAst &)> physical_members =
        [&](SpaceAst &space) {
            std::vector<std::pair<SpaceAst *, SpaceMember *>> result;
            if (!space.base_name.empty())
                result = physical_members(*spaces.at(space.base_name));
            for (auto &member : space.members)
                if (member.visibility != Visibility::static_access)
                    result.emplace_back(&space, &member);
            return result;
        };
    auto visible_member =
        [&](SpaceAst &space,
            const std::string &name) -> std::optional<std::pair<SpaceAst *, SpaceMember *>> {
        for (auto &member : space.members)
            if (member.name == name)
                return std::pair{&space, &member};
        for (auto *base = space.base_name.empty() ? nullptr : spaces.at(space.base_name); base;
             base = base->base_name.empty() ? nullptr : spaces.at(base->base_name))
            for (auto &member : base->members)
                if (member.name == name && member.visibility == Visibility::override_access)
                    return std::pair{base, &member};
        return std::nullopt;
    };
    const auto list_enabled = spaces.contains("List") && spaces.at("List")->list_template;
    std::function<bool(const Type &)> known_type = [&](const Type &type) {
        if (!type.model_name.empty() && contains_generic(type))
            return true;
        if (type.is_nullable()) {
            const auto base = type.element_type();
            if (base.is_custom() && spaces.contains(base.name) && spaces.at(base.name)->non_type &&
                !spaces.at(base.name)->enumeration)
                return false;
            return known_type(base);
        }
        if (type.is_fhandle())
            return !type.signature.empty() &&
                   std::all_of(type.signature.begin(), type.signature.end(), known_type);
        if (type.is_generic() || type.is_container()) {
            for (const auto &name : type.allowed_types) {
                if (name == "void" || name == "container" || name.starts_with("container<") ||
                    name.starts_with("handle<"))
                    return false;
                const bool builtin = name == "int" || name == "float" || name == "bool" ||
                                     name == "unsigned int" || name == "unsigned float" ||
                                     name == "str" || name == "byte";
                if (!builtin && !spaces.contains(name) && !name.starts_with("List<") &&
                    !name.ends_with("]"))
                    return false;
            }
            return true;
        }
        if (type.is_list())
            return list_enabled && known_type(type.element_type());
        if (type.kind == TypeKind::array || type.is_handle())
            return known_type(type.element_type());
        if (type.qualifier == "type") {
            if (type.is_custom())
                throw SourceError("type$ requires a built-in type: " + type.display());
        } else if (type.qualifier == "class") {
            if (!type.is_custom() || !spaces.contains(type.name) ||
                spaces.at(type.name)->enumeration)
                throw SourceError("class$ requires a class type: " + type.display());
        } else if (type.qualifier == "enum") {
            if (!type.is_custom() || !spaces.contains(type.name) ||
                !spaces.at(type.name)->enumeration)
                throw SourceError("enum$ requires an enum type: " + type.display());
        } else if (!type.qualifier.empty())
            throw SourceError("unknown type qualifier: " + type.qualifier);
        return !type.is_custom() || spaces.contains(type.name);
    };
    std::unordered_set<std::string> alias_names;
    for (const auto &alias : module.aliases) {
        if (!alias_names.insert(alias.name).second || spaces.contains(alias.name))
            throw SourceError("duplicate type alias or class: " + alias.name, alias.line,
                              alias.column);
        if (!known_type(alias.type))
            throw SourceError("unknown type alias target: " + alias.type.display(), alias.line,
                              alias.column);
        if (alias.type.is_custom() && spaces.at(alias.type.name)->non_type &&
            !spaces.at(alias.type.name)->enumeration)
            throw SourceError("type alias target is a non-type namespace: " + alias.type.name,
                              alias.line, alias.column);
    }
    for (const auto &space : module.spaces) {
        for (const auto &member : space.members) {
            if (member.type == Type::void_type)
                throw SourceError("member cannot have void type: " + space.name + "." + member.name,
                                  member.line, member.column);
            if (member.type.is_handle())
                throw SourceError("handle cannot be stored as a member: " + space.name + "." +
                                      member.name,
                                  member.line, member.column);
            if (!known_type(member.type))
                throw SourceError("unknown member type: " + member.type.display(), member.line,
                                  member.column);
        }
        for (const auto &method : space.methods) {
            if (is_unary_operator_name(method.name) &&
                (!is_binary_operator_name(method.name) || method.parameters.empty())) {
                if (!method.operator_result)
                    throw SourceError("operator return type must include the operator marker: " +
                                          space.name + "." + method.name,
                                      method.line, method.column);
                if (!method.self_parameter_index || *method.self_parameter_index != 0 ||
                    !method.parameters.empty())
                    throw SourceError(method.name + " operator method requires only self",
                                      method.line, method.column);
                if (method.visibility == Visibility::static_access || space.non_type)
                    throw SourceError("operator must be an instance method: " + space.name + "." +
                                          method.name,
                                      method.line, method.column);
            }
            if (method.name == "init" && method.visibility == Visibility::override_access)
                throw SourceError("init method cannot be inherited: " + space.name + ".init",
                                  method.line, method.column);
            if (method.name == "null") {
                if (!method.operator_result || method.self_parameter_index ||
                    !method.parameters.empty() || method.result == Type::void_type)
                    throw SourceError(
                        "null operator method requires operator, no parameters and a value result; self is forbidden",
                        method.line, method.column);
            }
            if (is_binary_operator_name(method.name) &&
                !(is_unary_operator_name(method.name) && method.parameters.empty())) {
                if (!method.operator_result)
                    throw SourceError("operator return type must include the operator marker: " +
                                          space.name + "." + method.name,
                                      method.line, method.column);
                if (!method.self_parameter_index || method.parameters.size() != 1 ||
                    *method.self_parameter_index > 1)
                    throw SourceError(
                        "operator overload requires exactly one self parameter and one value parameter: " +
                            space.name + "." + method.name,
                        method.line, method.column);
                if (method.name == "[]" && *method.self_parameter_index != 0)
                    throw SourceError("index operator requires self as its first parameter: " +
                                          space.name + ".[]",
                                      method.line, method.column);
                if (method.name == "=" &&
                    (*method.self_parameter_index != 0 || method.result != Type::void_type))
                    throw SourceError("assignment operator requires self first and void result",
                                      method.line, method.column);
                if (method.visibility == Visibility::static_access || space.non_type)
                    throw SourceError("operator must be an instance method: " + space.name + "." +
                                          method.name,
                                      method.line, method.column);
            } else if (method.name != "null" && !is_unary_operator_name(method.name) &&
                       (method.self_parameter_index || method.operator_result))
                throw SourceError(
                    "operator marker and self parameter are only valid for operator methods: " +
                        method.name,
                    method.line, method.column);
            if (method.result.is_handle())
                throw SourceError("handle cannot be a method return type: " + method.name,
                                  method.line, method.column);
            if (!known_type(method.result))
                throw SourceError("unknown method result type: " + method.result.display(),
                                  method.line, method.column);
            for (const auto &parameter : method.parameters) {
                if (parameter.type == Type::void_type)
                    throw SourceError("parameter cannot have void type: " + parameter.name,
                                      parameter.line, parameter.column);
                if (!known_type(parameter.type))
                    throw SourceError("unknown parameter type: " + parameter.type.display(),
                                      parameter.line, parameter.column);
            }
        }
        for (std::uint32_t index = 0; index < space.members.size(); ++index)
            if (space.members[index].visibility == Visibility::static_access)
                static_slots.emplace(space.name + "." + space.members[index].name,
                                     next_static_slot++);
    }
    std::function<Type(Expr &)> initializer_type = [&](Expr &e) -> Type {
        if (auto *call = dynamic_cast<CallExpr *>(&e); call && call->name == "$interpolate") {
            if (call->arguments.size() != 1)
                throw SourceError("interpolation requires exactly one expression", e.line,
                                  e.column);
            const auto type = initializer_type(*call->arguments.at(0));
            if (type != Type::integer && type != Type::floating && type != Type::boolean &&
                type != Type::byte && type != Type::string && type != Type::custom("string"))
                throw SourceError("unsupported interpolation value type: " + type.display(), e.line,
                                  e.column);
            return e.inferred = Type::string;
        }
        if (dynamic_cast<NoneExpr *>(&e))
            return e.inferred = Type::custom("$None");
        if (auto *literal = dynamic_cast<LiteralExpr *>(&e)) {
            check_signed_literal(*literal);
            if (std::holds_alternative<std::int64_t>(literal->value))
                return e.inferred = Type::integer;
            if (std::holds_alternative<double>(literal->value))
                return e.inferred = Type::floating;
            if (std::holds_alternative<bool>(literal->value))
                return e.inferred = Type::boolean;
            return e.inferred = literal->object_string ? Type::custom("string") : Type::string;
        }
        if (auto *list = dynamic_cast<ListExpr *>(&e)) {
            auto result = Type::list(list->element);
            if (!known_type(result))
                throw SourceError("List requires import cpp and a known element type");
            return e.inferred = result;
        }
        if (auto *array = dynamic_cast<ArrayLiteralExpr *>(&e)) {
            if (array->values.empty())
                throw SourceError("cannot infer empty initializer array");
            auto element = initializer_type(*array->values.front());
            for (std::size_t n = 1; n < array->values.size(); ++n)
                if (initializer_type(*array->values[n]) != element)
                    throw SourceError("initializer array type mismatch");
            return e.inferred =
                       Type::array(element, static_cast<std::uint32_t>(array->values.size()));
        }
        if (auto *binary = dynamic_cast<BinaryExpr *>(&e)) {
            auto left = initializer_type(*binary->left), right = initializer_type(*binary->right);
            if (left == Type::integer && right == Type::integer)
                return e.inferred = Type::integer;
            if ((left == Type::integer || left == Type::floating) &&
                (right == Type::integer || right == Type::floating))
                return e.inferred = Type::floating;
            if (left == Type::string && right == Type::string && binary->op == "+")
                return e.inferred = Type::string;
        }
        throw SourceError("initializer must be a self-contained expression");
    };
    auto container_accepts_concrete = [](const Type &target, const Type &actual) {
        if (target.is_nullable())
            return actual == target.element_type() || actual.name == "$None";
        return target.is_container() && actual != Type::void_type && !actual.is_handle() &&
               !actual.is_container() &&
               (target.allowed_types.empty() ||
                std::find(target.allowed_types.begin(), target.allowed_types.end(),
                          actual.display()) != target.allowed_types.end());
    };
    for (auto &space : module.spaces)
        for (auto &member : space.members) {
            if (member.type.is_generic() && !member.initializer)
                throw SourceError("auto member requires an initializer: " + space.name + "." +
                                      member.name,
                                  member.line, member.column);
            if (member.initializer) {
                try {
                    if (space.enumeration) {
                        if (!dynamic_cast<LiteralExpr *>(member.initializer.get()) ||
                            !std::holds_alternative<std::int64_t>(
                                static_cast<LiteralExpr *>(member.initializer.get())->value))
                            throw SourceError("enum value must be an integer literal");
                        member.initializer->inferred = member.type;
                    } else {
                        auto actual = unsigned_literal(member.type, *member.initializer)
                                          ? member.type
                                          : initializer_type(*member.initializer);
                        if (member.type.is_generic()) {
                            if (!generic_accepts(member.type, actual))
                                throw SourceError("auto member type is outside its allowed set: " +
                                                  actual.display());
                            member.type = actual;
                        } else if (actual != member.type &&
                                   !container_accepts_concrete(member.type, actual))
                            throw SourceError("member initializer type mismatch: " + space.name +
                                              "." + member.name);
                    }
                } catch (const SourceError &error) {
                    if (error.has_location())
                        throw;
                    throw SourceError(error.message(), member.line, member.column);
                }
            }
        }
    std::unordered_map<std::string, GlobalAst *> globals;
    for (auto &global : module.globals) {
        if (!globals.emplace(global.origin + '\x1f' + global.name, &global).second)
            throw SourceError("duplicate global variable: " + global.name, global.line,
                              global.column);
        if (spaces.contains(global.name))
            throw SourceError("global variable conflicts with space: " + global.name, global.line,
                              global.column);
        if (!global.constant)
            throw SourceError("global variable must be const: " + global.name, global.line,
                              global.column);
        if (global.type == Type::void_type)
            throw SourceError("global variable cannot have void type: " + global.name, global.line,
                              global.column);
        if (global.type.is_handle())
            throw SourceError("handle cannot be stored as a global: " + global.name, global.line,
                              global.column);
        if (!known_type(global.type))
            throw SourceError("unknown global variable type: " + global.type.display(), global.line,
                              global.column);
        if (global.type.is_custom() && spaces.at(global.type.name)->non_type &&
            !spaces.at(global.type.name)->enumeration)
            throw SourceError("non-type space cannot be used as a global value type: " +
                                  global.type.name,
                              global.line, global.column);
        if (!global.initializer)
            throw SourceError("global const requires initializer: " + global.name, global.line,
                              global.column);
        try {
            auto actual = unsigned_literal(global.type, *global.initializer)
                              ? global.type
                              : initializer_type(*global.initializer);
            if (global.type.is_generic()) {
                if (!generic_accepts(global.type, actual))
                    throw SourceError("auto global type is outside its allowed set: " +
                                      actual.display());
                global.type = actual;
            }
            if (global.type == Type::byte && actual == Type::integer)
                if (auto *literal = dynamic_cast<LiteralExpr *>(global.initializer.get()))
                    if (auto *value = std::get_if<std::int64_t>(&literal->value);
                        value && *value >= 0 && *value <= 255) {
                        literal->inferred = Type::byte;
                        actual = Type::byte;
                    }
            if (actual != global.type && !container_accepts_concrete(global.type, actual))
                throw SourceError("global initializer type mismatch: " + global.name);
        } catch (const SourceError &error) {
            if (error.has_location())
                throw;
            throw SourceError(error.message(), global.line, global.column);
        }
        global.slot = next_static_slot++;
    }
    for (const auto &function : module.functions) {
        if (binary_operator_spelling(function.name) == "=")
            throw SourceError("assignment operator must be a class instance method", function.line,
                              function.column);
        if (binary_operator_spelling(function.name) == "()" && function.result == Type::void_type)
            throw SourceError("conversion operator requires a value result", function.line,
                              function.column);
        if (is_null_operator_name(function.name)) {
            if (!function.operator_result && function.external_library.empty())
                throw SourceError("null return type must include the operator marker",
                                  function.line, function.column);
            if (function.self_parameter_index || !function.parameters.empty() ||
                function.result == Type::void_type)
                throw SourceError(
                    "null operator must be a zero-parameter function with a value result",
                    function.line, function.column);
        } else if (is_binary_operator_name(function.name) &&
                   !(is_unary_operator_name(function.name) && function.parameters.size() == 1 &&
                     !function.self_parameter_index)) {
            if (!function.operator_result && function.external_library.empty())
                throw SourceError("operator return type must include the operator marker: " +
                                      function.name,
                                  function.line, function.column);
            if (function.self_parameter_index || function.parameters.size() != 2)
                throw SourceError(
                    "free operator overload requires exactly two typed value parameters: " +
                        function.name,
                    function.line, function.column);
        } else if (is_unary_operator_name(function.name)) {
            if (!function.operator_result && function.external_library.empty())
                throw SourceError("operator return type must include the operator marker: " +
                                      function.name,
                                  function.line, function.column);
            if (function.self_parameter_index || function.parameters.size() != 1)
                throw SourceError("free " + function.name +
                                      " operator requires exactly one typed parameter",
                                  function.line, function.column);
        } else if (function.self_parameter_index || function.operator_result)
            throw SourceError(
                "operator marker and self parameter are only valid for operator overloads: " +
                    function.name,
                function.line, function.column);
        if (function.result.is_handle())
            throw SourceError("handle cannot be a function return type: " + function.name,
                              function.line, function.column);
        if (!known_type(function.result))
            throw SourceError("unknown function result type: " + function.result.display(),
                              function.line, function.column);
        for (const auto &parameter : function.parameters) {
            if (parameter.type == Type::void_type)
                throw SourceError("parameter cannot have void type: " + parameter.name,
                                  parameter.line, parameter.column);
            if (!known_type(parameter.type))
                throw SourceError("unknown parameter type: " + parameter.type.display(),
                                  parameter.line, parameter.column);
        }
    }
    std::unordered_map<std::string, std::vector<FunctionAst *>> funcs;
    for (auto &f : module.functions) {
        auto &overloads = funcs[f.name];
        const auto duplicate =
            std::any_of(overloads.begin(), overloads.end(), [&](const FunctionAst *existing) {
                if (existing->origin != f.origin ||
                    existing->parameters.size() != f.parameters.size())
                    return false;
                if ((f.name == "null" || binary_operator_spelling(f.name) == "()") &&
                    existing->result != f.result)
                    return false;
                for (std::size_t index = 0; index < f.parameters.size(); ++index)
                    if (existing->parameters[index].type != f.parameters[index].type)
                        return false;
                return true;
            });
        if (duplicate)
            throw SourceError("duplicate function overload: " + f.name, f.line, f.column);
        overloads.push_back(&f);
    }
    std::vector<FunctionAst *> entries;
    if (funcs.contains("main"))
        for (auto *entry : funcs.at("main"))
            if (!module.restrict_imports || entry->origin == "__root")
                entries.push_back(entry);
    if (require_main && entries.empty())
        throw SourceError("missing main function", 1, 1);
    if (require_main && (entries.size() != 1 || !entries.front()->parameters.empty()))
        throw SourceError("main must have exactly one zero-parameter overload",
                          entries.front()->line, entries.front()->column);
    auto has_private_access = [](const SpaceAst &declaring, const FunctionAst &accessor) {
        if (accessor.owner == declaring.name) {
            return true;
        }
        return std::any_of(declaring.friends.begin(), declaring.friends.end(),
                           [&](const FriendAst &item) {
                               if (item.kind == FriendKind::function) {
                                   return accessor.owner.empty() && accessor.name == item.target;
                               }
                               if (item.kind == FriendKind::class_type) {
                                   return !accessor.owner.empty() && accessor.owner == item.target;
                               }
                               return accessor.owner == item.target && accessor.name == item.member;
                           });
    };
    std::unordered_set<std::string> handle_write_functions;
    auto agreement_key = [](const FunctionAst &function) {
        return ast_function_symbol(function) + '\x1f' + function.origin;
    };
    std::string agreement_namespace;
    std::function<void(const std::vector<StmtPtr> &)> collect_statement_agreements =
        [&](const auto &body) {
            for (const auto &statement : body) {
                for (const auto &annotation : statement->annotations) {
                    if (annotation.name != "agree")
                        continue;
                    const auto *variable = dynamic_cast<const VariableStmt *>(statement.get());
                    if (!variable || !variable->type.is_handle() || !variable->initializer ||
                        !dynamic_cast<const HandleExpr *>(variable->initializer.get()))
                        throw SourceError("@agree requires an owned local handle declaration",
                                          annotation.line, annotation.column);
                    auto found = funcs.find(annotation.argument);
                    if (!agreement_namespace.empty() && !annotation.argument.starts_with("nsp_")) {
                        const auto scoped = funcs.find(
                            lower_namespace_name(agreement_namespace + "::" + annotation.argument));
                        if (scoped != funcs.end())
                            found = scoped;
                    }
                    bool matched = false;
                    if (found != funcs.end())
                        for (const auto *candidate : found->second)
                            if (std::any_of(candidate->parameters.begin(),
                                            candidate->parameters.end(),
                                            [&](const auto &parameter) {
                                                return parameter.type == variable->type;
                                            })) {
                                handle_write_functions.insert(agreement_key(*candidate));
                                matched = true;
                            }
                    if (!matched)
                        throw SourceError("@agree target must be a function accepting " +
                                              variable->type.display() + ": " + annotation.argument,
                                          annotation.line, annotation.column);
                }
                if (auto *branch = dynamic_cast<const IfStmt *>(statement.get())) {
                    collect_statement_agreements(branch->then_body);
                    collect_statement_agreements(branch->else_body);
                } else if (auto *compile_branch =
                               dynamic_cast<const CompIfStmt *>(statement.get())) {
                    collect_statement_agreements(compile_branch->then_body);
                    collect_statement_agreements(compile_branch->else_body);
                } else if (auto *loop = dynamic_cast<const WhileStmt *>(statement.get()))
                    collect_statement_agreements(loop->body);
                else if (auto *infinite_loop = dynamic_cast<const LoopStmt *>(statement.get()))
                    collect_statement_agreements(infinite_loop->body);
                else if (auto *attempt = dynamic_cast<const TryStmt *>(statement.get())) {
                    collect_statement_agreements(attempt->body);
                    for (const auto &clause : attempt->catches)
                        collect_statement_agreements(clause.body);
                } else if (auto *selection = dynamic_cast<const SwitchStmt *>(statement.get())) {
                    for (const auto &item : selection->cases)
                        collect_statement_agreements(item.body);
                    collect_statement_agreements(selection->default_body);
                }
            }
        };
    for (const auto &function : module.functions) {
        agreement_namespace = function.namespace_name;
        collect_statement_agreements(function.body);
    }
    for (const auto &space : module.spaces)
        for (const auto &method : space.methods) {
            agreement_namespace = method.namespace_name;
            collect_statement_agreements(method.body);
        }
    std::unordered_set<std::string> concrete_symbols;
    for (auto &function : module.functions)
        if (!function.generic_template)
            concrete_symbols.insert(ast_function_symbol(function));
    for (auto &space : module.spaces)
        for (auto &method : space.methods)
            if (!method.generic_template)
                concrete_symbols.insert(ast_function_symbol(method));
    std::vector<FunctionAst> generated;
    auto instantiate = [&](const FunctionAst &source, const auto &raw_binding) {
        GenericBindings bindings;
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(raw_binding)>, Type>)
            bindings = uniform_bindings(source, raw_binding);
        else
            bindings = raw_binding;
        auto specialized = specialize_function(source, bindings);
        models.function(specialized);
        for (auto &space : module.spaces)
            spaces.try_emplace(space.name, &space);
        auto symbol = ast_function_symbol(specialized);
        if (concrete_symbols.insert(symbol).second)
            generated.push_back(specialize_function(source, bindings));
        return std::pair{std::move(symbol), specialized.result};
    };
    std::vector<FunctionAst *> checked_functions;
    for (auto &function : module.functions)
        if (!function.generic_template)
            checked_functions.push_back(&function);
    for (auto &space : module.spaces)
        for (auto &method : space.methods)
            if (!method.generic_template)
                checked_functions.push_back(&method);
    std::unordered_map<std::string, decltype(funcs)> visible_function_tables;
    for (auto *function : checked_functions) {
        auto &f = *function;
        auto function_visible = [&](const FunctionAst &candidate) {
            const auto imports = module.direct_imports.find(f.origin);
            return !module.restrict_imports || candidate.origin.empty() ||
                   candidate.origin == f.origin ||
                   (candidate.visibility == Visibility::public_access &&
                    imports != module.direct_imports.end() &&
                    imports->second.contains(candidate.origin));
        };
        auto [visible_entry, first_origin] = visible_function_tables.try_emplace(f.origin);
        auto &visible_functions = visible_entry->second;
        if (first_origin)
            for (const auto &[name, overloads] : funcs)
                for (auto *candidate : overloads)
                    if (function_visible(*candidate))
                        visible_functions[name].push_back(candidate);

        if (!f.native_name.empty() || !f.external_library.empty())
            continue;
        std::unordered_map<std::string, std::pair<Type, bool>> env;
        std::unordered_set<std::string> initialized, parameter_names, handle_operators;
        std::unordered_map<std::string, std::vector<bool>> array_initialized;
        if (!f.owner.empty() && f.visibility != Visibility::static_access && !f.non_type_owner &&
            f.name != "null") {
            env.emplace("self", std::pair{Type::custom(f.owner), false});
            initialized.insert("self");
        }
        for (auto &p : f.parameters) {
            if (!env.emplace(p.name, std::pair{p.type, false}).second)
                throw SourceError("duplicate parameter: " + p.name, p.line, p.column);
            parameter_names.insert(p.name);
            initialized.insert(p.name);
            if (p.type.is_array() && p.type.length)
                array_initialized.emplace(p.name, std::vector<bool>(*p.type.length, true));
        }
        bool returned = false;
        auto namespace_name = [&](std::string_view name) {
            return f.namespace_name.empty()
                       ? std::string(name)
                       : lower_namespace_name(f.namespace_name + "::" + std::string(name));
        };
        auto global_candidates = [&](const std::string &name, const std::string &qualifier) {
            std::vector<GlobalAst *> result;
            auto add = [&](GlobalAst *global) {
                if (std::find(result.begin(), result.end(), global) == result.end())
                    result.push_back(global);
            };
            if (qualifier == "namespace") {
                auto wanted = namespace_name(name);
                for (auto &global : module.globals)
                    if (global.name == wanted)
                        add(&global);
            } else if (qualifier == "static") {
                for (auto &global : module.globals)
                    if (global.origin == f.origin && global.namespace_name.empty() &&
                        global.name == name)
                        add(&global);
            } else if (qualifier.starts_with("lib_")) {
                auto origin = qualifier.substr(4);
                for (auto &global : module.globals)
                    if (global.origin == origin && global.namespace_name.empty() &&
                        global.name == name)
                        add(&global);
            } else if (qualifier.empty()) {
                auto wanted = namespace_name(name);
                for (auto &global : module.globals)
                    if (global.name == wanted ||
                        (global.namespace_name.empty() && global.name == name))
                        add(&global);
            }
            return result;
        };
        auto resolve_name = [&](NameExpr &name, bool read) -> Type {
            if (name.global)
                return name.inferred;
            const auto &q = name.qualifier;
            if (!q.empty() && q != "local" && q != "argv" && q != "namespace" && q != "static" &&
                !q.starts_with("lib_"))
                throw SourceError("unknown caller qualifier: " + q);
            auto local = env.find(name.name);
            const bool is_parameter = parameter_names.contains(name.name);
            if (q == "local" || q == "argv") {
                const bool wanted =
                    q == "argv" ? is_parameter
                                : local != env.end() && !is_parameter && name.name != "self";
                if (!wanted)
                    throw SourceError(q + "$ does not name a " +
                                      (q == "argv" ? std::string("parameter: ")
                                                   : std::string("local variable: ")) +
                                      name.name);
                if (read && !initialized.contains(name.name))
                    throw SourceError("use of uninitialized variable: " + name.name);
                return name.inferred = local->second.first;
            }
            auto candidates = global_candidates(name.name, q);
            if (q.empty() && local != env.end()) {
                if (!candidates.empty())
                    throw SourceError("ambiguous variable reference: " + name.name);
                if (read && !initialized.contains(name.name))
                    throw SourceError("use of uninitialized variable: " + name.name);
                return name.inferred = local->second.first;
            }
            if (candidates.size() > 1)
                throw SourceError("ambiguous variable reference: " + name.name);
            if (candidates.empty())
                throw SourceError("undefined variable: " + name.name);
            name.name = candidates.front()->name;
            name.resolved_origin = candidates.front()->origin;
            name.global = true;
            name.global_index = candidates.front()->slot;
            return name.inferred = candidates.front()->type;
        };
        auto null_candidates = [&]() {
            std::vector<FunctionAst *> result;
            auto add = [&](const std::string &name) {
                if (auto found = visible_functions.find(name); found != visible_functions.end())
                    for (auto *candidate : found->second)
                        if (candidate->name.ends_with("null") &&
                            (candidate->operator_result || !candidate->external_library.empty()) &&
                            std::find(result.begin(), result.end(), candidate) == result.end())
                            result.push_back(candidate);
            };
            add(namespace_name("null"));
            add("null");
            for (auto &space : module.spaces)
                for (auto &method : space.methods)
                    if (method.name == "null" && (method.visibility != Visibility::private_access ||
                                                  has_private_access(space, f)))
                        result.push_back(&method);
            return result;
        };
        auto resolve_null = [&](NullExpr &value, const Type &expected) -> Type {
            if (value.explicit_type && *value.explicit_type != expected)
                throw SourceError("typed null does not match contextual type: expected " +
                                  expected.display() + ", got " + value.explicit_type->display());
            if (expected == Type::void_type || expected.is_generic())
                throw SourceError("null requires a concrete contextual type or null:<type>");
            FunctionAst *exact{};
            FunctionAst *generic{};
            std::optional<Type> binding;
            for (auto *candidate : null_candidates()) {
                if (candidate->parameters.size() != 0)
                    continue;
                if (candidate->generic_template) {
                    std::optional<Type> candidate_binding;
                    if (bind_generic(candidate->result, expected, candidate_binding) &&
                        candidate_binding) {
                        if (generic)
                            throw SourceError("ambiguous generic null operator for type: " +
                                              expected.display());
                        generic = candidate;
                        binding = candidate_binding;
                    }
                } else if (candidate->result == expected) {
                    if (exact)
                        throw SourceError("ambiguous null operator for type: " +
                                          expected.display());
                    exact = candidate;
                }
            }
            auto *selected = exact ? exact : generic;
            value.explicit_type = expected;
            if (!selected) {
                const bool primitive = expected == Type::integer || expected == Type::floating ||
                                       expected == Type::boolean || expected == Type::byte ||
                                       expected == Type::string;
                const bool standard_object =
                    expected.is_custom() &&
                    (expected.name == "string" || expected.name == "file") &&
                    spaces.contains(expected.name);
                const bool standard_list = expected.is_list() && spaces.contains("List");
                if (!primitive && !standard_object && !standard_list)
                    throw SourceError("no null operator for type: " + expected.display());
                value.builtin_default = true;
                value.resolved_symbol.clear();
                value.resolved_origin.clear();
                return value.inferred = expected;
            }
            value.resolved_origin = selected->origin;
            if (selected->generic_template)
                value.resolved_symbol =
                    instantiate(*selected, uniform_bindings(*selected, *binding)).first;
            else
                value.resolved_symbol = ast_function_symbol(*selected);
            return value.inferred = expected;
        };
        CompileTimeEngine::Environment shift_constants;
        const auto shift_scalar_type = [](const Type &type) {
            return type == Type::integer || type == Type::byte || type == Type::floating ||
                   type == Type::boolean || type == Type::string;
        };
        auto forget_shift_values = [&]() {
            std::erase_if(shift_constants, [&](const auto &entry) {
                auto found = env.find(entry.first);
                return found == env.end() || !found->second.second;
            });
        };
        std::function<Type(Expr &)> expr;
        auto resolve_address = [&](NameExpr &address, const Type *expected) -> Type {
            std::vector<FunctionAst *> candidates;
            const auto lowered = lower_namespace_name(address.name);
            if (auto found = visible_functions.find(lowered); found != visible_functions.end())
                candidates = found->second;
            if (auto split = address.name.rfind("::"); split != std::string::npos) {
                const auto owner = lower_namespace_name(address.name.substr(0, split));
                const auto method = address.name.substr(split + 2);
                if (auto space = spaces.find(owner); space != spaces.end()) {
                    for (auto &candidate : space->second->methods) {
                        if (candidate.name == method &&
                            (candidate.visibility == Visibility::static_access ||
                             candidate.non_type_owner))
                            candidates.push_back(&candidate);
                    }
                }
            }
            FunctionAst *selected{};
            Type selected_type;
            for (auto *candidate : candidates) {
                if (candidate->generic_template || candidate->const_function)
                    continue;
                std::vector<Type> signature{candidate->result};
                for (const auto &parameter : candidate->parameters)
                    signature.push_back(parameter.type);
                auto actual = Type::function_handle(std::move(signature));
                if (expected && actual != *expected)
                    continue;
                if (selected)
                    throw SourceError("ambiguous function address: ::" + address.name);
                selected = candidate;
                selected_type = std::move(actual);
            }
            if (!selected)
                throw SourceError("no matching function address: ::" + address.name +
                                  (expected ? " for " + expected->display() : ""));
            address.resolved_symbol = ast_function_symbol(*selected);
            address.resolved_origin = selected->origin;
            return address.inferred = selected_type;
        };
        std::size_t catch_depth{};
        std::function<Type(Expr &)> update_target;
        auto accepts_type = [](const Type &expected, const Type &actual) {
            if (expected == actual)
                return true;
            if (expected.is_nullable())
                return actual == expected.element_type() || actual.name == "$None";
            if (actual.is_nullable() || actual.name == "$None")
                return false;
            if (!expected.is_container() || actual == Type::void_type || actual.is_handle())
                return false;
            if (actual.is_container()) {
                if (expected.allowed_types.empty())
                    return true;
                if (actual.allowed_types.empty())
                    return false;
                return std::all_of(actual.allowed_types.begin(), actual.allowed_types.end(),
                                   [&](const std::string &name) {
                                       return std::find(expected.allowed_types.begin(),
                                                        expected.allowed_types.end(),
                                                        name) != expected.allowed_types.end();
                                   });
            }
            return expected.allowed_types.empty() ||
                   std::find(expected.allowed_types.begin(), expected.allowed_types.end(),
                             actual.display()) != expected.allowed_types.end();
        };
        auto match_arguments = [&](FunctionAst &candidate, std::vector<ExprPtr> &arguments,
                                   GenericBindings &bindings,
                                   const Type *explicit_binding = nullptr) {
            if (candidate.parameters.size() != arguments.size())
                return false;
            if (explicit_binding && candidate.model_parameter.empty())
                return false;
            std::optional<Type> model_binding;
            if (explicit_binding)
                model_binding = *explicit_binding;
            bindings.parameters.resize(candidate.parameters.size());
            for (std::size_t n = 0; n < arguments.size(); ++n) {
                Type actual;
                if (auto *null_value = dynamic_cast<NullExpr *>(arguments[n].get())) {
                    if (!null_value->explicit_type)
                        continue;
                    actual = *null_value->explicit_type;
                } else if (auto *address = dynamic_cast<NameExpr *>(arguments[n].get());
                           address && address->function_address &&
                           candidate.parameters[n].type.is_fhandle())
                    actual = resolve_address(*address, &candidate.parameters[n].type);
                else
                    actual = expr(*arguments[n]);
                if (candidate.generic_template) {
                    const auto &pattern = candidate.parameters[n].type;
                    const bool named = !candidate.model_parameter.empty() &&
                                       contains_model_parameter(pattern, candidate.model_parameter);
                    auto &binding = named ? model_binding : bindings.parameters[n];
                    if (!bind_generic(pattern, actual, binding))
                        return false;
                    if (named)
                        bindings.parameters[n] = model_binding;
                    if (bindings.parameters[n] && !bindings.primary)
                        bindings.primary = bindings.parameters[n];
                } else if (!accepts_type(candidate.parameters[n].type, actual))
                    return false;
            }
            if (!candidate.model_parameter.empty()) {
                if (!model_binding)
                    return false;
                bindings.primary = model_binding;
            }
            if (candidate.generic_template && !bindings.primary)
                return false;
            for (std::size_t n = 0; n < arguments.size(); ++n)
                if (auto *null_value = dynamic_cast<NullExpr *>(arguments[n].get());
                    null_value && !null_value->explicit_type) {
                    if (candidate.generic_template &&
                        contains_generic(candidate.parameters[n].type) && !bindings.parameters[n])
                        bindings.parameters[n] = bindings.primary;
                    auto expected = candidate.generic_template
                                        ? specialized_parameter(candidate, n, bindings)
                                        : candidate.parameters[n].type;
                    if (expected.is_generic())
                        return false;
                }
            if (!candidate.generic_template) {
                // An exact signature takes precedence over lifting T arguments to T?.
                bool lifted{};
                for (std::size_t n = 0; n < arguments.size(); ++n)
                    if (!dynamic_cast<NullExpr *>(arguments[n].get()) &&
                        candidate.parameters[n].type.is_nullable() &&
                        expr(*arguments[n]) == candidate.parameters[n].type.element_type())
                        lifted = true;
                if (lifted) {
                    auto exact = [&](const FunctionAst &other) {
                        if (&other == &candidate || other.name != candidate.name ||
                            other.origin != candidate.origin || other.generic_template ||
                            other.parameters.size() != arguments.size())
                            return false;
                        for (std::size_t n = 0; n < arguments.size(); ++n)
                            if (dynamic_cast<NullExpr *>(arguments[n].get()) ||
                                other.parameters[n].type != expr(*arguments[n]))
                                return false;
                        return true;
                    };
                    const auto &family = candidate.owner.empty()
                                             ? module.functions
                                             : spaces.at(candidate.owner)->methods;
                    if (std::any_of(family.begin(), family.end(), exact))
                        return false;
                }
            }
            return true;
        };
        auto overload_message = [&](const std::string &name, std::vector<ExprPtr> &arguments,
                                    const std::vector<FunctionAst *> &candidates,
                                    std::string_view reason = "no matching function overload: ") {
            std::ostringstream message;
            message << reason << name << "\nselected: " << name << '(';
            for (std::size_t i = 0; i < arguments.size(); ++i) {
                if (i)
                    message << ", ";
                if (auto *null_value = dynamic_cast<NullExpr *>(arguments[i].get()))
                    message << (null_value->explicit_type ? null_value->explicit_type->display()
                                                          : "null");
                else
                    message << expr(*arguments[i]).display();
            }
            message << ')';
            if (!candidates.empty())
                message << "\ncandidates:";
            for (const auto *candidate : candidates) {
                const auto registered =
                    candidate->owner.empty() ? lower_namespace_name(candidate->name)
                    : candidate->owner.starts_with("nsp_")
                        ? candidate->owner + "_" + candidate->name
                        : lower_namespace_name(candidate->owner + "::" + candidate->name);
                message << "\n  func " << registered << '(';
                for (std::size_t i = 0; i < candidate->parameters.size(); ++i) {
                    if (i)
                        message << ", ";
                    const auto &parameter = candidate->parameters[i];
                    message << parameter.name << ':' << parameter.type.display();
                }
                message << ") -> " << candidate->result.display();
                if (candidate->generic_template)
                    message << " [template]";
                if (candidate->parameters.size() != arguments.size())
                    message << " (expects " << candidate->parameters.size() << " arguments)";
            }
            return message.str();
        };
        auto resolve_null_arguments = [&](FunctionAst &candidate, std::vector<ExprPtr> &arguments,
                                          const std::optional<GenericBindings> &bindings) {
            for (std::size_t n = 0; n < arguments.size(); ++n)
                if (auto *null_value = dynamic_cast<NullExpr *>(arguments[n].get())) {
                    auto expected = candidate.generic_template
                                        ? specialized_parameter(candidate, n, *bindings)
                                        : candidate.parameters[n].type;
                    resolve_null(*null_value,
                                 expected.is_nullable() ? expected.element_type() : expected);
                }
        };
        auto checked_read = [&](ExprPtr &value) -> Type {
            auto type = expr(*value);
            if (!type.is_nullable())
                return type;
            auto read = std::make_unique<NullableReadExpr>();
            read->line = value->line;
            read->column = value->column;
            read->inferred = type.element_type();
            read->value = std::move(value);
            value = std::move(read);
            return value->inferred;
        };
        auto nullable_name = [](Expr *value) -> NameExpr * {
            while (value) {
                if (auto *read = dynamic_cast<NullableReadExpr *>(value))
                    value = read->value.get();
                else if (auto *member = dynamic_cast<MemberExpr *>(value);
                         member && member->name == "value" && member->value->inferred.is_nullable())
                    value = member->value.get();
                else
                    return dynamic_cast<NameExpr *>(value);
            }
            return nullptr;
        };
        expr = [&](Expr &e) -> Type {
            if (dynamic_cast<NoneExpr *>(&e))
                return e.inferred = Type::custom("$None");
            if (auto *read = dynamic_cast<NullableReadExpr *>(&e)) {
                auto type = expr(*read->value);
                if (!type.is_nullable())
                    throw SourceError("checked read requires nullable type", e.line, e.column);
                return e.inferred = read->presence ? Type::boolean : type.element_type();
            }
            if (auto *update = dynamic_cast<UpdateExpr *>(&e)) {
                if (auto *name = dynamic_cast<NameExpr *>(update->target.get()))
                    shift_constants.erase(name->name);
                const auto target_type = update_target(*update->target);
                if (update->step) {
                    if (target_type.kind != TypeKind::integer &&
                        target_type.kind != TypeKind::floating) {
                        throw SourceError("increment/decrement requires int or float", e.line,
                                          e.column);
                    }
                    auto unit = std::make_unique<LiteralExpr>();
                    unit->value = target_type.kind == TypeKind::floating
                                      ? bytecode::Constant{1.0}
                                      : bytecode::Constant{std::int64_t{1}};
                    update->calculation->right = std::move(unit);
                }
                update->calculation->left = clone_expression(update->target.get());
                if (expr(*update->calculation) != target_type) {
                    throw SourceError("compound update result must match target type: " +
                                          target_type.display(),
                                      e.line, e.column);
                }
                return e.inferred = target_type;
            }
            if (auto *cast_11 = dynamic_cast<LiteralExpr *>(&e)) {
                check_signed_literal(*cast_11);
                if (std::holds_alternative<std::int64_t>(cast_11->value))
                    return e.inferred = Type::integer;
                if (std::holds_alternative<double>(cast_11->value))
                    return e.inferred = Type::floating;
                if (std::holds_alternative<bool>(cast_11->value))
                    return e.inferred = Type::boolean;
                return e.inferred = cast_11->object_string ? Type::custom("string") : Type::string;
            }
            if (auto *cast_12 = dynamic_cast<NullExpr *>(&e)) {
                if (!cast_12->explicit_type)
                    throw SourceError("null requires a contextual type or null:<type>");
                return resolve_null(*cast_12, *cast_12->explicit_type);
            }
            if (auto *cast_13 = dynamic_cast<NameExpr *>(&e))
                return cast_13->function_address
                           ? resolve_address(*cast_13, cast_13->inferred.is_fhandle()
                                                           ? &cast_13->inferred
                                                           : nullptr)
                           : resolve_name(*cast_13, true);
            if (auto *cast_14 = dynamic_cast<ListExpr *>(&e)) {
                auto result = Type::list(cast_14->element);
                if (!known_type(result))
                    throw SourceError("List requires import cpp and a known element type");
                return e.inferred = result;
            }
            if (auto *cast_15 = dynamic_cast<HandleExpr *>(&e)) {
                auto result = Type::handle(cast_15->element);
                if (!known_type(result))
                    throw SourceError("handle requires a known target type");
                if (expr(*cast_15->value) != cast_15->element)
                    throw SourceError("handle target type mismatch: expected " +
                                      cast_15->element.display());
                return e.inferred = result;
            }
            if (auto *cast_16 = dynamic_cast<DerefExpr *>(&e)) {
                auto owner = expr(*cast_16->value);
                if (!owner.is_handle())
                    throw SourceError("dereference requires a handle");
                return e.inferred = owner.element_type();
            }
            if (auto *x = dynamic_cast<CallExpr *>(&e)) {
                if (!x->resolved_symbol.empty())
                    return e.inferred;
                if (x->name == "string")
                    x->name = "str";
                if (x->name == "string::paste" || x->name == "str::paste")
                    x->name = "$str_paste";
                if (x->name == "string::int_str" || x->name == "str::int_str")
                    x->name = "$str_int_str";
                if (x->name == "$unsigned_int" || x->name == "$unsigned_float") {
                    const auto target = x->name == "$unsigned_int" ? Type::unsigned_integer
                                                                   : Type::unsigned_floating;
                    auto &argument = *x->arguments.front();
                    if (!unsigned_literal(target, argument)) {
                        const auto source = expr(argument);
                        if (source.kind != target.kind)
                            throw SourceError(
                                "unsigned conversion requires the corresponding numeric type",
                                e.line, e.column);
                    }
                    return e.inferred = target;
                }
                if (x->name == "$interpolate") {
                    if (x->arguments.size() != 1)
                        throw SourceError("interpolation requires exactly one expression", e.line,
                                          e.column);
                    const auto type = [&]() {
                        try {
                            return checked_read(x->arguments.at(0));
                        } catch (const SourceError &error) {
                            if (error.has_location())
                                throw;
                            const auto &argument = *x->arguments.front();
                            throw SourceError(error.message(), argument.line, argument.column);
                        }
                    }();
                    if (type == Type::string) {
                        x->resolved_symbol = "$interpolate.identity";
                        return e.inferred = Type::string;
                    }
                    if (type != Type::integer && type != Type::floating && type != Type::boolean &&
                        type != Type::byte && type != Type::custom("string"))
                        throw SourceError("unsupported interpolation value type: " + type.display(),
                                          e.line, e.column);
                }
                const auto source_name = x->name;
                const auto lowered_name = lower_namespace_name(source_name);
                if (x->qualifier == "type")
                    throw SourceError("type$ names a type and cannot be called: " + source_name);
                if (x->qualifier == "enum")
                    throw SourceError("enum$ names an enum and cannot be called: " + source_name);
                if (!x->qualifier.empty() && x->qualifier != "class") {
                    const auto &q = x->qualifier;
                    if (q == "local" || q == "argv")
                        throw SourceError(q + "$ cannot select a function: " + source_name);
                    if (q != "namespace" && q != "static" && !q.starts_with("lib_"))
                        throw SourceError("unknown caller qualifier: " + q);
                    std::vector<Type> argument_types;
                    for (auto &argument : x->arguments)
                        argument_types.push_back(expr(*argument));
                    std::vector<FunctionAst *> candidates;
                    std::vector<FunctionAst *> registered;
                    auto consider = [&](FunctionAst *candidate) {
                        registered.push_back(candidate);
                        if (candidate->parameters.size() != argument_types.size())
                            return;
                        for (std::size_t n = 0; n < argument_types.size(); ++n)
                            if (!accepts_type(candidate->parameters[n].type, argument_types[n]))
                                return;
                        candidates.push_back(candidate);
                    };
                    if (q == "namespace") {
                        auto wanted = namespace_name(source_name);
                        if (auto found = visible_functions.find(wanted);
                            found != visible_functions.end())
                            for (auto *candidate : found->second)
                                consider(candidate);
                    } else if (q == "static") {
                        if (auto found = visible_functions.find(lowered_name);
                            found != visible_functions.end())
                            for (auto *candidate : found->second)
                                if (candidate->origin == f.origin &&
                                    candidate->namespace_name.empty())
                                    consider(candidate);
                    } else {
                        auto origin = q.substr(4);
                        if (auto found = visible_functions.find(lowered_name);
                            found != visible_functions.end())
                            for (auto *candidate : found->second)
                                if (candidate->origin == origin &&
                                    candidate->namespace_name.empty())
                                    consider(candidate);
                    }
                    if (candidates.size() > 1)
                        throw SourceError("ambiguous function reference: " + source_name);
                    if (candidates.empty())
                        throw SourceError(overload_message(q + "$" + source_name, x->arguments,
                                                           registered,
                                                           "no matching function for qualifier "));
                    auto *selected = candidates.front();
                    x->name = selected->name;
                    x->resolved_origin = selected->origin;
                    x->resolved_symbol = ast_function_symbol(*selected);
                    return e.inferred = selected->result;
                }
                if (auto space_it = spaces.find(lowered_name); space_it != spaces.end()) {
                    x->name = lowered_name;
                    auto &space = *space_it->second;
                    if (x->qualifier == "class" && space.enumeration)
                        throw SourceError("class$ requires a class: " + source_name);
                    if (space.non_type)
                        throw SourceError("space is not a constructible type: " + space.name);
                    std::vector<FunctionAst *> registered;
                    FunctionAst *init{};
                    FunctionAst *generic_init{};
                    std::optional<GenericBindings> generic_binding;
                    for (auto &method : space.methods) {
                        const auto accessible_init =
                            method.visibility == Visibility::public_access ||
                            (method.visibility == Visibility::private_access &&
                             has_private_access(space, f));
                        if (method.name != "init" || !accessible_init) {
                            continue;
                        }
                        registered.push_back(&method);
                        GenericBindings binding;
                        if (!match_arguments(method, x->arguments, binding)) {
                            continue;
                        }
                        if (method.generic_template) {
                            if (generic_init) {
                                throw SourceError("ambiguous generic init overload: " + space.name);
                            }
                            generic_init = &method;
                            generic_binding = std::move(binding);
                        } else {
                            if (init) {
                                throw SourceError("ambiguous init overload: " + space.name);
                            }
                            init = &method;
                        }
                    }
                    if (!init && generic_init && generic_binding) {
                        init = generic_init;
                    }
                    if (!init) {
                        throw SourceError(overload_message(space.name, x->arguments, registered,
                                                           "no matching accessible init: "));
                    }
                    resolve_null_arguments(*init, x->arguments,
                                           init->generic_template
                                               ? generic_binding
                                               : std::optional<GenericBindings>{});
                    x->constructs_space = true;
                    x->member_count = static_cast<std::uint32_t>(physical_members(space).size());
                    if (init->generic_template)
                        x->resolved_symbol = instantiate(*init, *generic_binding).first;
                    else
                        x->resolved_symbol = ast_function_symbol(*init);
                    return e.inferred = Type::custom(space.name);
                }
                if (x->qualifier.empty()) {
                    std::vector<FunctionAst *> named_candidates;
                    auto add_named = [&](const std::string &name) {
                        if (auto found = visible_functions.find(name);
                            found != visible_functions.end())
                            for (auto *candidate : found->second)
                                if (std::find(named_candidates.begin(), named_candidates.end(),
                                              candidate) == named_candidates.end())
                                    named_candidates.push_back(candidate);
                    };
                    if (source_name.find("::") != std::string::npos)
                        add_named(lowered_name);
                    else {
                        add_named(namespace_name(source_name));
                        add_named(source_name);
                    }
                    if (!named_candidates.empty()) {
                        FunctionAst *selected{};
                        FunctionAst *generic_selected{};
                        std::optional<GenericBindings> generic_binding;
                        for (auto *candidate : named_candidates) {
                            GenericBindings binding;
                            if (!match_arguments(*candidate, x->arguments, binding,
                                                 x->model_type ? &x->model_type->signature.at(0)
                                                               : nullptr))
                                continue;
                            if (candidate->generic_template) {
                                if (generic_selected)
                                    throw SourceError("ambiguous generic function reference: " +
                                                      source_name);
                                generic_selected = candidate;
                                generic_binding = std::move(binding);
                            } else {
                                if (selected)
                                    throw SourceError("ambiguous function reference: " +
                                                      source_name);
                                selected = candidate;
                            }
                        }
                        if (selected) {
                            resolve_null_arguments(*selected, x->arguments, std::nullopt);
                            x->name = selected->name;
                            x->resolved_origin = selected->origin;
                            x->resolved_symbol = ast_function_symbol(*selected);
                            return e.inferred = selected->result;
                        }
                        if (generic_selected && generic_binding) {
                            resolve_null_arguments(*generic_selected, x->arguments,
                                                   generic_binding);
                            auto [symbol, result] =
                                instantiate(*generic_selected, *generic_binding);
                            x->name = generic_selected->name;
                            x->resolved_origin = generic_selected->origin;
                            x->resolved_symbol = std::move(symbol);
                            return e.inferred = result;
                        }
                        throw SourceError(
                            overload_message(source_name, x->arguments, named_candidates), e.line,
                            e.column);
                    }
                }
                if (auto split = source_name.rfind("::"); split != std::string::npos) {
                    auto owner_name = lower_namespace_name(source_name.substr(0, split)),
                         method_name = source_name.substr(split + 2);
                    if (auto owner = spaces.find(owner_name); owner != spaces.end()) {
                        if (x->qualifier == "class" && owner->second->enumeration)
                            throw SourceError("class$ requires a class: " +
                                              source_name.substr(0, split));
                        FunctionAst *selected{};
                        FunctionAst *generic_selected{};
                        std::optional<GenericBindings> generic_binding;
                        bool needs_object{};
                        std::vector<FunctionAst *> registered;
                        for (auto &method : owner->second->methods) {
                            if (method.name == method_name &&
                                std::any_of(method.annotations.begin(), method.annotations.end(),
                                            [](const Annotation &a) {
                                                return a.name == "withobj";
                                            }))
                                needs_object = true;
                            const auto scoped = method.visibility == Visibility::static_access ||
                                                owner->second->non_type;
                            if (method.name != method_name || !scoped)
                                continue;
                            if (method.visibility != Visibility::private_access ||
                                has_private_access(*owner->second, f))
                                registered.push_back(&method);
                            GenericBindings binding;
                            if (!match_arguments(method, x->arguments, binding))
                                continue;
                            if (method.generic_template) {
                                if (generic_selected)
                                    throw SourceError("ambiguous generic method call: " +
                                                      source_name);
                                generic_selected = &method;
                                generic_binding = std::move(binding);
                            } else {
                                if (selected)
                                    throw SourceError("ambiguous method call: " + source_name);
                                selected = &method;
                            }
                        }
                        if (!selected && generic_selected && generic_binding)
                            selected = generic_selected;
                        if (!selected && needs_object)
                            throw SourceError("@withobj method requires an object: " + source_name);
                        if (!selected)
                            throw SourceError(overload_message(source_name, x->arguments,
                                                               registered, "no matching method: "));
                        if (selected->visibility == Visibility::private_access &&
                            !has_private_access(*owner->second, f))
                            throw SourceError("private method access: " + source_name);
                        if (selected->generic_template) {
                            auto [symbol, result] = instantiate(*selected, *generic_binding);
                            x->resolved_symbol = std::move(symbol);
                            return e.inferred = result;
                        }
                        x->resolved_symbol = ast_function_symbol(*selected);
                        return e.inferred = selected->result;
                    }
                }
                if (auto owner = spaces.find(f.owner); owner != spaces.end())
                    for (const auto &method : owner->second->methods)
                        if (method.name == source_name &&
                            std::any_of(method.annotations.begin(), method.annotations.end(),
                                        [](const Annotation &a) {
                                            return a.name == "withobj";
                                        }))
                            throw SourceError("@withobj method requires an object: " + source_name);
                throw SourceError("undefined function: " + source_name);
            }
            if (auto *x = dynamic_cast<MethodCallExpr *>(&e)) {
                if (!x->resolved_symbol.empty())
                    return e.inferred;
                if (auto *name = dynamic_cast<NameExpr *>(x->receiver.get());
                    name && name->name == "self" && !env.contains("self"))
                    throw SourceError(f.name == "null"
                                          ? "null operator cannot access self or instance members"
                                          : "member$ requires an instance space method");
                Type owner;
                bool space_access = false;
                if (auto *name = dynamic_cast<NameExpr *>(x->receiver.get());
                    name && (name->name == "str" || name->name == "string")) {
                    owner = Type::string;
                    space_access = true;
                    x->receiver->inferred = owner;
                } else if (auto *space_name = dynamic_cast<NameExpr *>(x->receiver.get());
                           space_name && spaces.contains(lower_namespace_name(space_name->name))) {
                    space_name->name = lower_namespace_name(space_name->name);
                    owner = Type::custom(space_name->name);
                    space_access = true;
                    x->receiver->inferred = owner;
                } else
                    owner = checked_read(x->receiver);
                if (owner == Type::string && x->name == "init" && !space_access) {
                    if (x->scope_access || x->arguments.size() != 1)
                        throw SourceError("str.init requires one value", e.line, e.column);
                    auto input = expr(*x->arguments.front());
                    if (input != Type::integer && input != Type::string)
                        throw SourceError("str.init requires str or int", e.line, e.column);
                    if (f.const_function)
                        throw SourceError("const function cannot modify str storage", e.line,
                                          e.column);
                    (void)update_target(*x->receiver);
                    x->resolved_symbol = input == Type::integer ? "$str.init_int" : "$str.init";
                    return e.inferred = Type::integer;
                }
                if (owner == Type::string) {
                    const bool static_method = x->name == "paste" || x->name == "int_str";
                    if (space_access != x->scope_access || static_method != space_access)
                        throw SourceError("str method requires the correct instance or type access",
                                          e.line, e.column);
                    const auto found = visible_functions.find("$str_" + x->name);
                    if (found == visible_functions.end())
                        throw SourceError("unknown str member: " + x->name, e.line, e.column);
                    auto *method = found->second.front();
                    const auto offset = static_method ? 0u : 1u;
                    if (x->arguments.size() + offset != method->parameters.size())
                        throw SourceError("str method argument count mismatch: " + x->name, e.line,
                                          e.column);
                    for (std::size_t n = 0; n < x->arguments.size(); ++n)
                        if (expr(*x->arguments[n]) != method->parameters[n + offset].type)
                            throw SourceError("str method argument type mismatch: " + x->name,
                                              e.line, e.column);
                    x->static_call = static_method;
                    x->resolved_symbol = ast_function_symbol(*method);
                    return e.inferred = method->result;
                }
                if (owner.is_handle() && !x->scope_access) {
                    auto *name = dynamic_cast<NameExpr *>(x->receiver.get());
                    if (!name || !handle_operators.contains(name->name))
                        throw SourceError(x->name + " is restricted to the handle operator");
                    if (x->name == "agree")
                        throw SourceError(
                            "handle.agree was removed; use @agree(function) before the handle declaration",
                            e.line, e.column);
                    if (x->name == "free") {
                        if (!x->arguments.empty())
                            throw SourceError("handle.free takes no arguments");
                        x->resolved_symbol = "$handle.free";
                        return e.inferred = Type::void_type;
                    }
                    if (x->name == "point") {
                        if (x->arguments.size() != 1)
                            throw SourceError("handle.point requires one object");
                        if (expr(*x->arguments.front()) != owner.element_type())
                            throw SourceError("handle.point target type mismatch");
                        x->resolved_symbol = "$handle.point";
                        return e.inferred = Type::void_type;
                    }
                    throw SourceError("unknown handle member: " + x->name);
                }
                if (owner.is_fhandle()) {
                    if (x->name != "call" || x->scope_access)
                        throw SourceError("fhandle only supports .call()");
                    if (x->arguments.size() + 1 != owner.signature.size())
                        throw SourceError("fhandle.call argument count mismatch");
                    for (std::size_t n = 0; n < x->arguments.size(); ++n) {
                        const auto &expected = owner.signature[n + 1];
                        if (auto *address = dynamic_cast<NameExpr *>(x->arguments[n].get());
                            address && address->function_address)
                            resolve_address(*address, &expected);
                        else if (auto *null_value = dynamic_cast<NullExpr *>(x->arguments[n].get()))
                            resolve_null(*null_value, expected);
                        else if (!accepts_type(expected, expr(*x->arguments[n])))
                            throw SourceError("fhandle.call argument type mismatch at parameter " +
                                              std::to_string(n + 1) + ": expected " +
                                              expected.display());
                    }
                    x->resolved_symbol = "$fhandle.call";
                    return e.inferred = owner.signature.front();
                }
                if (owner.is_array() && x->name == "size" && x->arguments.empty() &&
                    !x->scope_access) {
                    x->resolved_symbol = "$array.size";
                    return e.inferred = Type::integer;
                }
                const auto mutable_list = [&]() {
                    if (auto *name = nullable_name(x->receiver.get());
                        name &&
                        (name->global || (env.contains(name->name) && env.at(name->name).second)))
                        throw SourceError("cannot mutate const List: " + name->name);
                };
                if (owner.is_list() && !x->scope_access && x->name == "new" &&
                    x->arguments.size() == 1) {
                    mutable_list();
                    auto actual = expr(*x->arguments.front()), element = owner.element_type();
                    if (actual == owner) {
                        x->resolved_symbol = "$list.extend";
                        return e.inferred = Type::integer;
                    }
                    if (actual != element) {
                        if (element == Type::byte)
                            if (auto *literal =
                                    dynamic_cast<LiteralExpr *>(x->arguments.front().get()))
                                if (auto *value = std::get_if<std::int64_t>(&literal->value);
                                    value && *value >= 0 && *value <= 255) {
                                    literal->inferred = Type::byte;
                                    actual = Type::byte;
                                }
                    }
                    if (!accepts_type(element, actual))
                        throw SourceError("List.new element type mismatch");
                    x->resolved_symbol = "$list.new";
                    return e.inferred = Type::integer;
                }
                if (owner.is_list() && !x->scope_access && x->name == "delete" &&
                    x->arguments.size() == 1) {
                    mutable_list();
                    if (expr(*x->arguments.front()) != Type::integer)
                        throw SourceError("List.delete index must be int");
                    x->resolved_symbol = "$list.delete";
                    return e.inferred = Type::integer;
                }
                if (space_access != x->scope_access)
                    throw SourceError(space_access ? "space access requires '::'"
                                                   : "instance access requires '.'");
                if (!owner.is_custom())
                    throw SourceError("method call requires a space object");
                auto space_it = spaces.find(owner.name);
                if (space_it == spaces.end())
                    throw SourceError("unknown space type: " + owner.name);
                FunctionAst *selected{};
                FunctionAst *generic_selected{};
                std::optional<GenericBindings> generic_binding;
                SpaceAst *selected_owner{}, *generic_owner{};
                std::vector<FunctionAst *> registered;
                auto consider = [&](SpaceAst &candidate, bool inherited) {
                    for (auto &method : candidate.methods) {
                        if (inherited && (method.name == "init" ||
                                          method.visibility != Visibility::override_access))
                            continue;
                        const auto scoped_method = method.visibility == Visibility::static_access ||
                                                   candidate.non_type || method.name == "null";
                        if (method.name != x->name || (space_access != scoped_method))
                            continue;
                        if (method.visibility != Visibility::private_access ||
                            has_private_access(candidate, f))
                            registered.push_back(&method);
                        GenericBindings binding;
                        if (!match_arguments(method, x->arguments, binding))
                            continue;
                        if (method.generic_template) {
                            if (generic_selected)
                                throw SourceError("ambiguous generic method call: " + owner.name +
                                                  "." + x->name);
                            generic_selected = &method;
                            generic_binding = std::move(binding);
                            generic_owner = &candidate;
                        } else {
                            if (selected)
                                throw SourceError("ambiguous method call: " + owner.name + "." +
                                                  x->name);
                            selected = &method;
                            selected_owner = &candidate;
                        }
                    }
                };
                consider(*space_it->second, false);
                for (auto *base = space_it->second->base_name.empty()
                                      ? nullptr
                                      : spaces.at(space_it->second->base_name);
                     base; base = base->base_name.empty() ? nullptr : spaces.at(base->base_name))
                    consider(*base, true);
                if (!selected && generic_selected && generic_binding) {
                    selected = generic_selected;
                    selected_owner = generic_owner;
                }
                if (!selected)
                    throw SourceError(overload_message(owner.name + "." + x->name, x->arguments,
                                                       registered, "no matching method: "));
                if (x->implicit_receiver &&
                    std::any_of(selected->annotations.begin(), selected->annotations.end(),
                                [](const Annotation &a) {
                                    return a.name == "withobj";
                                }))
                    throw SourceError("@withobj method requires an object: " + owner.name + "." +
                                      x->name);
                if (selected->visibility == Visibility::private_access &&
                    !has_private_access(*selected_owner, f))
                    throw SourceError("private method access: " + owner.name + "." + x->name);
                const auto selected_scoped = selected->visibility == Visibility::static_access ||
                                             selected_owner->non_type || selected->name == "null";
                if (space_access && !selected_scoped)
                    throw SourceError("instance method requires an object: " + owner.name + "." +
                                      x->name);
                if (!space_access && selected_scoped)
                    throw SourceError("static or non-type method requires space access: " +
                                      owner.name + "." + x->name);
                resolve_null_arguments(*selected, x->arguments,
                                       selected->generic_template
                                           ? generic_binding
                                           : std::optional<GenericBindings>{});
                x->static_call = space_access;
                if (selected->generic_template) {
                    auto [symbol, result] = instantiate(*selected, *generic_binding);
                    x->resolved_symbol = std::move(symbol);
                    return e.inferred = result;
                }
                x->resolved_symbol = ast_function_symbol(*selected);
                return e.inferred = selected->result;
            }
            if (auto *cast_17 = dynamic_cast<ArrayLiteralExpr *>(&e)) {
                if (cast_17->values.empty())
                    throw SourceError("cannot infer empty array type");
                auto element = expr(*cast_17->values.front());
                if (element == Type::void_type)
                    throw SourceError("array element cannot have void type");
                for (std::size_t n = 1; n < cast_17->values.size(); ++n) {
                    auto value_type = expr(*cast_17->values[n]);
                    if (value_type == Type::void_type)
                        throw SourceError("array element cannot have void type");
                    if (value_type != element)
                        throw SourceError("array elements must have one type");
                }
                return e.inferred =
                           Type::array(element, static_cast<std::uint32_t>(cast_17->values.size()));
            }
            if (auto *slice = dynamic_cast<SliceExpr *>(&e)) {
                const auto source = checked_read(slice->value);
                if (!source.is_array())
                    throw SourceError("slice requires a List or array", e.line, e.column);
                if (expr(*slice->lower) != Type::integer || expr(*slice->upper) != Type::integer)
                    throw SourceError("slice bounds must be int", e.line, e.column);
                return e.inferred = Type::list(source.element_type());
            }
            if (auto *x = dynamic_cast<IndexExpr *>(&e)) {
                auto container = checked_read(x->value), index_type = checked_read(x->index);
                FunctionAst *selected{};
                SpaceAst *selected_owner{};
                std::optional<GenericBindings> selected_binding;
                auto select = [&](FunctionAst &candidate, SpaceAst *owner,
                                  const std::array<Type, 2> &actual) {
                    GenericBindings binding;
                    binding.parameters.resize(candidate.parameters.size());
                    bool matches = true;
                    if (owner) {
                        if (!candidate.self_parameter_index ||
                            *candidate.self_parameter_index != 0 ||
                            candidate.parameters.size() != 1)
                            return;
                        matches = candidate.generic_template
                                      ? bind_generic(candidate.parameters[0].type, actual[1],
                                                     binding.parameters[0])
                                      : candidate.parameters[0].type == actual[1];
                        if (binding.parameters[0])
                            binding.primary = binding.parameters[0];
                    } else {
                        if (candidate.self_parameter_index || candidate.parameters.size() != 2)
                            return;
                        for (std::size_t n = 0; n < 2 && matches; ++n) {
                            if (candidate.generic_template &&
                                contains_generic(candidate.parameters[n].type)) {
                                matches = bind_generic(candidate.parameters[n].type, actual[n],
                                                       binding.parameters[n]);
                                if (binding.parameters[n] && !binding.primary)
                                    binding.primary = binding.parameters[n];
                            } else
                                matches = candidate.parameters[n].type == actual[n];
                        }
                    }
                    if (!matches || (candidate.generic_template && !binding.primary))
                        return;
                    if (selected)
                        throw SourceError("ambiguous index operator overload", x->line, x->column);
                    selected = &candidate;
                    selected_owner = owner;
                    if (candidate.generic_template)
                        selected_binding = std::move(binding);
                };
                const std::array<Type, 2> actual{container, index_type};
                if (container.is_custom() && spaces.contains(container.name) &&
                    !spaces.at(container.name)->enumeration) {
                    auto *current = spaces.at(container.name);
                    for (auto *owner = current; owner;
                         owner = owner->base_name.empty() ? nullptr : spaces.at(owner->base_name))
                        for (auto &method : owner->methods)
                            if (method.name == "[]" &&
                                (owner == current ||
                                 method.visibility == Visibility::override_access))
                                select(method, owner, actual);
                }
                for (auto &candidate : module.functions)
                    if (binary_operator_spelling(candidate.name) == "[]")
                        select(candidate, nullptr, actual);
                if (selected) {
                    if (selected_owner && selected->visibility == Visibility::private_access &&
                        !has_private_access(*selected_owner, f))
                        throw SourceError("private index operator access: " + selected_owner->name +
                                              ".[]",
                                          x->line, x->column);
                    x->overloaded = true;
                    if (selected->generic_template) {
                        auto specialization = instantiate(*selected, *selected_binding);
                        x->resolved_symbol = std::move(specialization.first);
                        return e.inferred = specialization.second;
                    }
                    x->resolved_symbol = ast_function_symbol(*selected);
                    return e.inferred = selected->result;
                }
                const bool standard_string = container == Type::custom("string");
                if (!container.is_array() && !standard_string)
                    throw SourceError(
                        "indexing requires an array, List, string, or matching [] overload");
                if (index_type != Type::integer)
                    throw SourceError("index must be int");
                if (auto *name = dynamic_cast<NameExpr *>(x->value.get());
                    name && array_initialized.contains(name->name)) {
                    const auto &state = array_initialized.at(name->name);
                    if (auto *literal = dynamic_cast<LiteralExpr *>(x->index.get());
                        literal && std::holds_alternative<std::int64_t>(literal->value)) {
                        auto index = std::get<std::int64_t>(literal->value);
                        if (index >= 0 && static_cast<std::size_t>(index) < state.size() &&
                            !state[static_cast<std::size_t>(index)])
                            throw SourceError("use of uninitialized array element: " + name->name +
                                              "[" + std::to_string(index) + "]");
                    } else if (!std::all_of(state.begin(), state.end(), [](bool value) {
                                   return value;
                               }))
                        throw SourceError("array may contain uninitialized elements: " +
                                          name->name);
                }
                return e.inferred =
                           standard_string ? Type::custom("string") : container.element_type();
            }
            if (auto *cast_19 = dynamic_cast<SizeExpr *>(&e)) {
                if (!checked_read(cast_19->value).is_array())
                    throw SourceError("size() requires an array");
                return e.inferred = Type::integer;
            }
            if (auto *x = dynamic_cast<MemberExpr *>(&e)) {
                if (auto *name = dynamic_cast<NameExpr *>(x->value.get());
                    name && name->name == "Error" && name->qualifier.empty() &&
                    x->name == "message" && !x->scope_access && x->qualifier.empty()) {
                    if (catch_depth == 0) {
                        throw SourceError("Error.message is only available inside catch");
                    }
                    x->caught_message = true;
                    return e.inferred = Type::string;
                }
                if (auto *name = dynamic_cast<NameExpr *>(x->value.get());
                    name && name->name == "self" && !env.contains("self"))
                    throw SourceError(f.name == "null"
                                          ? "null operator cannot access self or instance members"
                                          : "member$ requires an instance space method");
                Type owner;
                bool space_access = false;
                if (auto *name = dynamic_cast<NameExpr *>(x->value.get());
                    name && spaces.contains(lower_namespace_name(name->name))) {
                    name->name = lower_namespace_name(name->name);
                    owner = Type::custom(name->name);
                    space_access = true;
                    x->value->inferred = owner;
                } else
                    owner = expr(*x->value);
                if (owner.is_nullable()) {
                    if (!x->scope_access && (x->name == "value" || x->name == "has_value")) {
                        x->member_index = x->name == "value" ? 1u : 0u;
                        return e.inferred =
                                   x->name == "value" ? owner.element_type() : Type::boolean;
                    }
                    owner = checked_read(x->value);
                }
                if (owner.is_container()) {
                    if (x->scope_access)
                        throw SourceError("container.type requires instance access");
                    if (x->name != "type")
                        throw SourceError("unknown container member: " + x->name);
                    if (!x->qualifier.empty())
                        throw SourceError("caller qualifier cannot select container.type");
                    x->container_type = true;
                    return e.inferred = Type::string;
                }
                if (space_access != x->scope_access)
                    throw SourceError(space_access ? "space access requires '::'"
                                                   : "instance access requires '.'");
                if (!owner.is_custom())
                    throw SourceError("member access requires a space object");
                auto space_it = spaces.find(owner.name);
                if (space_it == spaces.end())
                    throw SourceError("unknown space type: " + owner.name);
                if (x->qualifier == "type")
                    throw SourceError("type$ cannot select a member: " + owner.name);
                if (x->qualifier == "class" && space_it->second->enumeration)
                    throw SourceError("class$ requires a class: " + owner.name);
                if (x->qualifier == "enum" && !space_it->second->enumeration)
                    throw SourceError("enum$ requires an enum: " + owner.name);
                if (!x->qualifier.empty() && x->qualifier != "class" && x->qualifier != "enum")
                    throw SourceError("unknown type qualifier: " + x->qualifier);
                auto found = visible_member(*space_it->second, x->name);
                if (!found)
                    throw SourceError("unknown member: " + owner.name + "." + x->name);
                auto declaring = found->first;
                auto member = found->second;
                if (member->visibility == Visibility::private_access &&
                    !has_private_access(*declaring, f))
                    throw SourceError("private member access: " + owner.name + "." + x->name);
                if (space_access && member->visibility != Visibility::static_access)
                    throw SourceError("instance member requires an object: " + owner.name + "." +
                                      x->name);
                if (!space_access && member->visibility == Visibility::static_access)
                    throw SourceError("static member requires space access: " + owner.name + "." +
                                      x->name);
                x->static_member = space_access;
                if (space_access)
                    x->member_index = static_slots.at(declaring->name + "." + x->name);
                else {
                    auto layout = physical_members(*space_it->second);
                    auto position =
                        std::find_if(layout.begin(), layout.end(), [&](const auto &entry) {
                            return entry.second == member;
                        });
                    x->member_index =
                        static_cast<std::uint32_t>(std::distance(layout.begin(), position));
                }
                return e.inferred = member->type;
            }
            auto *cast_20 = dynamic_cast<BinaryExpr *>(&e);
            if (cast_20->cast_target && cast_20->cast_target->is_fhandle())
                if (auto *address = dynamic_cast<NameExpr *>(cast_20->left.get());
                    address && address->function_address)
                    resolve_address(*address, &*cast_20->cast_target);
            if (cast_20->cast_target)
                if (auto *null_value = dynamic_cast<NullExpr *>(cast_20->left.get());
                    null_value && !null_value->explicit_type)
                    null_value->explicit_type = cast_20->cast_target;
            auto *left_literal = dynamic_cast<LiteralExpr *>(cast_20->left.get());
            const bool defer_wide = left_literal && !left_literal->wide_integer_spelling.empty();
            auto l = defer_wide ? Type::integer : expr(*cast_20->left);
            auto r = unsigned_literal(l, *cast_20->right) ? l : expr(*cast_20->right);
            if (unsigned_literal(r, *cast_20->left))
                l = r;
            else if (defer_wide)
                check_signed_literal(*left_literal);
            const bool equality = cast_20->op == "==" || cast_20->op == "!=";
            const bool left_none = dynamic_cast<NoneExpr *>(cast_20->left.get()) != nullptr;
            const bool right_none = dynamic_cast<NoneExpr *>(cast_20->right.get()) != nullptr;
            if (left_none || right_none) {
                if (!equality || (left_none && !r.is_nullable()) ||
                    (right_none && !l.is_nullable()))
                    throw SourceError("None requires a nullable contextual type", e.line, e.column);
                cast_20->none_test = true;
                return e.inferred = Type::boolean;
            }
            if (equality && (l.is_nullable() || r.is_nullable())) {
                const auto left_type = l.is_nullable() ? l.element_type() : l;
                const auto right_type = r.is_nullable() ? r.element_type() : r;
                if (left_type != right_type)
                    throw SourceError("nullable equality requires matching value types", e.line,
                                      e.column);
                cast_20->nullable_equality = true;
            }
            if (!l.is_unsigned_numeric())
                l = checked_read(cast_20->left);
            if (!r.is_unsigned_numeric())
                r = checked_read(cast_20->right);
            if (equality && l.is_list() && l == r) {
                const auto name = cast_20->op == "==" ? "$list_equal" : "$list_not_equal";
                const auto symbol = function_symbol(name, {l, l}, Type::boolean);
                auto exists = [&](const auto &functions) {
                    return std::any_of(functions.begin(), functions.end(),
                                       [&](const FunctionAst &function) {
                                           return ast_function_symbol(function) == symbol;
                                       });
                };
                if (!exists(module.functions) && !exists(generated)) {
                    const std::string mismatch = cast_20->op == "==" ? "false" : "true";
                    const std::string same = cast_20->op == "==" ? "true" : "false";
                    auto helper =
                        Parser(
                            Lexer(
                                "func __axiom_list_compare"
                                ":bool(left:int,right:int){if left.size()!=right.size();{return " +
                                mismatch +
                                ";}value i:int=0;while i<left.size();{if not (left[i]==right[i]);{return " +
                                mismatch + ";}i++;}return " + same + ";}")
                                .scan())
                            .parse();
                    auto function = std::move(helper.functions.front());
                    function.name = name;
                    function.parameters[0].type = l;
                    function.parameters[1].type = l;
                    function.visibility = Visibility::private_access;
                    generated.push_back(std::move(function));
                }
                cast_20->overloaded = true;
                cast_20->resolved_symbol = symbol;
                return e.inferred = Type::boolean;
            }
            auto binary_error = [&](std::string message) -> Type {
                std::string context = f.owner.empty() ? f.name : f.owner + "." + f.name;
                if (f.generic_binding) {
                    context += "<";
                    if (f.parameters.empty())
                        context += f.generic_binding->display();
                    else
                        for (std::size_t index = 0; index < f.parameters.size(); ++index) {
                            if (index)
                                context += ",";
                            context += f.parameters[index].type.display();
                        }
                    context += ">";
                }
                throw SourceError(
                    "in function " + context + ", " +
                        std::string(is_unary_expression(cast_20->op) ? "unary" : "binary") +
                        " instruction '" + unary_spelling(cast_20->op) + "': " + std::move(message),
                    cast_20->line, cast_20->column);
            };
            if (cast_20->op == "//") {
                if (l == Type::unsigned_integer && r == Type::unsigned_integer)
                    return e.inferred = Type::unsigned_integer;
                if (l != Type::integer || r != Type::integer) {
                    return binary_error("floor division requires int operands");
                }
                return e.inferred = Type::integer;
            }
            if (l == Type::void_type || r == Type::void_type)
                return binary_error("void expression cannot be used as an operand");
            if (is_unary_expression(cast_20->op)) {
                const auto spelling = unary_spelling(cast_20->op);
                if (cast_20->cast_target) {
                    if (!known_type(*cast_20->cast_target) ||
                        *cast_20->cast_target == Type::void_type)
                        return binary_error("invalid conversion target: " +
                                            cast_20->cast_target->display());
                    if (l == *cast_20->cast_target)
                        return e.inferred = l;
                }
                struct Match {
                    FunctionAst *function;
                    SpaceAst *owner;
                    Type binding;
                };
                std::vector<Match> exact, generic;
                auto consider = [&](FunctionAst &candidate, SpaceAst *owner) {
                    std::optional<Type> binding;
                    if (owner) {
                        if (!candidate.self_parameter_index || !candidate.parameters.empty())
                            return;
                        if (candidate.generic_template)
                            binding = l;
                    } else {
                        if (candidate.parameters.size() != 1 || candidate.self_parameter_index)
                            return;
                        if (candidate.generic_template) {
                            if (!bind_generic(candidate.parameters[0].type, l, binding))
                                return;
                            if (!binding)
                                binding = l;
                        } else if (candidate.parameters[0].type != l)
                            return;
                    }
                    if (cast_20->cast_target &&
                        (candidate.generic_template
                             ? substitute_generic(candidate.result, binding.value_or(l),
                                                  candidate.model_parameter)
                             : candidate.result) != *cast_20->cast_target)
                        return;
                    (candidate.generic_template ? generic : exact)
                        .push_back({&candidate, owner, binding.value_or(l)});
                };
                if (l.is_custom() && spaces.contains(l.name) && !spaces.at(l.name)->enumeration) {
                    for (auto *owner = spaces.at(l.name); owner;
                         owner = owner->base_name.empty() ? nullptr : spaces.at(owner->base_name))
                        for (auto &method : owner->methods)
                            if (method.name == spelling &&
                                (owner->name == l.name ||
                                 method.visibility == Visibility::override_access))
                                consider(method, owner);
                }
                for (auto &candidate : module.functions)
                    if (function_visible(candidate) &&
                        binary_operator_spelling(candidate.name) == spelling)
                        consider(candidate, nullptr);
                auto &matches = exact.empty() ? generic : exact;
                if (matches.size() > 1)
                    return binary_error("ambiguous " + spelling + " operator overload");
                if (!matches.empty()) {
                    auto selected = matches.front();
                    if (selected.owner &&
                        selected.function->visibility == Visibility::private_access &&
                        !has_private_access(*selected.owner, f))
                        return binary_error("private operator access: " + selected.owner->name +
                                            "." + spelling);
                    cast_20->overloaded = true;
                    if (selected.function->generic_template) {
                        auto specialization = instantiate(*selected.function, selected.binding);
                        cast_20->resolved_symbol = std::move(specialization.first);
                        return e.inferred = specialization.second;
                    }
                    cast_20->resolved_symbol = ast_function_symbol(*selected.function);
                    return e.inferred = selected.function->result;
                }
                if (cast_20->cast_target)
                    return binary_error("no matching conversion from " + l.display() + " to " +
                                        cast_20->cast_target->display());
                if (cast_20->op == "u+" || cast_20->op == "u-") {
                    if (l.is_unsigned_numeric()) {
                        if (cast_20->op == "u-")
                            return binary_error("unsigned values cannot be negated");
                        return e.inferred = l;
                    }
                    if (l != Type::integer && l != Type::floating && l != Type::byte)
                        return binary_error(
                            "sign operand must be int, float or byte or have a matching overload");
                    return e.inferred = l == Type::byte && cast_20->op == "u-" ? Type::integer : l;
                }
                if (cast_20->op == "!") {
                    if (l != Type::integer && l != Type::byte)
                        return binary_error(
                            "! operand must be int or byte or have a matching overload");
                    return e.inferred = l;
                }
                if (l != Type::boolean)
                    return binary_error("not operand must be bool or have a matching overload");
                return e.inferred = Type::boolean;
            }
            FunctionAst *selected{};
            FunctionAst *generic_selected{};
            SpaceAst *selected_owner{}, *generic_owner{};
            std::optional<Type> generic_binding;
            std::optional<GenericBindings> free_generic_binding;
            bool selected_right{}, generic_right{}, selected_free{}, generic_ambiguous{};
            auto consider_operator = [&](const Type &receiver, const Type &other,
                                         bool receiver_right) {
                if (!receiver.is_custom() || !spaces.contains(receiver.name) ||
                    spaces.at(receiver.name)->enumeration)
                    return;
                auto consider_space = [&](SpaceAst &candidate, bool inherited) {
                    for (auto &method : candidate.methods) {
                        if (method.name != cast_20->op || !method.self_parameter_index ||
                            *method.self_parameter_index != (receiver_right ? 1u : 0u) ||
                            method.parameters.size() != 1)
                            continue;
                        if (inherited && method.visibility != Visibility::override_access)
                            continue;
                        if (method.generic_template) {
                            std::optional<Type> binding;
                            if (bind_generic(method.parameters.front().type, other, binding) &&
                                binding) {
                                if (generic_selected)
                                    generic_ambiguous = true;
                                else {
                                    generic_selected = &method;
                                    generic_owner = &candidate;
                                    generic_binding = binding;
                                    generic_right = receiver_right;
                                }
                            }
                        } else if (method.parameters.front().type == other) {
                            if (selected)
                                binary_error("ambiguous operator overload");
                            selected = &method;
                            selected_owner = &candidate;
                            selected_right = receiver_right;
                        }
                    }
                };
                auto *current = spaces.at(receiver.name);
                consider_space(*current, false);
                for (auto *base = current->base_name.empty() ? nullptr
                                                             : spaces.at(current->base_name);
                     base; base = base->base_name.empty() ? nullptr : spaces.at(base->base_name))
                    consider_space(*base, true);
            };
            consider_operator(l, r, false);
            consider_operator(r, l, true);
            FunctionAst *free_selected{};
            FunctionAst *free_generic{};
            std::optional<GenericBindings> candidate_free_binding;
            bool free_generic_ambiguous{};
            for (auto &candidate : module.functions) {
                if (!function_visible(candidate) ||
                    binary_operator_spelling(candidate.name) != cast_20->op ||
                    candidate.self_parameter_index || candidate.parameters.size() != 2)
                    continue;
                const std::array<Type, 2> actual{l, r};
                if (candidate.generic_template) {
                    GenericBindings binding;
                    binding.parameters.resize(2);
                    bool matches = true;
                    for (std::size_t index = 0; index < 2 && matches; ++index) {
                        if (contains_generic(candidate.parameters[index].type)) {
                            matches = bind_generic(candidate.parameters[index].type, actual[index],
                                                   binding.parameters[index]);
                            if (binding.parameters[index] && !binding.primary)
                                binding.primary = binding.parameters[index];
                        } else
                            matches = candidate.parameters[index].type == actual[index];
                    }
                    if (matches && binding.primary) {
                        if (free_generic)
                            free_generic_ambiguous = true;
                        else {
                            free_generic = &candidate;
                            candidate_free_binding = std::move(binding);
                        }
                    }
                } else if (candidate.parameters[0].type == l && candidate.parameters[1].type == r) {
                    if (free_selected)
                        binary_error("ambiguous operator overload");
                    free_selected = &candidate;
                }
            }
            if (selected && free_selected)
                return binary_error(
                    "ambiguous operator overload between a member and a free function");
            if (!selected && free_selected) {
                selected = free_selected;
                selected_free = true;
                selected_right = false;
            }
            if (!selected) {
                if (generic_ambiguous || free_generic_ambiguous)
                    return binary_error("ambiguous generic operator overload");
                if (generic_selected && free_generic)
                    return binary_error(
                        "ambiguous generic operator overload between a member and a free function");
                if (generic_selected && generic_binding) {
                    selected = generic_selected;
                    selected_owner = generic_owner;
                    selected_right = generic_right;
                } else if (free_generic && candidate_free_binding) {
                    selected = free_generic;
                    selected_free = true;
                    selected_right = false;
                    free_generic_binding = std::move(candidate_free_binding);
                }
            }
            if (selected) {
                if (selected_owner && selected->visibility == Visibility::private_access &&
                    !has_private_access(*selected_owner, f))
                    return binary_error("private operator access: " + selected_owner->name + "." +
                                        cast_20->op);
                cast_20->overloaded = true;
                cast_20->receiver_right = selected_right;
                if (selected->generic_template) {
                    auto specialization = selected_free
                                              ? instantiate(*selected, *free_generic_binding)
                                              : instantiate(*selected, *generic_binding);
                    cast_20->resolved_symbol = std::move(specialization.first);
                    return e.inferred = specialization.second;
                }
                cast_20->resolved_symbol = ast_function_symbol(*selected);
                return e.inferred = selected->result;
            }
            if (l.is_unsigned_numeric() || r.is_unsigned_numeric()) {
                const auto &op = cast_20->op;
                if (equality)
                    return e.inferred = Type::boolean;
                if (l != r)
                    return binary_error("unsigned arithmetic requires matching operand types");
                if (op == "<" || op == ">" || op == "<=" || op == ">=" || op == "=<" || op == "=>")
                    return e.inferred = Type::boolean;
                if (op == "/")
                    return e.inferred = Type::unsigned_floating;
                if (op == "+" || op == "-" || op == "*" ||
                    (l == Type::unsigned_integer && (op == "%" || detail::is_bitwise(op))))
                    return e.inferred = l;
                return binary_error("operation is unavailable for unsigned operands");
            }
            if (cast_20->op == "and" || cast_20->op == "or") {
                if (l != Type::boolean || r != Type::boolean)
                    return binary_error(
                        "logical operands must be bool or have a matching overload");
                return e.inferred = Type::boolean;
            }
            if (is_shift(cast_20->op)) {
                if (r != Type::integer && r != Type::byte)
                    return binary_error("shift count must be int or byte");
                if (l != Type::integer && l != Type::byte && l != Type::floating &&
                    l != Type::boolean && l != Type::string)
                    return binary_error("shift operand must be int, byte, float, bool or str");
                std::optional<std::int64_t> count;
                try {
                    compile_time.additional_functions(generated);
                    auto value = compile_time.evaluate(*cast_20->right, shift_constants);
                    if (const auto *integer = std::get_if<std::int64_t>(&value))
                        count = *integer;
                } catch (const SourceError &) {
                }
                if (count) {
                    if (*count < 0)
                        return binary_error("shift count cannot be negative");
                    std::int64_t width = l == Type::boolean || l == Type::byte ? 8 : 64;
                    if (l == Type::string) {
                        width = std::numeric_limits<std::int64_t>::max();
                        try {
                            const auto value =
                                compile_time.evaluate(*cast_20->left, shift_constants);
                            if (const auto *text = std::get_if<std::string>(&value))
                                width = static_cast<std::int64_t>(
                                    std::max<std::size_t>(512, text->size()) * 8);
                        } catch (const SourceError &) {
                        }
                    }
                    if (*count > width) {
                        auto context = f.owner.empty() ? f.name : f.owner + "." + f.name;
                        if (f.generic_binding)
                            context += "<" + f.generic_binding->display() + ">";
                        SourceWarning warning{
                            "shift count " + std::to_string(*count) + " exceeds " +
                                std::to_string(width) + "-bit width of " + l.display() +
                                "; all bits will be discarded (in function " + context + ")",
                            f.source_path, cast_20->line, cast_20->column};
                        if (std::none_of(module.warnings.begin(), module.warnings.end(),
                                         [&](const SourceWarning &old) {
                                             return old.message == warning.message &&
                                                    old.path == warning.path &&
                                                    old.line == warning.line &&
                                                    old.column == warning.column;
                                         }))
                            module.warnings.push_back(std::move(warning));
                    }
                }
                return e.inferred = l;
            }
            if (detail::is_bitwise(cast_20->op)) {
                const auto integral = [](const Type &type) {
                    return type == Type::integer || type == Type::byte;
                };
                if (!integral(l) || !integral(r))
                    return binary_error(
                        "bitwise operands must be int or byte, or have a matching overload");
                return e.inferred = l == Type::byte && r == Type::byte ? Type::byte : Type::integer;
            }
            const auto l_enum = l.is_custom() && spaces.at(l.name)->enumeration,
                       r_enum = r.is_custom() && spaces.at(r.name)->enumeration;
            if (l_enum || r_enum) {
                if (!l_enum || !r_enum || l != r)
                    return binary_error("enum operands must have the same type");
                if (cast_20->op == "==" || cast_20->op == "!=" || cast_20->op == "<" ||
                    cast_20->op == ">" || cast_20->op == "<=" || cast_20->op == ">=" ||
                    cast_20->op == "=<" || cast_20->op == "=>")
                    return e.inferred = Type::boolean;
                return binary_error("enum values only support comparison");
            }
            if (cast_20->op == "==" || cast_20->op == "!=" || cast_20->op == "<" ||
                cast_20->op == ">" || cast_20->op == "<=" || cast_20->op == ">=" ||
                cast_20->op == "=<" || cast_20->op == "=>")
                return e.inferred = Type::boolean;
            if (l == Type::string && r == Type::string && cast_20->op == "+")
                return e.inferred = Type::string;
            if ((l == Type::integer || l == Type::floating) &&
                (r == Type::integer || r == Type::floating))
                return e.inferred =
                           (l == Type::floating || r == Type::floating || cast_20->op == "/")
                               ? Type::floating
                               : Type::integer;
            return binary_error("invalid operand types: " + l.display() + " and " + r.display());
        };
        std::function<bool(const Type &, Expr &)> assignable = [&](const Type &target,
                                                                   Expr &source) {
            if (auto *address = dynamic_cast<NameExpr *>(&source);
                address && address->function_address) {
                const auto expected = target.is_nullable() ? target.element_type() : target;
                if (!expected.is_fhandle())
                    throw SourceError("function address requires fhandle type");
                resolve_address(*address, &expected);
                return true;
            }
            if (auto *null_value = dynamic_cast<NullExpr *>(&source)) {
                resolve_null(*null_value, target.is_nullable() ? target.element_type() : target);
                return true;
            }
            if (unsigned_literal(target.is_nullable() ? target.element_type() : target, source))
                return true;
            const auto actual = expr(source);
            if (actual == target)
                return true;
            if (target.is_nullable()) {
                if (dynamic_cast<NoneExpr *>(&source))
                    return true;
                return target.element_type() == Type::byte ? assignable(Type::byte, source)
                                                           : actual == target.element_type();
            }
            if (actual.is_nullable() || dynamic_cast<NoneExpr *>(&source))
                return false;
            if (target.is_container()) {
                if (actual == Type::void_type || actual.is_handle())
                    return false;
                if (actual.is_container()) {
                    if (target.allowed_types.empty())
                        return true;
                    if (actual.allowed_types.empty())
                        return false;
                    return std::all_of(actual.allowed_types.begin(), actual.allowed_types.end(),
                                       [&](const std::string &name) {
                                           return std::find(target.allowed_types.begin(),
                                                            target.allowed_types.end(),
                                                            name) != target.allowed_types.end();
                                       });
                }
                if (target.allowed_types.empty() ||
                    std::find(target.allowed_types.begin(), target.allowed_types.end(),
                              actual.display()) != target.allowed_types.end())
                    return true;
                if (actual == Type::integer &&
                    std::find(target.allowed_types.begin(), target.allowed_types.end(), "byte") !=
                        target.allowed_types.end())
                    if (auto *literal = dynamic_cast<LiteralExpr *>(&source))
                        if (auto *value = std::get_if<std::int64_t>(&literal->value);
                            value && *value >= 0 && *value <= 255) {
                            source.inferred = Type::byte;
                            return true;
                        }
                return false;
            }
            if (target == Type::byte) {
                if (auto *literal = dynamic_cast<LiteralExpr *>(&source)) {
                    if (auto *value = std::get_if<std::int64_t>(&literal->value)) {
                        if (*value >= 0 && *value <= 255) {
                            source.inferred = Type::byte;
                            return true;
                        }
                        throw SourceError("byte literal is out of range: " +
                                          std::to_string(*value));
                    }
                }
                return false;
            }
            if (target.is_array() && target.element_type() == Type::byte) {
                if (auto *array = dynamic_cast<ArrayLiteralExpr *>(&source)) {
                    if (target.length && *target.length != array->values.size())
                        return false;
                    for (auto &value : array->values)
                        if (!assignable(Type::byte, *value))
                            return false;
                    source.inferred =
                        Type::array(Type::byte, static_cast<std::uint32_t>(array->values.size()));
                    return true;
                }
            }
            return false;
        };
        std::function<NameExpr *(Expr *)> handle_root = [&](Expr *value) -> NameExpr * {
            if (auto *deref = dynamic_cast<DerefExpr *>(value))
                return dynamic_cast<NameExpr *>(deref->value.get());
            if (auto *member = dynamic_cast<MemberExpr *>(value))
                return handle_root(member->value.get());
            if (auto *index = dynamic_cast<IndexExpr *>(value))
                return handle_root(index->value.get());
            return nullptr;
        };
        update_target = [&](Expr &target) {
            if (auto *handle = handle_root(&target);
                handle && !handle_operators.contains(handle->name) &&
                !handle_write_functions.contains(agreement_key(f))) {
                throw SourceError("function is not allowed to write through handle: " + f.name);
            }
            if (auto *name = dynamic_cast<NameExpr *>(&target)) {
                const auto type = resolve_name(*name, true);
                if (name->global) {
                    throw SourceError("cannot assign global const: " + name->name);
                }
                if (env.at(name->name).second) {
                    throw SourceError("cannot assign const: " + name->name);
                }
                return type;
            }
            if (auto *member = dynamic_cast<MemberExpr *>(&target)) {
                const auto type = expr(target);
                if (member->caught_message) {
                    throw SourceError("Error.message is read-only inside catch");
                }
                if (member->container_type) {
                    throw SourceError("container.type is read-only");
                }
                if (member->value->inferred.is_nullable())
                    throw SourceError("nullable properties are read-only");
                auto found = visible_member(*spaces.at(member->value->inferred.name), member->name);
                if (found && found->second->constant) {
                    throw SourceError("cannot assign const member: " + member->name);
                }
                return type;
            }
            if (auto *index = dynamic_cast<IndexExpr *>(&target)) {
                const auto container = checked_read(index->value);
                if (!container.is_array()) {
                    throw SourceError("index update requires an array or List");
                }
                if (auto *name = dynamic_cast<NameExpr *>(index->value.get());
                    name &&
                    (name->global || (env.contains(name->name) && env.at(name->name).second))) {
                    throw SourceError("cannot modify const array: " + name->name);
                }
                return expr(target);
            }
            if (dynamic_cast<DerefExpr *>(&target)) {
                return expr(target);
            }
            throw SourceError("update requires an assignable target", target.line, target.column);
        };
        using CompileValue = std::variant<bytecode::Constant, Type>;
        std::function<CompileValue(Expr &)> compile_value = [&](Expr &value) -> CompileValue {
            if (auto *literal = dynamic_cast<LiteralExpr *>(&value))
                return literal->value;
            std::string alias_name;
            if (const auto *name = dynamic_cast<NameExpr *>(&value))
                alias_name = name->name;
            else if (const auto *member = dynamic_cast<MemberExpr *>(&value);
                     member && member->scope_access) {
                if (const auto *owner = dynamic_cast<NameExpr *>(member->value.get()))
                    alias_name = owner->name + "::" + member->name;
            }
            if (!alias_name.empty()) {
                const auto local = namespace_name(alias_name);
                const auto absolute = lower_namespace_name(alias_name);
                for (const auto &candidate : {local, absolute})
                    for (const auto &alias : module.aliases)
                        if (alias.name == candidate)
                            return alias.type;
            }
            if (auto *call = dynamic_cast<CallExpr *>(&value);
                call && (call->name == "Type" || call->name == "Tyoe") && call->qualifier.empty()) {
                if (call->arguments.empty() && f.generic_binding)
                    return *f.generic_binding;
                if (call->arguments.size() == 1)
                    return expr(*call->arguments.front());
            }
            if (auto *method = dynamic_cast<MethodCallExpr *>(&value);
                method && (method->name == "Type" || method->name == "Tyoe") &&
                !method->scope_access && method->arguments.empty())
                return expr(*method->receiver);
            if (auto *name = dynamic_cast<NameExpr *>(&value)) {
                if (name->qualifier.empty() || name->qualifier == "type" ||
                    name->qualifier == "class" || name->qualifier == "enum") {
                    if (name->name == "int")
                        return Type::integer;
                    if (name->name == "float")
                        return Type::floating;
                    if (name->name == "bool")
                        return Type::boolean;
                    if (name->name == "str")
                        return Type::string;
                    if (name->name == "byte")
                        return Type::byte;
                    if (spaces.contains(lower_namespace_name(name->name)))
                        return Type::custom(lower_namespace_name(name->name));
                }
            }
            if (auto *binary = dynamic_cast<BinaryExpr *>(&value)) {
                auto left = compile_value(*binary->left), right = compile_value(*binary->right);
                if (auto *l = std::get_if<bytecode::Constant>(&left))
                    if (auto *r = std::get_if<bytecode::Constant>(&right)) {
                        if (is_unary_expression(binary->op) || binary->op == "and" ||
                            binary->op == "or" || detail::is_bitwise(binary->op) ||
                            is_shift(binary->op)) {
                            auto resolved = std::make_unique<BinaryExpr>();
                            resolved->op = binary->op;
                            resolved->cast_target = binary->cast_target;
                            resolved->line = binary->line;
                            resolved->column = binary->column;
                            auto lhs = std::make_unique<LiteralExpr>();
                            lhs->value = *l;
                            auto rhs = std::make_unique<LiteralExpr>();
                            rhs->value = *r;
                            resolved->left = std::move(lhs);
                            resolved->right = std::move(rhs);
                            (void)expr(*resolved);
                            if (resolved->overloaded) {
                                compile_time.additional_functions(generated);
                                CompileTimeEngine::Environment constants;
                                return CompileTimeEngine::constant(
                                    compile_time.evaluate(*resolved, constants));
                            }
                        }
                        if (auto folded = fold_binary(binary->op, *l, *r))
                            return *folded;
                    }
                if ((binary->op == "==" || binary->op == "!=") &&
                    std::holds_alternative<Type>(left) && std::holds_alternative<Type>(right)) {
                    const auto equal = std::get<Type>(left) == std::get<Type>(right);
                    return bytecode::Constant{binary->op == "==" ? equal : !equal};
                }
            }
            throw SourceError("compif condition is not compile-time computable");
        };
        std::function<void(std::vector<StmtPtr> &, int, int)> stmts;
        stmts = [&](std::vector<StmtPtr> &body, int loop_depth, int switch_depth) {
            for (auto &s : body) {
                try {
                    if (auto *cast_21 = dynamic_cast<VariableStmt *>(s.get())) {
                        if (env.contains(cast_21->name))
                            throw SourceError("duplicate variable: " + cast_21->name);
                        if (cast_21->type == Type::void_type)
                            throw SourceError("variable cannot have void type: " + cast_21->name);
                        if (!known_type(cast_21->type))
                            throw SourceError("unknown variable type: " + cast_21->type.display());
                        if (cast_21->type.is_generic()) {
                            if (!cast_21->initializer)
                                throw SourceError("auto variable requires an initializer: " +
                                                  cast_21->name);
                            auto actual = expr(*cast_21->initializer);
                            if (actual == Type::void_type)
                                throw SourceError(
                                    "void expression cannot initialize auto variable: " +
                                    cast_21->name);
                            if (!generic_accepts(cast_21->type, actual))
                                throw SourceError(
                                    "auto variable type is outside its allowed set: " +
                                    actual.display());
                            cast_21->type = actual;
                        }
                        if (cast_21->type.is_custom() && spaces.at(cast_21->type.name)->non_type &&
                            !spaces.at(cast_21->type.name)->enumeration)
                            throw SourceError("non-type space cannot be used as a value type: " +
                                              cast_21->type.name);
                        if (cast_21->managed &&
                            !(cast_21->type.is_array() || cast_21->type.is_list() ||
                              (cast_21->type.is_custom() &&
                               !spaces.at(cast_21->type.name)->non_type)))
                            throw SourceError("gc requires a class, array or List variable");
                        if (cast_21->type.is_handle() &&
                            (!cast_21->initializer ||
                             !dynamic_cast<HandleExpr *>(cast_21->initializer.get())))
                            throw SourceError(
                                "local handle must be created with handle<T>(value): " +
                                cast_21->name);
                        if (cast_21->initializer &&
                            !assignable(cast_21->type, *cast_21->initializer))
                            throw SourceError("initializer type mismatch: " + cast_21->name);
                        env.emplace(cast_21->name, std::pair{cast_21->type, cast_21->constant});
                        if (cast_21->initializer && shift_scalar_type(cast_21->type)) {
                            try {
                                shift_constants[cast_21->name] =
                                    compile_time.evaluate(*cast_21->initializer, shift_constants);
                            } catch (const SourceError &) {
                            }
                        }
                        if (cast_21->type.is_handle())
                            handle_operators.insert(cast_21->name);
                        if (cast_21->initializer || cast_21->type.is_array())
                            initialized.insert(cast_21->name);
                        if (cast_21->type.is_array() && cast_21->type.length)
                            array_initialized[cast_21->name] = std::vector<bool>(
                                *cast_21->type.length, cast_21->initializer != nullptr);
                    } else if (auto *assembly = dynamic_cast<AsmStmt *>(s.get())) {
                        if (f.const_function)
                            throw SourceError("inline asm is not allowed in const functions");
                        std::map<std::string, bytecode::AssemblyLocal> bindings;
                        assembly->referenced_locals.clear();
                        assembly->boolean_locals.clear();
                        for (const auto &[name, declaration] : env) {
                            if (declaration.first != Type::integer &&
                                declaration.first != Type::boolean)
                                continue;
                            bindings.emplace(name,
                                             bytecode::AssemblyLocal{
                                                 static_cast<std::uint32_t>(bindings.size()),
                                                 declaration.first == Type::boolean,
                                                 !declaration.second, initialized.contains(name)});
                            assembly->referenced_locals.push_back(name);
                            if (declaration.first == Type::boolean)
                                assembly->boolean_locals.push_back(name);
                        }
                        try {
                            (void)bytecode::assemble_block(assembly->source, bindings);
                        } catch (const bytecode::FormatError &error) {
                            throw SourceError(error.what());
                        }
                        forget_shift_values();
                    } else if (auto *cast_22 = dynamic_cast<FreeStmt *>(s.get())) {
                        if (cast_22->qualifier == "member")
                            throw SourceError("cannot free a member variable: " + cast_22->name);
                        if (cast_22->qualifier == "namespace" || cast_22->qualifier == "static" ||
                            cast_22->qualifier.starts_with("lib_"))
                            throw SourceError("cannot free global const: " + cast_22->name);
                        if (!cast_22->qualifier.empty() && cast_22->qualifier != "local" &&
                            cast_22->qualifier != "argv")
                            throw SourceError("unknown caller qualifier: " + cast_22->qualifier);
                        auto i = env.find(cast_22->name);
                        const bool parameter = parameter_names.contains(cast_22->name);
                        if (i == env.end() || (cast_22->qualifier == "local" && parameter) ||
                            (cast_22->qualifier == "argv" && !parameter))
                            throw SourceError("cannot free undefined variable: " + cast_22->name);
                        env.erase(i);
                        parameter_names.erase(cast_22->name);
                        initialized.erase(cast_22->name);
                        array_initialized.erase(cast_22->name);
                    } else if (auto *x = dynamic_cast<AssignStmt *>(s.get())) {
                        Type target_type;
                        if (auto *handle = handle_root(x->target.get());
                            handle && !handle_operators.contains(handle->name) &&
                            !handle_write_functions.contains(agreement_key(f)))
                            throw SourceError("function is not allowed to write through handle: " +
                                              f.name);
                        if (auto *name = dynamic_cast<NameExpr *>(x->target.get())) {
                            target_type = resolve_name(*name, false);
                            if (name->global)
                                throw SourceError("cannot assign global const: " + name->name);
                            auto i = env.find(name->name);
                            if (i->second.second)
                                throw SourceError("cannot assign const: " + name->name);
                        } else if (auto *deref = dynamic_cast<DerefExpr *>(x->target.get()))
                            target_type = expr(*deref);
                        else if (auto *member = dynamic_cast<MemberExpr *>(x->target.get())) {
                            target_type = expr(*member);
                            if (member->caught_message)
                                throw SourceError("Error.message is read-only inside catch");
                            if (member->container_type)
                                throw SourceError("container.type is read-only");
                            if (member->value->inferred.is_nullable())
                                throw SourceError("nullable properties are read-only");
                            auto owner = member->value->inferred;
                            auto layout = visible_member(*spaces.at(owner.name), member->name);
                            if (layout && layout->second->constant)
                                throw SourceError("cannot assign const member: " + owner.name +
                                                  "." + member->name);
                        } else if (auto *index = dynamic_cast<IndexExpr *>(x->target.get())) {
                            auto container = checked_read(index->value);
                            if (!container.is_array())
                                throw SourceError("index assignment requires an array");
                            if (auto *const_name = nullable_name(index->value.get());
                                const_name &&
                                (const_name->global || (env.contains(const_name->name) &&
                                                        env.at(const_name->name).second)))
                                throw SourceError("cannot modify const array: " + const_name->name);
                            if (expr(*index->index) != Type::integer)
                                throw SourceError("array index must be int");
                            target_type = container.element_type();
                        } else
                            throw SourceError("invalid assignment target");
                        if (target_type.is_custom() && spaces.contains(target_type.name) &&
                            std::any_of(spaces.at(target_type.name)->methods.begin(),
                                        spaces.at(target_type.name)->methods.end(),
                                        [](const FunctionAst &method) {
                                            return method.name == "=";
                                        })) {
                            auto call = std::make_unique<MethodCallExpr>();
                            call->name = "=";
                            call->line = s->line;
                            call->column = s->column;
                            call->receiver = std::move(x->target);
                            call->arguments.push_back(std::move(x->value));
                            (void)expr(*call);
                            auto replacement = std::make_unique<ExprStmt>();
                            replacement->line = s->line;
                            replacement->column = s->column;
                            replacement->annotations = s->annotations;
                            replacement->value = std::move(call);
                            s = std::move(replacement);
                            continue;
                        }
                        if (auto *init = dynamic_cast<InitListExpr *>(x->value.get())) {
                            if (!target_type.is_custom()) {
                                throw SourceError(
                                    "delayed initialization requires a space variable");
                            }
                            auto &space = *spaces.at(target_type.name);
                            std::vector<Type> types;
                            for (auto &argument : init->arguments) {
                                types.push_back(expr(*argument));
                            }
                            FunctionAst *selected{};
                            for (auto &method : space.methods) {
                                const auto accessible_init =
                                    method.visibility == Visibility::public_access ||
                                    (method.visibility == Visibility::private_access &&
                                     has_private_access(space, f));
                                if (method.name != "init" || !accessible_init ||
                                    method.parameters.size() != types.size()) {
                                    continue;
                                }
                                bool matches = true;
                                for (std::size_t index = 0; index < types.size(); ++index) {
                                    matches =
                                        matches && method.parameters[index].type == types[index];
                                }
                                if (matches) {
                                    if (selected) {
                                        throw SourceError("ambiguous init overload: " + space.name);
                                    }
                                    selected = &method;
                                }
                            }
                            if (!selected) {
                                throw SourceError("no matching accessible init: " + space.name);
                            }
                            init->space_name = space.name;
                            init->member_count =
                                static_cast<std::uint32_t>(physical_members(space).size());
                            init->resolved_symbol = ast_function_symbol(*selected);
                            init->inferred = target_type;
                        } else {
                            if (!assignable(target_type, *x->value))
                                throw SourceError("assignment type mismatch");
                        }
                        if (auto *assigned_name = dynamic_cast<NameExpr *>(x->target.get())) {
                            initialized.insert(assigned_name->name);
                            if (shift_scalar_type(target_type)) {
                                try {
                                    shift_constants[assigned_name->name] =
                                        compile_time.evaluate(*x->value, shift_constants);
                                } catch (const SourceError &) {
                                    shift_constants.erase(assigned_name->name);
                                }
                            } else
                                shift_constants.erase(assigned_name->name);
                            if (target_type.is_array() && target_type.length)
                                array_initialized[assigned_name->name] =
                                    std::vector<bool>(*target_type.length, true);
                        } else if (auto *index = dynamic_cast<IndexExpr *>(x->target.get()))
                            if (auto *array_name = dynamic_cast<NameExpr *>(index->value.get());
                                array_name && array_initialized.contains(array_name->name))
                                if (auto *literal = dynamic_cast<LiteralExpr *>(index->index.get());
                                    literal &&
                                    std::holds_alternative<std::int64_t>(literal->value)) {
                                    auto position = std::get<std::int64_t>(literal->value);
                                    if (position >= 0 &&
                                        static_cast<std::size_t>(position) <
                                            array_initialized[array_name->name].size())
                                        array_initialized[array_name->name]
                                                         [static_cast<std::size_t>(position)] =
                                                             true;
                                }
                    } else if (auto *cast_23 = dynamic_cast<ReturnStmt *>(s.get())) {
                        if (f.result == Type::void_type) {
                            if (cast_23->value)
                                throw SourceError("void function cannot return a value: " + f.name);
                        } else {
                            if (!cast_23->value || !assignable(f.result, *cast_23->value))
                                throw SourceError("return type mismatch: " + f.name);
                        }
                        returned = true;
                    } else if (auto *cast_24 = dynamic_cast<ThrowStmt *>(s.get())) {
                        if (!is_space_or_derived(expr(*cast_24->value), "Error"))
                            throw SourceError("throw expression must be Error or a derived type");
                    } else if (auto *attempt = dynamic_cast<TryStmt *>(s.get())) {
                        const auto before = initialized;
                        const auto before_arrays = array_initialized;
                        const auto before_env = env;
                        const auto before_parameters = parameter_names;
                        const auto before_handles = handle_operators;
                        forget_shift_values();
                        stmts(attempt->body, loop_depth, switch_depth);
                        forget_shift_values();
                        auto merged = initialized;
                        auto merged_arrays = array_initialized;
                        for (auto &clause : attempt->catches) {
                            if (clause.error_type) {
                                auto &type = *clause.error_type;
                                if (type.is_custom() && !spaces.contains(type.name) &&
                                    spaces.contains(namespace_name(type.name))) {
                                    type.name = namespace_name(type.name);
                                }
                                if (!known_type(type)) {
                                    throw SourceError("unknown catch error type: " + type.display(),
                                                      clause.line, clause.column);
                                }
                                if (!is_space_or_derived(type, "Error")) {
                                    throw SourceError(
                                        "catch type must be Error or a derived type: " +
                                            type.display(),
                                        clause.line, clause.column);
                                }
                            }
                            initialized = before;
                            array_initialized = before_arrays;
                            env = before_env;
                            parameter_names = before_parameters;
                            handle_operators = before_handles;
                            ++catch_depth;
                            forget_shift_values();
                            stmts(clause.body, loop_depth, switch_depth);
                            forget_shift_values();
                            --catch_depth;
                            for (auto it = merged.begin(); it != merged.end();) {
                                if (!initialized.contains(*it)) {
                                    it = merged.erase(it);
                                } else {
                                    ++it;
                                }
                            }
                            for (auto &[name, state] : merged_arrays) {
                                for (std::size_t index = 0; index < state.size(); ++index) {
                                    state[index] = state[index] &&
                                                   array_initialized.contains(name) &&
                                                   array_initialized[name][index];
                                }
                            }
                        }
                        env = before_env;
                        parameter_names = before_parameters;
                        handle_operators = before_handles;
                        initialized = std::move(merged);
                        array_initialized = std::move(merged_arrays);
                    } else if (auto *cast_26 = dynamic_cast<ExprStmt *>(s.get()))
                        (void)expr(*cast_26->value);
                    else if (auto *cast_27 = dynamic_cast<CompIfStmt *>(s.get())) {
                        bool logical_condition = false, type_query = false;
                        std::function<void(Expr &)> inspect_condition = [&](Expr &value) {
                            if (auto *binary = dynamic_cast<BinaryExpr *>(&value))
                                logical_condition = logical_condition || binary->op == "not" ||
                                                    binary->op == "and" || binary->op == "or" ||
                                                    detail::is_bitwise(binary->op) ||
                                                    is_shift(binary->op);
                            if (auto *call = dynamic_cast<CallExpr *>(&value))
                                type_query =
                                    type_query || call->name == "Type" || call->name == "Tyoe";
                            if (auto *method = dynamic_cast<MethodCallExpr *>(&value))
                                type_query =
                                    type_query || method->name == "Type" || method->name == "Tyoe";
                            CompileTimeEngine::children(value, [&](ExprPtr &child) {
                                if (child)
                                    inspect_condition(*child);
                            });
                        };
                        inspect_condition(*cast_27->condition);
                        if (logical_condition && !type_query) {
                            if (checked_read(cast_27->condition) != Type::boolean)
                                throw SourceError("compif condition must be bool");
                            compile_time.additional_functions(generated);
                            CompileTimeEngine::Environment constants;
                            auto value = compile_time.evaluate(*cast_27->condition, constants);
                            cast_27->selected = std::get<bool>(value);
                            cast_27->resolved = true;
                            stmts(cast_27->selected ? cast_27->then_body : cast_27->else_body,
                                  loop_depth, switch_depth);
                            continue;
                        }
                        if (compile_time.contains_const_call(*cast_27->condition)) {
                            (void)expr(*cast_27->condition);
                            CompileTimeEngine::Environment constants;
                            auto value = compile_time.evaluate(*cast_27->condition, constants);
                            auto *boolean = std::get_if<bool>(&value);
                            if (!boolean)
                                throw SourceError("compif condition must be bool");
                            cast_27->selected = *boolean;
                        } else {
                            auto value = compile_value(*cast_27->condition);
                            auto *constant = std::get_if<bytecode::Constant>(&value);
                            auto *boolean = constant ? std::get_if<bool>(constant) : nullptr;
                            if (!boolean)
                                throw SourceError("compif condition must be bool");
                            cast_27->selected = *boolean;
                        }
                        cast_27->resolved = true;
                        stmts(cast_27->selected ? cast_27->then_body : cast_27->else_body,
                              loop_depth, switch_depth);
                    } else if (auto *cast_28 = dynamic_cast<IfStmt *>(s.get())) {
                        if (checked_read(cast_28->condition) != Type::boolean)
                            throw SourceError("if condition must be bool");
                        auto before = initialized;
                        auto before_arrays = array_initialized;
                        forget_shift_values();
                        stmts(cast_28->then_body, loop_depth, switch_depth);
                        auto then_state = initialized;
                        auto then_arrays = array_initialized;
                        initialized = before;
                        array_initialized = before_arrays;
                        forget_shift_values();
                        stmts(cast_28->else_body, loop_depth, switch_depth);
                        forget_shift_values();
                        for (auto it = initialized.begin(); it != initialized.end();)
                            if (!then_state.contains(*it))
                                it = initialized.erase(it);
                            else
                                ++it;
                        for (auto &[name, state] : array_initialized)
                            if (then_arrays.contains(name))
                                for (std::size_t index = 0; index < state.size(); ++index)
                                    state[index] = state[index] && then_arrays[name][index];
                    } else if (auto *cast_29 = dynamic_cast<WhileStmt *>(s.get())) {
                        if (checked_read(cast_29->condition) != Type::boolean)
                            throw SourceError("while condition must be bool");
                        auto before = initialized;
                        auto before_arrays = array_initialized;
                        forget_shift_values();
                        stmts(cast_29->body, loop_depth + 1, switch_depth);
                        forget_shift_values();
                        initialized = std::move(before);
                        array_initialized = std::move(before_arrays);
                    } else if (auto *cast_30 = dynamic_cast<LoopStmt *>(s.get())) {
                        auto before = initialized;
                        auto before_arrays = array_initialized;
                        forget_shift_values();
                        stmts(cast_30->body, loop_depth + 1, switch_depth);
                        forget_shift_values();
                        initialized = std::move(before);
                        array_initialized = std::move(before_arrays);
                    } else if (dynamic_cast<BreakStmt *>(s.get())) {
                        if (loop_depth == 0 && switch_depth == 0)
                            throw SourceError("break outside loop or switch");
                    } else if (dynamic_cast<ContinueStmt *>(s.get())) {
                        if (loop_depth == 0)
                            throw SourceError("continue outside loop");
                    } else if (auto *cast_31 = dynamic_cast<SwitchStmt *>(s.get())) {
                        auto choice = expr(*cast_31->value);
                        if (choice == Type::void_type)
                            throw SourceError("switch value cannot be void");
                        // Compare cases exactly like the == operator: string switches
                        // must use string.equal instead of the raw scalar opcode.
                        cast_31->equality_symbol.clear();
                        for (const auto &function : module.functions) {
                            if (function.generic_template || function.parameters.size() != 2)
                                continue;
                            if (binary_operator_spelling(function.name) != "==")
                                continue;
                            if (function.parameters[0].type != choice ||
                                function.parameters[1].type != choice)
                                continue;
                            cast_31->equality_symbol = ast_function_symbol(function);
                            break;
                        }
                        if (cast_31->equality_symbol.empty() && choice.is_custom() &&
                            spaces.contains(choice.name)) {
                            for (auto *owner = spaces.at(choice.name); owner;
                                 owner = owner->base_name.empty() ? nullptr
                                                                  : spaces.at(owner->base_name)) {
                                for (const auto &method : owner->methods) {
                                    if (method.generic_template || !method.self_parameter_index ||
                                        method.parameters.size() != 1 ||
                                        method.parameters[0].type != choice ||
                                        binary_operator_spelling(method.name) != "==" ||
                                        method.visibility == Visibility::private_access)
                                        continue;
                                    cast_31->equality_symbol = ast_function_symbol(method);
                                    break;
                                }
                                if (!cast_31->equality_symbol.empty())
                                    break;
                            }
                        }
                        auto before = initialized;
                        auto before_arrays = array_initialized;
                        for (auto &item : cast_31->cases) {
                            if (expr(*item.value) != choice)
                                throw SourceError("switch case type mismatch");
                            forget_shift_values();
                            stmts(item.body, loop_depth, switch_depth + 1);
                            forget_shift_values();
                            initialized = before;
                            array_initialized = before_arrays;
                        }
                        forget_shift_values();
                        stmts(cast_31->default_body, loop_depth, switch_depth + 1);
                        forget_shift_values();
                        initialized = std::move(before);
                        array_initialized = std::move(before_arrays);
                    }
                } catch (const SourceError &error) {
                    if (error.has_location())
                        throw;
                    throw SourceError(error.message(), s->line, s->column);
                }
            }
        };
        stmts(f.body, 0, 0);
        if (f.result != Type::void_type && !returned)
            throw SourceError("function requires return: " + f.name, f.line, f.column);
    }
    if (!generated.empty()) {
        for (auto &function : generated)
            if (function.owner.empty())
                module.functions.push_back(std::move(function));
            else
                spaces.at(function.owner)->methods.push_back(std::move(function));
        check(module, require_main);
    }
    std::erase_if(module.functions, [](const FunctionAst &function) {
        return function.name.starts_with("$global_initializer_");
    });
}

namespace {
using ConstantEnvironment = std::unordered_map<std::string, bytecode::Constant>;

std::optional<bytecode::Constant> fold_binary(const std::string &op, const bytecode::Constant &left,
                                              const bytecode::Constant &right, bool byte_operand) {
    if (op == "u+" || op == "u-") {
        if (const auto *integer = std::get_if<std::int64_t>(&left)) {
            const auto result = op == "u-" ? -static_cast<long double>(*integer)
                                           : static_cast<long double>(*integer);
            if (result < axiom_int_min || result > axiom_int_max)
                return std::nullopt;
            return static_cast<std::int64_t>(result);
        }
        if (const auto *floating = std::get_if<double>(&left))
            return op == "u-" ? -*floating : *floating;
        return std::nullopt;
    }
    if (is_shift(op)) {
        const auto *count = std::get_if<std::int64_t>(&right);
        if (!count || *count < 0)
            return std::nullopt;
        const auto kind = byte_operand                           ? bytecode::ShiftKind::byte
                          : std::holds_alternative<double>(left) ? bytecode::ShiftKind::floating
                          : std::holds_alternative<bool>(left)   ? bytecode::ShiftKind::boolean
                          : std::holds_alternative<std::string>(left)
                              ? bytecode::ShiftKind::string
                              : bytecode::ShiftKind::integer;
        try {
            return shift_scalar(left, *count, op == "<<", static_cast<std::uint8_t>(kind));
        } catch (const SourceError &) {
            return std::nullopt;
        }
    }
    if (op == "!") {
        const auto *input = std::get_if<std::int64_t>(&left);
        if (!input)
            return std::nullopt;
        if (byte_operand && (*input < 0 || *input > 255))
            return std::nullopt;
        const auto result = detail::bitnot_value(*input, byte_operand);
        if (result < axiom_int_min || result > axiom_int_max)
            return std::nullopt;
        return result;
    }
    if (detail::is_bitwise(op)) {
        const auto *l = std::get_if<std::int64_t>(&left);
        const auto *r = std::get_if<std::int64_t>(&right);
        if (!l || !r)
            return std::nullopt;
        const auto result = detail::bitwise_value(op, *l, *r);
        if (result < axiom_int_min || result > axiom_int_max)
            return std::nullopt;
        return result;
    }
    if (op == "not") {
        if (auto *boolean = std::get_if<bool>(&left))
            return !*boolean;
        return std::nullopt;
    }
    const auto integer = [](const bytecode::Constant &value) {
        return std::get_if<std::int64_t>(&value);
    };
    const auto number = [](const bytecode::Constant &value) -> std::optional<double> {
        if (auto *v = std::get_if<double>(&value))
            return *v;
        if (auto *v = std::get_if<std::int64_t>(&value))
            return static_cast<double>(*v);
        return std::nullopt;
    };
    const auto checked_integer = [&](auto operation) -> std::optional<bytecode::Constant> {
        auto *l = integer(left), *r = integer(right);
        if (!l || !r)
            return std::nullopt;
        std::int64_t result{};
        if (operation(*l, *r, result))
            return bytecode::Constant{result};
        return std::nullopt;
    };
    if (op == "+") {
        if (auto *l = std::get_if<std::string>(&left)) {
            if (auto *r = std::get_if<std::string>(&right))
                return *l + *r;
        }
        if (auto value = checked_integer([](auto l, auto r, auto &out) {
                if ((r > 0 && l > std::numeric_limits<std::int64_t>::max() - r) ||
                    (r < 0 && l < std::numeric_limits<std::int64_t>::min() - r))
                    return false;
                out = l + r;
                return true;
            }))
            return value;
    } else if (op == "-") {
        if (auto value = checked_integer([](auto l, auto r, auto &out) {
                if ((r < 0 && l > std::numeric_limits<std::int64_t>::max() + r) ||
                    (r > 0 && l < std::numeric_limits<std::int64_t>::min() + r))
                    return false;
                out = l - r;
                return true;
            }))
            return value;
    } else if (op == "*") {
        if (auto value = checked_integer([](auto l, auto r, auto &out) {
                if (l == 0 || r == 0) {
                    out = 0;
                    return true;
                }
                if ((l == -1 && r == std::numeric_limits<std::int64_t>::min()) ||
                    (r == -1 && l == std::numeric_limits<std::int64_t>::min()))
                    return false;
                if (l > 0 ? (r > 0 ? l > std::numeric_limits<std::int64_t>::max() / r
                                   : r < std::numeric_limits<std::int64_t>::min() / l)
                          : (r > 0 ? l < std::numeric_limits<std::int64_t>::min() / r
                                   : l != 0 && r < std::numeric_limits<std::int64_t>::max() / l))
                    return false;
                out = l * r;
                return true;
            }))
            return value;
    } else if (op == "%") {
        if (auto *l = integer(left)) {
            if (auto *r = integer(right);
                r && *r != 0 && !(*l == std::numeric_limits<std::int64_t>::min() && *r == -1))
                return *l % *r;
        }
    } else if (op == "/") {
        auto l = number(left), r = number(right);
        if (l && r && *r != 0.0)
            return *l / *r;
    }
    auto compare = [&](auto predicate) -> std::optional<bytecode::Constant> {
        if (auto l = number(left), r = number(right); l && r)
            return bytecode::Constant{predicate(*l, *r)};
        if (auto *l = std::get_if<std::string>(&left)) {
            if (auto *r = std::get_if<std::string>(&right))
                return bytecode::Constant{predicate(*l, *r)};
        }
        if (auto *l = std::get_if<bool>(&left)) {
            if (auto *r = std::get_if<bool>(&right))
                return bytecode::Constant{predicate(*l, *r)};
        }
        return std::nullopt;
    };
    if (op == "==")
        return compare(std::equal_to<>{});
    if (op == "!=")
        return compare(std::not_equal_to<>{});
    if (op == "<")
        return compare(std::less<>{});
    if (op == ">")
        return compare(std::greater<>{});
    if (op == "<=" || op == "=<")
        return compare(std::less_equal<>{});
    if (op == ">=" || op == "=>")
        return compare(std::greater_equal<>{});
    if (op == "and") {
        if (auto *l = std::get_if<bool>(&left))
            if (auto *r = std::get_if<bool>(&right))
                return *l && *r;
    }
    if (op == "or") {
        if (auto *l = std::get_if<bool>(&left))
            if (auto *r = std::get_if<bool>(&right))
                return *l || *r;
    }
    if ((std::holds_alternative<double>(left) || std::holds_alternative<double>(right)) &&
        (op == "+" || op == "-" || op == "*")) {
        auto l = number(left), r = number(right);
        if (l && r) {
            if (op == "+")
                return *l + *r;
            if (op == "-")
                return *l - *r;
            return *l * *r;
        }
    }
    return std::nullopt;
}

void optimize_expression(ExprPtr &expression, ConstantEnvironment &constants) {
    if (!expression)
        return;
    if (auto *read = dynamic_cast<NullableReadExpr *>(expression.get())) {
        optimize_expression(read->value, constants);
        return;
    }
    if (dynamic_cast<NullExpr *>(expression.get()))
        return;
    if (auto *update = dynamic_cast<UpdateExpr *>(expression.get())) {
        // Never replace an lvalue by a constant or fold away its side effects.
        optimize_expression(update->calculation->right, constants);
        if (auto *name = dynamic_cast<NameExpr *>(update->target.get())) {
            constants.erase(name->name);
        }
        return;
    }
    if (auto *name = dynamic_cast<NameExpr *>(expression.get())) {
        if (name->global)
            return;
        auto found = constants.find(name->name);
        if (found != constants.end()) {
            auto replacement = std::make_unique<LiteralExpr>();
            replacement->value = found->second;
            replacement->inferred = expression->inferred;
            expression = std::move(replacement);
        }
        return;
    }
    if (auto *binary = dynamic_cast<BinaryExpr *>(expression.get())) {
        optimize_expression(binary->left, constants);
        optimize_expression(binary->right, constants);
        if (binary->overloaded || binary->none_test || binary->nullable_equality ||
            binary->inferred.is_unsigned_numeric())
            return;
        if ((binary->op == "==" || binary->op == "!=") &&
            binary->left->inferred != binary->right->inferred) {
            auto replacement = std::make_unique<LiteralExpr>();
            replacement->value = binary->op == "!=";
            replacement->inferred = Type::boolean;
            replacement->line = expression->line;
            replacement->column = expression->column;
            expression = std::move(replacement);
            return;
        }
        auto *left = dynamic_cast<LiteralExpr *>(binary->left.get());
        auto *right = dynamic_cast<LiteralExpr *>(binary->right.get());
        if (left && right)
            if (auto folded = fold_binary(binary->op, left->value, right->value,
                                          binary->left->inferred == Type::byte)) {
                auto replacement = std::make_unique<LiteralExpr>();
                replacement->value = std::move(*folded);
                replacement->inferred = expression->inferred;
                expression = std::move(replacement);
            }
        return;
    }
    auto optimize_many = [&](std::vector<ExprPtr> &values) {
        for (auto &value : values)
            optimize_expression(value, constants);
    };
    if (auto *cast_32 = dynamic_cast<CallExpr *>(expression.get())) {
        optimize_many(cast_32->arguments);
        if (cast_32->name == "$interpolate")
            if (const auto *literal = dynamic_cast<LiteralExpr *>(cast_32->arguments.at(0).get())) {
                auto replacement = std::make_unique<LiteralExpr>();
                const auto value = std::visit(
                    [](const auto &item) -> Value {
                        return item;
                    },
                    literal->value);
                replacement->value = interpolation_text(value);
                replacement->inferred = Type::string;
                replacement->line = expression->line;
                replacement->column = expression->column;
                expression = std::move(replacement);
            }
    } else if (auto *cast_33 = dynamic_cast<MethodCallExpr *>(expression.get())) {
        optimize_expression(cast_33->receiver, constants);
        optimize_many(cast_33->arguments);
    } else if (auto *cast_34 = dynamic_cast<HandleExpr *>(expression.get()))
        optimize_expression(cast_34->value, constants);
    else if (auto *cast_35 = dynamic_cast<DerefExpr *>(expression.get()))
        optimize_expression(cast_35->value, constants);
    else if (auto *cast_36 = dynamic_cast<InitListExpr *>(expression.get()))
        optimize_many(cast_36->arguments);
    else if (auto *cast_37 = dynamic_cast<ArrayLiteralExpr *>(expression.get()))
        optimize_many(cast_37->values);
    else if (auto *slice = dynamic_cast<SliceExpr *>(expression.get())) {
        optimize_expression(slice->value, constants);
        optimize_expression(slice->lower, constants);
        optimize_expression(slice->upper, constants);
    } else if (auto *cast_38 = dynamic_cast<IndexExpr *>(expression.get())) {
        optimize_expression(cast_38->value, constants);
        optimize_expression(cast_38->index, constants);
    } else if (auto *cast_39 = dynamic_cast<SizeExpr *>(expression.get()))
        optimize_expression(cast_39->value, constants);
    else if (auto *cast_40 = dynamic_cast<MemberExpr *>(expression.get());
             cast_40 && !cast_40->caught_message)
        optimize_expression(cast_40->value, constants);
}

void optimize_target(ExprPtr &target, ConstantEnvironment &constants) {
    if (auto *member = dynamic_cast<MemberExpr *>(target.get()))
        optimize_expression(member->value, constants);
    else if (auto *index = dynamic_cast<IndexExpr *>(target.get())) {
        optimize_expression(index->value, constants);
        optimize_expression(index->index, constants);
    }
}

void optimize_statements(std::vector<StmtPtr> &body, ConstantEnvironment &constants) {
    for (auto &statement : body) {
        if (auto *cast_41 = dynamic_cast<VariableStmt *>(statement.get())) {
            optimize_expression(cast_41->initializer, constants);
            if (cast_41->constant && !cast_41->type.is_nullable())
                if (auto *literal = dynamic_cast<LiteralExpr *>(cast_41->initializer.get()))
                    constants[cast_41->name] = literal->value;
        } else if (auto *cast_42 = dynamic_cast<FreeStmt *>(statement.get()))
            constants.erase(cast_42->name);
        else if (auto *cast_43 = dynamic_cast<AssignStmt *>(statement.get())) {
            optimize_target(cast_43->target, constants);
            optimize_expression(cast_43->value, constants);
            if (auto *name = dynamic_cast<NameExpr *>(cast_43->target.get()))
                constants.erase(name->name);
        } else if (auto *cast_44 = dynamic_cast<ReturnStmt *>(statement.get()))
            optimize_expression(cast_44->value, constants);
        else if (auto *cast_45 = dynamic_cast<ExprStmt *>(statement.get()))
            optimize_expression(cast_45->value, constants);
        else if (auto *thrown = dynamic_cast<ThrowStmt *>(statement.get())) {
            optimize_expression(thrown->value, constants);
        } else if (auto *attempt = dynamic_cast<TryStmt *>(statement.get())) {
            auto inner = constants;
            optimize_statements(attempt->body, inner);
            for (auto &clause : attempt->catches) {
                inner = constants;
                optimize_statements(clause.body, inner);
            }
            constants.clear();
        } else if (auto *cast_46 = dynamic_cast<CompIfStmt *>(statement.get())) {
            if (!cast_46->resolved)
                throw SourceError("unresolved compif reached optimizer");
            optimize_statements(cast_46->selected ? cast_46->then_body : cast_46->else_body,
                                constants);
        } else if (auto *cast_47 = dynamic_cast<IfStmt *>(statement.get())) {
            optimize_expression(cast_47->condition, constants);
            auto then_constants = constants, else_constants = constants;
            optimize_statements(cast_47->then_body, then_constants);
            optimize_statements(cast_47->else_body, else_constants);
        } else if (auto *cast_48 = dynamic_cast<WhileStmt *>(statement.get())) {
            optimize_expression(cast_48->condition, constants);
            auto inner = constants;
            optimize_statements(cast_48->body, inner);
        } else if (auto *cast_49 = dynamic_cast<LoopStmt *>(statement.get())) {
            auto inner = constants;
            optimize_statements(cast_49->body, inner);
        } else if (auto *cast_50 = dynamic_cast<SwitchStmt *>(statement.get())) {
            optimize_expression(cast_50->value, constants);
            for (auto &item : cast_50->cases) {
                auto inner = constants;
                optimize_expression(item.value, inner);
                optimize_statements(item.body, inner);
            }
            auto inner = constants;
            optimize_statements(cast_50->default_body, inner);
        }
    }
}

bool expression_is_pure(const Expr &expression) {
    if (dynamic_cast<const LiteralExpr *>(&expression) ||
        dynamic_cast<const NameExpr *>(&expression))
        return true;
    if (dynamic_cast<const NullExpr *>(&expression))
        return false;
    if (auto *cast_51 = dynamic_cast<const BinaryExpr *>(&expression))
        return !cast_51->overloaded && expression_is_pure(*cast_51->left) &&
               expression_is_pure(*cast_51->right);
    if (auto *cast_52 = dynamic_cast<const HandleExpr *>(&expression))
        return expression_is_pure(*cast_52->value);
    if (auto *cast_53 = dynamic_cast<const DerefExpr *>(&expression))
        return expression_is_pure(*cast_53->value);
    if (auto *cast_54 = dynamic_cast<const ArrayLiteralExpr *>(&expression))
        return std::all_of(cast_54->values.begin(), cast_54->values.end(), [](const auto &value) {
            return expression_is_pure(*value);
        });
    return false;
}

bool body_terminates(const std::vector<StmtPtr> &body) {
    if (body.empty())
        return false;
    const auto &statement = *body.back();
    if (dynamic_cast<const ReturnStmt *>(&statement) ||
        dynamic_cast<const BreakStmt *>(&statement) ||
        dynamic_cast<const ContinueStmt *>(&statement))
        return true;
    if (auto *branch = dynamic_cast<const IfStmt *>(&statement))
        return !branch->else_body.empty() && body_terminates(branch->then_body) &&
               body_terminates(branch->else_body);
    return false;
}

void simplify_control_flow(std::vector<StmtPtr> &body) {
    std::vector<StmtPtr> result;
    for (auto &statement : body) {
        if (dynamic_cast<PassStmt *>(statement.get()))
            continue;
        if (auto *compile_branch = dynamic_cast<CompIfStmt *>(statement.get())) {
            if (!compile_branch->resolved)
                throw SourceError("unresolved compif reached optimizer");
            auto &selected =
                compile_branch->selected ? compile_branch->then_body : compile_branch->else_body;
            simplify_control_flow(selected);
            for (auto &selected_statement : selected) {
                result.push_back(std::move(selected_statement));
                if (body_terminates(result))
                    break;
            }
            if (body_terminates(result))
                break;
            continue;
        }
        if (auto *branch = dynamic_cast<IfStmt *>(statement.get())) {
            simplify_control_flow(branch->then_body);
            simplify_control_flow(branch->else_body);
            if (branch->annotations.empty())
                if (auto *literal = dynamic_cast<LiteralExpr *>(branch->condition.get()))
                    if (auto *condition = std::get_if<bool>(&literal->value)) {
                        auto &selected = *condition ? branch->then_body : branch->else_body;
                        for (auto &selected_statement : selected) {
                            result.push_back(std::move(selected_statement));
                            if (body_terminates(result))
                                break;
                        }
                        if (body_terminates(result))
                            break;
                        continue;
                    }
        } else if (auto *while_loop = dynamic_cast<WhileStmt *>(statement.get())) {
            simplify_control_flow(while_loop->body);
            if (while_loop->annotations.empty())
                if (auto *literal = dynamic_cast<LiteralExpr *>(while_loop->condition.get()))
                    if (auto *condition = std::get_if<bool>(&literal->value);
                        condition && !*condition)
                        continue;
        } else if (auto *infinite_loop = dynamic_cast<LoopStmt *>(statement.get()))
            simplify_control_flow(infinite_loop->body);
        else if (auto *selection = dynamic_cast<SwitchStmt *>(statement.get())) {
            for (auto &item : selection->cases)
                simplify_control_flow(item.body);
            simplify_control_flow(selection->default_body);
        } else if (auto *attempt = dynamic_cast<TryStmt *>(statement.get())) {
            simplify_control_flow(attempt->body);
            for (auto &clause : attempt->catches) {
                simplify_control_flow(clause.body);
            }
        }
        result.push_back(std::move(statement));
        if (body_terminates(result))
            break;
    }
    body = std::move(result);
}

void collect_reads(const Expr *expression, std::unordered_set<std::string> &reads) {
    if (!expression)
        return;
    if (auto *read = dynamic_cast<const NullableReadExpr *>(expression)) {
        collect_reads(read->value.get(), reads);
        return;
    }
    if (auto *update = dynamic_cast<const UpdateExpr *>(expression)) {
        collect_reads(update->target.get(), reads);
        collect_reads(update->calculation->right.get(), reads);
        return;
    }
    if (dynamic_cast<const NullExpr *>(expression))
        return;
    if (auto *name = dynamic_cast<const NameExpr *>(expression)) {
        reads.insert(name->name);
        return;
    }
    if (auto *cast_55 = dynamic_cast<const BinaryExpr *>(expression)) {
        collect_reads(cast_55->left.get(), reads);
        collect_reads(cast_55->right.get(), reads);
    } else if (auto *cast_56 = dynamic_cast<const HandleExpr *>(expression))
        collect_reads(cast_56->value.get(), reads);
    else if (auto *cast_57 = dynamic_cast<const DerefExpr *>(expression))
        collect_reads(cast_57->value.get(), reads);
    else if (auto *cast_58 = dynamic_cast<const CallExpr *>(expression))
        for (const auto &argument : cast_58->arguments)
            collect_reads(argument.get(), reads);
    else if (auto *cast_59 = dynamic_cast<const MethodCallExpr *>(expression)) {
        collect_reads(cast_59->receiver.get(), reads);
        for (const auto &argument : cast_59->arguments)
            collect_reads(argument.get(), reads);
    } else if (auto *cast_60 = dynamic_cast<const InitListExpr *>(expression))
        for (const auto &argument : cast_60->arguments)
            collect_reads(argument.get(), reads);
    else if (auto *cast_61 = dynamic_cast<const ArrayLiteralExpr *>(expression))
        for (const auto &value : cast_61->values)
            collect_reads(value.get(), reads);
    else if (auto *slice = dynamic_cast<const SliceExpr *>(expression)) {
        collect_reads(slice->value.get(), reads);
        collect_reads(slice->lower.get(), reads);
        collect_reads(slice->upper.get(), reads);
    } else if (auto *cast_62 = dynamic_cast<const IndexExpr *>(expression)) {
        collect_reads(cast_62->value.get(), reads);
        collect_reads(cast_62->index.get(), reads);
    } else if (auto *cast_63 = dynamic_cast<const SizeExpr *>(expression))
        collect_reads(cast_63->value.get(), reads);
    else if (auto *cast_64 = dynamic_cast<const MemberExpr *>(expression))
        collect_reads(cast_64->value.get(), reads);
}

void collect_reads(const std::vector<StmtPtr> &body, std::unordered_set<std::string> &reads) {
    for (const auto &statement : body) {
        if (auto *assembly = dynamic_cast<const AsmStmt *>(statement.get()))
            reads.insert(assembly->referenced_locals.begin(), assembly->referenced_locals.end());
        else if (auto *cast_65 = dynamic_cast<const VariableStmt *>(statement.get()))
            collect_reads(cast_65->initializer.get(), reads);
        else if (auto *cast_66 = dynamic_cast<const FreeStmt *>(statement.get()))
            reads.insert(cast_66->name);
        else if (auto *cast_67 = dynamic_cast<const AssignStmt *>(statement.get())) {
            if (!dynamic_cast<const NameExpr *>(cast_67->target.get()))
                collect_reads(cast_67->target.get(), reads);
            collect_reads(cast_67->value.get(), reads);
        } else if (auto *cast_68 = dynamic_cast<const ReturnStmt *>(statement.get()))
            collect_reads(cast_68->value.get(), reads);
        else if (auto *cast_69 = dynamic_cast<const ExprStmt *>(statement.get()))
            collect_reads(cast_69->value.get(), reads);
        else if (auto *thrown = dynamic_cast<const ThrowStmt *>(statement.get())) {
            collect_reads(thrown->value.get(), reads);
        } else if (auto *attempt = dynamic_cast<const TryStmt *>(statement.get())) {
            collect_reads(attempt->body, reads);
            for (const auto &clause : attempt->catches) {
                collect_reads(clause.body, reads);
            }
        } else if (auto *cast_70 = dynamic_cast<const IfStmt *>(statement.get())) {
            collect_reads(cast_70->condition.get(), reads);
            collect_reads(cast_70->then_body, reads);
            collect_reads(cast_70->else_body, reads);
        } else if (auto *cast_71 = dynamic_cast<const WhileStmt *>(statement.get())) {
            collect_reads(cast_71->condition.get(), reads);
            collect_reads(cast_71->body, reads);
        } else if (auto *cast_72 = dynamic_cast<const LoopStmt *>(statement.get()))
            collect_reads(cast_72->body, reads);
        else if (auto *cast_73 = dynamic_cast<const SwitchStmt *>(statement.get())) {
            collect_reads(cast_73->value.get(), reads);
            for (const auto &item : cast_73->cases) {
                collect_reads(item.value.get(), reads);
                collect_reads(item.body, reads);
            }
            collect_reads(cast_73->default_body, reads);
        }
    }
}

void eliminate_unused_variables(std::vector<StmtPtr> &body,
                                const std::unordered_set<std::string> &reads) {
    std::vector<StmtPtr> result;
    for (auto &statement : body) {
        if (auto *cast_74 = dynamic_cast<IfStmt *>(statement.get())) {
            eliminate_unused_variables(cast_74->then_body, reads);
            eliminate_unused_variables(cast_74->else_body, reads);
        } else if (auto *cast_75 = dynamic_cast<WhileStmt *>(statement.get()))
            eliminate_unused_variables(cast_75->body, reads);
        else if (auto *cast_76 = dynamic_cast<LoopStmt *>(statement.get()))
            eliminate_unused_variables(cast_76->body, reads);
        else if (auto *cast_77 = dynamic_cast<SwitchStmt *>(statement.get())) {
            for (auto &item : cast_77->cases)
                eliminate_unused_variables(item.body, reads);
            eliminate_unused_variables(cast_77->default_body, reads);
        } else if (auto *attempt = dynamic_cast<TryStmt *>(statement.get())) {
            eliminate_unused_variables(attempt->body, reads);
            for (auto &clause : attempt->catches) {
                eliminate_unused_variables(clause.body, reads);
            }
        }
        if (auto *variable = dynamic_cast<VariableStmt *>(statement.get());
            variable && !reads.contains(variable->name)) {
            if (variable->initializer && !expression_is_pure(*variable->initializer)) {
                auto effect = std::make_unique<ExprStmt>();
                effect->value = std::move(variable->initializer);
                result.push_back(std::move(effect));
            }
            continue;
        }
        if (auto *assignment = dynamic_cast<AssignStmt *>(statement.get()))
            if (auto *name = dynamic_cast<NameExpr *>(assignment->target.get());
                name && !reads.contains(name->name)) {
                if (!expression_is_pure(*assignment->value)) {
                    auto effect = std::make_unique<ExprStmt>();
                    effect->value = std::move(assignment->value);
                    result.push_back(std::move(effect));
                }
                continue;
            }
        result.push_back(std::move(statement));
    }
    body = std::move(result);
}

void eliminate_dead_code(std::vector<StmtPtr> &body) {
    simplify_control_flow(body);
    const auto statement_count = [](const std::vector<StmtPtr> &root) {
        std::size_t count{};
        std::function<void(const std::vector<StmtPtr> &)> visit = [&](const auto &items) {
            count += items.size();
            for (const auto &item : items) {
                if (auto *cast_78 = dynamic_cast<const IfStmt *>(item.get())) {
                    visit(cast_78->then_body);
                    visit(cast_78->else_body);
                } else if (auto *cast_79 = dynamic_cast<const WhileStmt *>(item.get()))
                    visit(cast_79->body);
                else if (auto *cast_80 = dynamic_cast<const LoopStmt *>(item.get()))
                    visit(cast_80->body);
                else if (auto *cast_81 = dynamic_cast<const SwitchStmt *>(item.get())) {
                    for (const auto &entry : cast_81->cases)
                        visit(entry.body);
                    visit(cast_81->default_body);
                }
            }
        };
        visit(root);
        return count;
    };
    for (;;) {
        const auto before = statement_count(body);
        std::unordered_set<std::string> reads;
        collect_reads(body, reads);
        eliminate_unused_variables(body, reads);
        if (statement_count(body) == before)
            break;
    }
}
} // namespace

void Optimizer::optimize(ModuleAst &module) {
    CompileTimeEngine(module).lower();
    ConstantEnvironment empty;
    for (auto &global : module.globals)
        optimize_expression(global.initializer, empty);
    for (auto &space : module.spaces) {
        for (auto &member : space.members)
            optimize_expression(member.initializer, empty);
        for (auto &method : space.methods)
            if (!method.generic_template) {
                ConstantEnvironment constants;
                optimize_statements(method.body, constants);
                eliminate_dead_code(method.body);
            }
    }
    for (auto &function : module.functions)
        if (!function.generic_template) {
            ConstantEnvironment constants;
            optimize_statements(function.body, constants);
            eliminate_dead_code(function.body);
        }
}

namespace {
bytecode::Instruction typed_array(bytecode::Program &program, const Type &element,
                                  std::uint32_t size) {
    const auto code = type_code(element);
    auto position = std::find(program.strings.begin(), program.strings.end(), code);
    if (position == program.strings.end()) {
        program.strings.push_back(code);
        position = program.strings.end() - 1;
    }
    return {bytecode::OpCode::make_array,
            0,
            bytecode::array_element_type_flag,
            size,
            static_cast<std::uint32_t>(position - program.strings.begin()),
            0};
}
} // namespace

bytecode::Program Compiler::compile(ModuleAst &module, bool executable) {
    bytecode::Program out;
    std::unordered_map<std::string, SpaceAst *> spaces;
    std::unordered_map<std::string, std::uint32_t> static_slots;
    std::uint32_t next_static_slot{};
    for (auto &space : module.spaces) {
        spaces.emplace(space.name, &space);
        for (auto &member : space.members)
            if (member.visibility == Visibility::static_access)
                static_slots.emplace(space.name + "." + member.name, next_static_slot++);
    }
    for (auto &global : module.globals)
        global.slot = next_static_slot++;
    std::function<std::vector<SpaceMember *>(SpaceAst &)> physical_members = [&](SpaceAst &space) {
        std::vector<SpaceMember *> result;
        if (!space.base_name.empty())
            result = physical_members(*spaces.at(space.base_name));
        for (auto &member : space.members)
            if (member.visibility != Visibility::static_access)
                result.push_back(&member);
        return result;
    };
    std::unordered_set<std::string> called_symbols, called_names, called_origins;
    std::string dependency_origin;
    auto record_origin = [&](const std::string &symbol, const std::string &origin) {
        called_symbols.insert(symbol);
        called_origins.insert(symbol + '\x1f' + origin);
    };
    auto record_symbol = [&](const std::string &symbol) {
        called_symbols.insert(symbol);
        if (!module.restrict_imports || !symbol.starts_with("_F"))
            return;
        const auto imports = module.direct_imports.find(dependency_origin);
        for (const auto &candidate : module.functions) {
            if (candidate.generic_template || ast_function_symbol(candidate) != symbol)
                continue;
            if (candidate.origin.empty() || candidate.origin == dependency_origin ||
                (candidate.visibility == Visibility::public_access &&
                 imports != module.direct_imports.end() &&
                 imports->second.contains(candidate.origin)))
                called_origins.insert(symbol + '\x1f' + candidate.origin);
        }
    };
    std::function<void(const Expr *)> find_calls = [&](const Expr *expression) {
        if (!expression)
            return;
        if (auto *address = dynamic_cast<const NameExpr *>(expression);
            address && address->function_address) {
            record_origin(address->resolved_symbol, address->resolved_origin);
            return;
        }
        if (auto *null_value = dynamic_cast<const NullExpr *>(expression)) {
            if (!null_value->builtin_default && !null_value->resolved_symbol.empty())
                record_origin(null_value->resolved_symbol, null_value->resolved_origin);
        } else if (auto *read = dynamic_cast<const NullableReadExpr *>(expression)) {
            find_calls(read->value.get());
        } else if (auto *update = dynamic_cast<const UpdateExpr *>(expression)) {
            find_calls(update->target.get());
            find_calls(update->calculation.get());
        } else if (auto *cast_82 = dynamic_cast<const LiteralExpr *>(expression)) {
            if (cast_82->object_string)
                record_symbol(function_symbol("init", {Type::string}, Type::integer, "string"));
        } else if (auto *cast_83 = dynamic_cast<const CallExpr *>(expression)) {
            if (!cast_83->resolved_symbol.empty())
                record_origin(cast_83->resolved_symbol, cast_83->resolved_origin);
            else
                called_names.insert(cast_83->name);
            for (const auto &argument : cast_83->arguments)
                find_calls(argument.get());
        } else if (auto *cast_84 = dynamic_cast<const MethodCallExpr *>(expression)) {
            if (cast_84->resolved_symbol == "$str.init_int")
                record_symbol(function_symbol("$str_int_str", {Type::integer}, Type::string));
            else if (!cast_84->resolved_symbol.starts_with("$") ||
                     cast_84->resolved_symbol.starts_with("_F$str_"))
                record_symbol(cast_84->resolved_symbol);
            find_calls(cast_84->receiver.get());
            for (const auto &argument : cast_84->arguments)
                find_calls(argument.get());
        } else if (auto *cast_85 = dynamic_cast<const InitListExpr *>(expression)) {
            record_symbol(cast_85->resolved_symbol);
            for (const auto &argument : cast_85->arguments)
                find_calls(argument.get());
        } else if (auto *cast_86 = dynamic_cast<const BinaryExpr *>(expression)) {
            if (cast_86->overloaded)
                record_symbol(cast_86->resolved_symbol);
            find_calls(cast_86->left.get());
            find_calls(cast_86->right.get());
        } else if (auto *cast_87 = dynamic_cast<const HandleExpr *>(expression))
            find_calls(cast_87->value.get());
        else if (auto *cast_88 = dynamic_cast<const DerefExpr *>(expression))
            find_calls(cast_88->value.get());
        else if (auto *cast_89 = dynamic_cast<const ArrayLiteralExpr *>(expression))
            for (const auto &value : cast_89->values)
                find_calls(value.get());
        else if (auto *slice = dynamic_cast<const SliceExpr *>(expression)) {
            find_calls(slice->value.get());
            find_calls(slice->lower.get());
            find_calls(slice->upper.get());
        } else if (auto *cast_90 = dynamic_cast<const IndexExpr *>(expression)) {
            if (cast_90->overloaded)
                record_symbol(cast_90->resolved_symbol);
            find_calls(cast_90->value.get());
            find_calls(cast_90->index.get());
        } else if (auto *cast_91 = dynamic_cast<const SizeExpr *>(expression))
            find_calls(cast_91->value.get());
        else if (auto *cast_92 = dynamic_cast<const MemberExpr *>(expression))
            find_calls(cast_92->value.get());
    };
    std::function<void(const std::vector<StmtPtr> &)> find_statement_calls = [&](const auto &body) {
        for (const auto &statement : body) {
            if (auto *cast_93 = dynamic_cast<const VariableStmt *>(statement.get()))
                find_calls(cast_93->initializer.get());
            else if (auto *cast_94 = dynamic_cast<const AssignStmt *>(statement.get())) {
                find_calls(cast_94->target.get());
                find_calls(cast_94->value.get());
            } else if (auto *cast_95 = dynamic_cast<const ReturnStmt *>(statement.get()))
                find_calls(cast_95->value.get());
            else if (auto *cast_96 = dynamic_cast<const ThrowStmt *>(statement.get()))
                find_calls(cast_96->value.get());
            else if (auto *cast_97 = dynamic_cast<const ExprStmt *>(statement.get()))
                find_calls(cast_97->value.get());
            else if (auto *cast_98 = dynamic_cast<const IfStmt *>(statement.get())) {
                find_calls(cast_98->condition.get());
                find_statement_calls(cast_98->then_body);
                find_statement_calls(cast_98->else_body);
            } else if (auto *cast_99 = dynamic_cast<const WhileStmt *>(statement.get())) {
                find_calls(cast_99->condition.get());
                find_statement_calls(cast_99->body);
            } else if (auto *cast_100 = dynamic_cast<const LoopStmt *>(statement.get()))
                find_statement_calls(cast_100->body);
            else if (auto *cast_101 = dynamic_cast<const TryStmt *>(statement.get())) {
                find_statement_calls(cast_101->body);
                for (const auto &clause : cast_101->catches)
                    find_statement_calls(clause.body);
            } else if (auto *cast_102 = dynamic_cast<const SwitchStmt *>(statement.get())) {
                if (!cast_102->equality_symbol.empty())
                    record_symbol(cast_102->equality_symbol);
                find_calls(cast_102->value.get());
                for (const auto &item : cast_102->cases) {
                    find_calls(item.value.get());
                    find_statement_calls(item.body);
                }
                find_statement_calls(cast_102->default_body);
            }
        }
    };
    for (const auto &global : module.globals) {
        dependency_origin = global.origin;
        find_calls(global.initializer.get());
    }
    std::unordered_set<const FunctionAst *> needed;
    if (module.restrict_imports) {
        bool changed = true;
        while (changed) {
            changed = false;
            auto visit = [&](const FunctionAst &function) {
                if (function.generic_template)
                    return;
                const bool root = function.origin == "__root" && function.native_name.empty();
                const auto symbol = ast_function_symbol(function);
                if ((root || called_origins.contains(symbol + '\x1f' + function.origin) ||
                     (!function.owner.empty() && called_symbols.contains(symbol)) ||
                     called_names.contains(function.name)) &&
                    needed.insert(&function).second) {
                    dependency_origin = function.origin;
                    find_statement_calls(function.body);
                    changed = true;
                }
            };
            for (const auto &function : module.functions)
                visit(function);
            for (const auto &space : module.spaces) {
                dependency_origin = space.origin;
                for (const auto &member : space.members)
                    find_calls(member.initializer.get());
                for (const auto &method : space.methods)
                    visit(method);
            }
        }
    } else {
        for (const auto &function : module.functions)
            find_statement_calls(function.body);
        for (const auto &space : module.spaces) {
            for (const auto &member : space.members)
                find_calls(member.initializer.get());
            for (const auto &method : space.methods)
                find_statement_calls(method.body);
        }
    }
    auto retained = [&](FunctionAst &function) {
        if (function.const_function)
            return false;
        if (function.native_name.empty())
            return !module.restrict_imports || needed.contains(&function);
        const auto symbol = ast_function_symbol(function);
        return called_symbols.contains(symbol) ||
               (function.owner.empty() && called_names.contains(function.name));
    };
    std::vector<FunctionAst *> units;
    for (auto &function : module.functions)
        if (!function.generic_template && retained(function))
            units.push_back(&function);
    for (auto &space : module.spaces)
        for (auto &method : space.methods)
            if (!method.generic_template && retained(method))
                units.push_back(&method);
    if (executable && module.restrict_imports) {
        const auto main = std::find_if(units.begin(), units.end(), [](const auto *function) {
            return function->name == "main" && function->origin == "__root";
        });
        if (main != units.end())
            std::rotate(units.begin(), main, main + 1);
    }
    if (units.empty()) {
        if (executable)
            throw SourceError("module contains no functions");
        out.functions.push_back({"$compile_time_library", "_F_compile_time_libraryv",
                                 static_cast<std::uint32_t>(Type::void_type), 0, 0, 0, 0, 1, 0});
        out.code.push_back({bytecode::OpCode::RET});
        auto retain = [&](const FunctionAst &function) {
            if (!std::any_of(function.annotations.begin(), function.annotations.end(),
                             [](const Annotation &a) {
                                 return a.name == "debug";
                             }))
                return;
            std::string tags;
            for (const auto &a : function.annotations)
                tags += "@" + a.name + (a.argument.empty() ? "" : "(" + a.argument + ")") + " ";
            auto symbol = function.generic_template
                              ? function.owner + "::" + function.name + "<template>"
                              : ast_function_symbol(function);
            out.debug_records.push_back(
                {function.source_path, symbol, tags, function.line, function.column, 0, 0});
        };
        for (const auto &function : module.functions)
            retain(function);
        for (const auto &space : module.spaces)
            for (const auto &method : space.methods)
                retain(method);
        return out;
    }
    for (const auto &item : module.imports) {
        if (!item.dynamic_path.empty()) {
            const auto dependency = detail::dynamic_import_dependency(item.name, item.dynamic_path);
            if (std::find(out.dependencies.begin(), out.dependencies.end(), dependency) ==
                out.dependencies.end())
                out.dependencies.push_back(dependency);
        }
    }
    for (const auto *unit : units) {
        if (!unit->external_library.empty() &&
            std::find(out.dependencies.begin(), out.dependencies.end(), unit->external_library) ==
                out.dependencies.end()) {
            out.dependencies.push_back(unit->external_library);
        }
    }
    auto function_key = [](const std::string &symbol, const std::string &origin) {
        return symbol + '\x1f' + origin;
    };
    std::unordered_map<std::string, std::uint32_t> fn_index;
    std::string emitting_origin;
    auto lookup_function = [&](const std::string &key) {
        if (module.restrict_imports && key.starts_with("_F") &&
            key.find('\x1f') == std::string::npos) {
            if (const auto own = fn_index.find(function_key(key, emitting_origin));
                own != fn_index.end())
                return own->second;
            if (const auto builtin = fn_index.find(function_key(key, ""));
                builtin != fn_index.end())
                return builtin->second;
            const auto imports = module.direct_imports.find(emitting_origin);
            std::optional<std::uint32_t> selected;
            if (imports != module.direct_imports.end())
                for (const auto &origin : imports->second)
                    if (const auto imported = fn_index.find(function_key(key, origin));
                        imported != fn_index.end()) {
                        if (selected)
                            throw SourceError("ambiguous compiled function scope: " + key);
                        selected = imported->second;
                    }
            if (selected)
                return *selected;
        }
        const auto found = fn_index.find(key);
        if (found == fn_index.end()) {
            auto label = key;
            std::replace(label.begin(), label.end(), '\x1f', '@');
            throw SourceError("missing compiled function dependency: " + label);
        }
        return found->second;
    };
    std::function<void(const Type &)> retain_nullable_type = [&](const Type &type) {
        if (type.is_nullable())
            out.strings.push_back(type_code(type));
        if (type.is_nullable() || type.is_array() || type.is_handle())
            retain_nullable_type(type.element_type());
        if (type.is_fhandle())
            for (const auto &item : type.signature)
                retain_nullable_type(item);
    };
    for (const auto *unit : units) {
        retain_nullable_type(unit->result);
        for (const auto &parameter : unit->parameters)
            retain_nullable_type(parameter.type);
    }
    for (std::uint32_t index = 0; index < units.size(); ++index) {
        auto &function = *units[index];
        auto symbol = ast_function_symbol(function);
        if (!fn_index.emplace(function_key(symbol, function.origin), index).second) {
            throw SourceError("duplicate compiled symbol: " + symbol);
        }
        fn_index.emplace(symbol, index);
        if (function.owner.empty())
            fn_index.emplace(function.name, index);
    }
    std::vector<std::pair<std::size_t, bytecode::Program::DebugRecord>> local_debug;
    out.entry_function = executable ? lookup_function("main") : 0;
    for (auto *unit : units) {
        auto &f = *unit;
        emitting_origin = f.origin;
        auto start = static_cast<std::uint32_t>(out.code.size());
        std::unordered_map<std::string, std::uint32_t> locals;
        const auto receives_self = !f.owner.empty() && f.visibility != Visibility::static_access &&
                                   !f.non_type_owner && f.name != "null";
        if (receives_self)
            locals["self"] = static_cast<std::uint32_t>(locals.size());
        for (auto &p : f.parameters)
            locals[p.name] = static_cast<std::uint32_t>(locals.size());
        if (!f.external_library.empty()) {
            auto symbol = ast_function_symbol(f);
            auto dependency =
                std::find(out.dependencies.begin(), out.dependencies.end(), f.external_library);
            auto dependency_index =
                static_cast<std::uint32_t>(std::distance(out.dependencies.begin(), dependency));
            auto has_self = receives_self;
            out.strings.push_back(f.name);
            out.strings.push_back(symbol);
            out.functions.push_back(
                {f.name, std::move(symbol), static_cast<std::uint32_t>(f.result),
                 static_cast<std::uint32_t>(f.parameters.size() + (has_self ? 1 : 0)),
                 static_cast<std::uint32_t>(locals.size()), 0, start, 0,
                 (f.c_external ? c_external_flag : external_flag) | dependency_index});
            continue;
        }
        if (!f.native_name.empty()) {
            auto symbol = ast_function_symbol(f);
            auto has_self = receives_self;
            out.strings.push_back(f.name);
            out.strings.push_back(symbol);
            out.functions.push_back(
                {f.name, std::move(symbol), static_cast<std::uint32_t>(f.result),
                 static_cast<std::uint32_t>(f.parameters.size() + (has_self ? 1 : 0)),
                 static_cast<std::uint32_t>(locals.size()), 16, start, 0,
                 native_flag | native_id(f.native_name)});
            continue;
        }
        auto describe_local = [&](const std::string &name, const std::string &type,
                                  std::uint32_t line, std::uint32_t slot) {
            if (f.source_path.empty())
                return;
            std::ostringstream description;
            description << "@local " << std::quoted(name) << ' ' << std::quoted(type);
            local_debug.emplace_back(out.functions.size(), bytecode::Program::DebugRecord{
                f.source_path, ast_function_symbol(f), description.str(), line, slot, 0, 0});
        };
        if (receives_self)
            describe_local("self", f.owner, f.line, locals.at("self"));
        for (const auto &parameter : f.parameters)
            describe_local(parameter.name, parameter.type.display(), parameter.line,
                           locals.at(parameter.name));
        for (const auto &parameter : f.parameters) {
            if (!parameter.type.is_unsigned_numeric())
                continue;
            const auto slot = locals.at(parameter.name);
            out.code.push_back({bytecode::OpCode::LLCL, 0, 0, slot});
            out.code.push_back({bytecode::OpCode::checked_unsigned, 0, 0, 0,
                                parameter.type == Type::unsigned_floating ? 1u : 0u});
            out.code.push_back({bytecode::OpCode::SLCL, 0, 0, slot});
        }
        auto intern_string = [&](const std::string &value) {
            auto found = std::find(out.strings.begin(), out.strings.end(), value);
            if (found != out.strings.end())
                return static_cast<std::uint32_t>(std::distance(out.strings.begin(), found));
            out.strings.push_back(value);
            return static_cast<std::uint32_t>(out.strings.size() - 1);
        };
        auto emit_object = [&](const std::string &name, std::uint32_t member_count) {
            std::string ancestry;
            if (spaces.contains(name)) {
                for (auto *base = spaces.at(name); !base->base_name.empty();) {
                    base = spaces.at(base->base_name);
                    ancestry += base->name + '\n';
                }
            }
            out.code.push_back({bytecode::OpCode::new_object, 0,
                                ancestry.empty() ? std::uint8_t{0} : bytecode::object_ancestry_flag,
                                intern_string(name), member_count,
                                ancestry.empty() ? 0 : intern_string(ancestry)});
        };
        std::optional<std::uint32_t> caught_message_slot;
        auto temporary_slot = [&]() {
            const auto slot = static_cast<std::uint32_t>(locals.size());
            locals["$update" + std::to_string(slot)] = slot;
            return slot;
        };
        std::function<void(Expr &)> expr;
        std::function<void(Expr &, const Type &)> expr_for_target;
        std::function<void(std::vector<StmtPtr> &)> stmts;

        struct InlineReturn {
            Type result;
            std::uint32_t slot;
            std::vector<std::size_t> exits;
        };

        std::vector<InlineReturn> inline_returns;
        std::vector<FunctionAst *> inline_stack;
        std::size_t inline_expansions{};
        std::size_t active_tries{};
        std::size_t debug_depth{};
        auto inline_call = [&](FunctionAst &callee, std::vector<ExprPtr> &arguments,
                               Expr *receiver = nullptr) {
            if (std::find(inline_stack.begin(), inline_stack.end(), &callee) !=
                    inline_stack.end() ||
                inline_stack.size() >= 32 || ++inline_expansions > 4096)
                throw SourceError("recursive inline expansion or expansion limit exceeded: " +
                                      callee.name,
                                  callee.line, callee.column);
            std::optional<std::uint32_t> receiver_slot;
            if (receiver) {
                expr(*receiver);
                receiver_slot = temporary_slot();
                out.code.push_back({bytecode::OpCode::SLCL, 0, 0, *receiver_slot});
            }
            std::vector<std::uint32_t> argument_slots;
            for (std::size_t index = 0; index < arguments.size(); ++index) {
                expr_for_target(*arguments[index], callee.parameters[index].type);
                auto slot = temporary_slot();
                out.code.push_back({bytecode::OpCode::SLCL, 0, 0, slot});
                argument_slots.push_back(slot);
            }
            auto outer_locals = locals;
            auto outer_tries = active_tries;
            const auto result = temporary_slot();
            auto allocated = locals.size();
            locals.clear();
            for (std::uint32_t index = 0; index < allocated; ++index)
                locals["$inline" + std::to_string(index)] = index;
            if (receiver_slot) {
                locals.erase("$inline" + std::to_string(*receiver_slot));
                locals["self"] = *receiver_slot;
            }
            for (std::size_t index = 0; index < argument_slots.size(); ++index) {
                // Replace a placeholder, keeping locals.size() equal to the high-water slot count.
                locals.erase("$inline" + std::to_string(argument_slots[index]));
                locals[callee.parameters[index].name] = argument_slots[index];
            }
            active_tries = 0;
            inline_stack.push_back(&callee);
            inline_returns.push_back({callee.result, result, {}});
            const auto outer_origin = std::exchange(emitting_origin, callee.origin);
            stmts(callee.body);
            emitting_origin = outer_origin;
            const auto end = static_cast<std::uint32_t>(out.code.size());
            if (callee.result == Type::void_type) {
                out.constants.emplace_back(std::monostate{});
                out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                    static_cast<std::uint32_t>(out.constants.size() - 1)});
            } else
                out.code.push_back({bytecode::OpCode::LLCL, 0, 0, result});
            for (auto exit : inline_returns.back().exits)
                out.code[exit].a = end;
            inline_returns.pop_back();
            inline_stack.pop_back();
            allocated = locals.size();
            locals = std::move(outer_locals);
            while (locals.size() < allocated) {
                auto slot = static_cast<std::uint32_t>(locals.size());
                locals["$inlined" + std::to_string(slot)] = slot;
            }
            active_tries = outer_tries;
        };
        auto emit_call = [&](std::uint32_t target, std::uint32_t count) {
            auto &callee = *units.at(target);
            if (!callee.inline_function) {
                out.code.push_back({bytecode::OpCode::call, 0, 0, target, count});
                return;
            }
            const bool has_self = !callee.owner.empty() &&
                                  callee.visibility != Visibility::static_access &&
                                  !callee.non_type_owner && callee.name != "null";
            std::vector<ExprPtr> arguments(count);
            for (std::size_t index = count; index-- > 0;) {
                auto slot = temporary_slot();
                out.code.push_back({bytecode::OpCode::SLCL, 0, 0, slot});
                auto name = std::make_unique<NameExpr>();
                name->name = "$update" + std::to_string(slot);
                name->inferred = has_self && index == 0
                                     ? Type::custom(callee.owner)
                                     : callee.parameters[index - (has_self ? 1 : 0)].type;
                arguments[index] = std::move(name);
            }
            ExprPtr receiver;
            if (has_self) {
                receiver = std::move(arguments.front());
                arguments.erase(arguments.begin());
            }
            inline_call(callee, arguments, receiver.get());
        };
        const auto emit_unsigned_binary = [&](const BinaryExpr &binary) {
            using bytecode::OpCode;
            out.code.push_back({OpCode::checked_unsigned, 0, 0,
                                static_cast<std::uint32_t>(unsigned_opcode(binary.op)),
                                binary.inferred == Type::unsigned_floating ? 1u : 0u});
        };
        expr = [&](Expr &e) {
            if (auto *read = dynamic_cast<NullableReadExpr *>(&e)) {
                expr(*read->value);
                out.code.push_back({bytecode::OpCode::load_member, 0, 0, read->presence ? 0u : 1u});
                return;
            }
            if (dynamic_cast<NoneExpr *>(&e))
                throw SourceError("None requires a nullable contextual type", e.line, e.column);
            struct ExpressionDebugScope {
                bytecode::Program &program;
                const FunctionAst &function;
                Expr &expression;
                std::uint32_t begin;
                bool enabled;
                ~ExpressionDebugScope() {
                    if (enabled && expression.line)
                        program.debug_records.push_back(
                            {function.source_path, ast_function_symbol(function), "",
                             expression.line, expression.column, begin,
                             static_cast<std::uint32_t>(program.code.size())});
                }
            } expression_debug{out, inline_stack.empty() ? f : *inline_stack.back(), e,
                               static_cast<std::uint32_t>(out.code.size()), debug_depth > 0};
            if (auto *update = dynamic_cast<UpdateExpr *>(&e)) {
                auto *name = dynamic_cast<NameExpr *>(update->target.get());
                auto *member = dynamic_cast<MemberExpr *>(update->target.get());
                auto *index = dynamic_cast<IndexExpr *>(update->target.get());
                auto *deref = dynamic_cast<DerefExpr *>(update->target.get());
                std::optional<std::uint32_t> receiver, subscript;
                if (member && !member->static_member) {
                    expr(*member->value);
                    receiver = temporary_slot();
                    out.code.push_back({bytecode::OpCode::SLCL, 0, 0, *receiver});
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, *receiver});
                    out.code.push_back({bytecode::OpCode::load_member, 0, 0, member->member_index});
                } else if (index || deref) {
                    expr(index ? *index->value : *deref->value);
                    receiver = temporary_slot();
                    out.code.push_back({bytecode::OpCode::SLCL, 0, 0, *receiver});
                    if (index) {
                        expr(*index->index);
                    } else {
                        out.constants.emplace_back(std::int64_t{0});
                        out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                            static_cast<std::uint32_t>(out.constants.size() - 1)});
                    }
                    subscript = temporary_slot();
                    out.code.push_back({bytecode::OpCode::SLCL, 0, 0, *subscript});
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, *receiver});
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, *subscript});
                    out.code.push_back({bytecode::OpCode::load_index, 0, 0, 0,
                                        deref ? bytecode::handle_access : 0});
                } else {
                    expr(*update->target);
                }
                const auto previous = temporary_slot();
                out.code.push_back({bytecode::OpCode::SLCL, 0, 0, previous});
                expr(*update->calculation->right);
                const auto operand = temporary_slot();
                out.code.push_back({bytecode::OpCode::SLCL, 0, 0, operand});
                const auto &calculation = *update->calculation;
                out.code.push_back({bytecode::OpCode::LLCL, 0, 0,
                                    calculation.receiver_right ? operand : previous});
                out.code.push_back({bytecode::OpCode::LLCL, 0, 0,
                                    calculation.receiver_right ? previous : operand});
                if (calculation.inferred.is_unsigned_numeric() && !calculation.overloaded) {
                    emit_unsigned_binary(calculation);
                } else if (calculation.overloaded) {
                    emit_call(lookup_function(calculation.resolved_symbol), 2);
                } else if (calculation.op == "-") {
                    out.code.push_back({bytecode::OpCode::negate});
                    out.code.push_back({bytecode::OpCode::ADD});
                } else {
                    static const std::unordered_map<std::string, bytecode::OpCode> operations{
                        {"+", bytecode::OpCode::ADD},
                        {"*", bytecode::OpCode::multiply},
                        {"/", bytecode::OpCode::divide},
                        {"//", bytecode::OpCode::floor_divide}};
                    out.code.push_back({operations.at(calculation.op)});
                }
                const auto result = temporary_slot();
                out.code.push_back({bytecode::OpCode::SLCL, 0, 0, result});
                if (name) {
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, result});
                    out.code.push_back({bytecode::OpCode::SLCL, 0, 0, locals.at(name->name)});
                } else if (member) {
                    if (!member->static_member) {
                        out.code.push_back({bytecode::OpCode::LLCL, 0, 0, *receiver});
                    }
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, result});
                    out.code.push_back({member->static_member ? bytecode::OpCode::store_static
                                                              : bytecode::OpCode::store_member,
                                        0, 0, member->member_index});
                    out.code.push_back({bytecode::OpCode::pop});
                } else {
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, *receiver});
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, *subscript});
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, result});
                    out.code.push_back({bytecode::OpCode::store_index, 0, 0, 0,
                                        deref ? bytecode::handle_access : 0});
                    out.code.push_back({bytecode::OpCode::pop});
                }
                out.code.push_back(
                    {bytecode::OpCode::LLCL, 0, 0, update->postfix ? previous : result});
                return;
            }
            if (auto *cast_103 = dynamic_cast<LiteralExpr *>(&e)) {
                if (cast_103->object_string) {
                    auto temporary = static_cast<std::uint32_t>(locals.size());
                    locals["$string" + std::to_string(temporary)] = temporary;
                    out.code.push_back(
                        {bytecode::OpCode::new_object, 0, 0, intern_string("string"), 0});
                    out.code.push_back({bytecode::OpCode::SLCL, 0, 0, temporary});
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, temporary});
                    out.constants.push_back(cast_103->value);
                    out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                        static_cast<std::uint32_t>(out.constants.size() - 1)});
                    auto symbol = function_symbol("init", {Type::string}, Type::integer, "string");
                    out.code.push_back({bytecode::OpCode::call, 0, 0, lookup_function(symbol), 2});
                    out.code.push_back({bytecode::OpCode::pop});
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, temporary});
                    return;
                }
                out.constants.push_back(cast_103->value);
                out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                    static_cast<std::uint32_t>(out.constants.size() - 1)});
                return;
            }
            if (auto *cast_104 = dynamic_cast<NameExpr *>(&e)) {
                if (cast_104->function_address) {
                    out.minor = 4;
                    out.code.push_back({bytecode::OpCode::function_ref, 0, 0,
                                        lookup_function(cast_104->resolved_symbol)});
                    return;
                }
                out.code.push_back(
                    {cast_104->global ? bytecode::OpCode::load_static : bytecode::OpCode::LLCL, 0,
                     0, cast_104->global ? cast_104->global_index : locals.at(cast_104->name)});
                return;
            }
            if (auto *null_value = dynamic_cast<NullExpr *>(&e)) {
                if (null_value->builtin_default) {
                    const auto &type = *null_value->explicit_type;
                    if (type.is_list()) {
                        out.code.push_back(typed_array(out, type.element_type(), 0));
                        return;
                    }
                    if (type.is_custom()) {
                        out.code.push_back(
                            {bytecode::OpCode::new_object, 0, 0, intern_string(type.name), 0});
                        return;
                    }
                    if (type == Type::floating) {
                        out.constants.emplace_back(0.0);
                    } else if (type == Type::boolean) {
                        out.constants.emplace_back(false);
                    } else if (type == Type::string) {
                        out.constants.emplace_back(std::string{});
                    } else {
                        out.constants.emplace_back(std::int64_t{0});
                    }
                    out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                        static_cast<std::uint32_t>(out.constants.size() - 1)});
                    return;
                }
                const auto key =
                    null_value->resolved_origin.empty()
                        ? null_value->resolved_symbol
                        : function_key(null_value->resolved_symbol, null_value->resolved_origin);
                emit_call(lookup_function(key), 0);
                return;
            }
            if (auto *list = dynamic_cast<ListExpr *>(&e)) {
                out.code.push_back(typed_array(out, list->element, 0));
                return;
            }
            if (auto *cast_106 = dynamic_cast<HandleExpr *>(&e)) {
                expr(*cast_106->value);
                out.code.push_back({bytecode::OpCode::make_array, 0, 0, 1});
                return;
            }
            if (auto *cast_107 = dynamic_cast<DerefExpr *>(&e)) {
                expr(*cast_107->value);
                out.constants.emplace_back(std::int64_t{0});
                out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                    static_cast<std::uint32_t>(out.constants.size() - 1)});
                out.code.push_back(
                    {bytecode::OpCode::load_index, 0, 0, 0, bytecode::handle_access});
                return;
            }
            if (auto *x = dynamic_cast<CallExpr *>(&e)) {
                if (x->name == "$unsigned_int" || x->name == "$unsigned_float") {
                    expr(*x->arguments.front());
                    out.code.push_back({bytecode::OpCode::checked_unsigned, 0, 0, 0,
                                        x->name == "$unsigned_float" ? 1u : 0u});
                    return;
                }
                if (x->name == "$interpolate" && x->arguments.at(0)->inferred == Type::string) {
                    expr(*x->arguments.front());
                    return;
                }
                if (x->constructs_space) {
                    auto temporary = static_cast<std::uint32_t>(locals.size());
                    locals["$object" + std::to_string(temporary)] = temporary;
                    emit_object(x->name, x->member_count);
                    out.code.push_back({bytecode::OpCode::SLCL, 0, 0, temporary});
                    std::uint32_t member_index{};
                    for (auto *member : physical_members(*spaces.at(x->name))) {
                        if (member->initializer) {
                            out.code.push_back({bytecode::OpCode::LLCL, 0, 0, temporary});
                            expr_for_target(*member->initializer, member->type);
                            out.code.push_back(
                                {bytecode::OpCode::store_member, 0, 0, member_index});
                            out.code.push_back({bytecode::OpCode::pop});
                        }
                        ++member_index;
                    }
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, temporary});
                    auto function_index = lookup_function(x->resolved_symbol);
                    auto *target = units.at(function_index);
                    for (std::size_t n = 0; n < x->arguments.size(); ++n)
                        expr_for_target(*x->arguments[n], target->parameters[n].type);
                    emit_call(function_index, static_cast<std::uint32_t>(x->arguments.size() + 1));
                    out.code.push_back({bytecode::OpCode::pop});
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, temporary});
                    return;
                }
                auto symbol = x->resolved_symbol.empty() ? x->name : x->resolved_symbol;
                auto key =
                    x->resolved_origin.empty() ? symbol : function_key(symbol, x->resolved_origin);
                auto function_index = lookup_function(key);
                auto *target = units.at(function_index);
                if (target->inline_function) {
                    inline_call(*target, x->arguments);
                    return;
                }
                for (std::size_t n = 0; n < x->arguments.size(); ++n)
                    expr_for_target(*x->arguments[n], target->parameters[n].type);
                out.code.push_back({bytecode::OpCode::call, 0, 0, function_index,
                                    static_cast<std::uint32_t>(x->arguments.size())});
                return;
            }
            if (auto *cast_108 = dynamic_cast<InitListExpr *>(&e)) {
                auto temporary = static_cast<std::uint32_t>(locals.size());
                locals["$object" + std::to_string(temporary)] = temporary;
                emit_object(cast_108->space_name, cast_108->member_count);
                out.code.push_back({bytecode::OpCode::SLCL, 0, 0, temporary});
                std::uint32_t member_index{};
                for (auto *member : physical_members(*spaces.at(cast_108->space_name))) {
                    if (member->initializer) {
                        out.code.push_back({bytecode::OpCode::LLCL, 0, 0, temporary});
                        expr_for_target(*member->initializer, member->type);
                        out.code.push_back({bytecode::OpCode::store_member, 0, 0, member_index});
                        out.code.push_back({bytecode::OpCode::pop});
                    }
                    ++member_index;
                }
                out.code.push_back({bytecode::OpCode::LLCL, 0, 0, temporary});
                auto function_index = lookup_function(cast_108->resolved_symbol);
                auto *target = units.at(function_index);
                for (std::size_t n = 0; n < cast_108->arguments.size(); ++n)
                    expr_for_target(*cast_108->arguments[n], target->parameters[n].type);
                emit_call(function_index,
                          static_cast<std::uint32_t>(cast_108->arguments.size() + 1));
                out.code.push_back({bytecode::OpCode::pop});
                out.code.push_back({bytecode::OpCode::LLCL, 0, 0, temporary});
                return;
            }
            if (auto *cast_109 = dynamic_cast<MethodCallExpr *>(&e)) {
                if (cast_109->resolved_symbol == "$array.size") {
                    expr(*cast_109->receiver);
                    out.code.push_back({bytecode::OpCode::array_size});
                    return;
                }
                if (cast_109->resolved_symbol == "$list.extend") {
                    const auto destination = temporary_slot();
                    const auto source = temporary_slot();
                    const auto length = temporary_slot();
                    const auto index = temporary_slot();
                    auto save = [&](std::uint32_t slot) {
                        out.code.push_back({bytecode::OpCode::SLCL, 0, 0, slot});
                    };
                    auto load = [&](std::uint32_t slot) {
                        out.code.push_back({bytecode::OpCode::LLCL, 0, 0, slot});
                    };
                    auto integer = [&](std::int64_t value) {
                        out.constants.emplace_back(value);
                        out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                            static_cast<std::uint32_t>(out.constants.size() - 1)});
                    };
                    expr(*cast_109->receiver);
                    save(destination);
                    expr(*cast_109->arguments.front());
                    save(source);
                    load(source);
                    out.code.push_back({bytecode::OpCode::array_size});
                    save(length);
                    integer(0);
                    save(index);
                    const auto begin = static_cast<std::uint32_t>(out.code.size());
                    load(index);
                    load(length);
                    out.code.push_back({bytecode::OpCode::less});
                    const auto branch = out.code.size();
                    out.code.push_back({bytecode::OpCode::BR});
                    out.code[branch].a = static_cast<std::uint32_t>(out.code.size());
                    load(destination);
                    load(source);
                    load(index);
                    out.code.push_back({bytecode::OpCode::load_index});
                    out.code.push_back({bytecode::OpCode::list_new});
                    out.code.push_back({bytecode::OpCode::pop});
                    load(index);
                    integer(1);
                    out.code.push_back({bytecode::OpCode::ADD});
                    save(index);
                    out.code.push_back({bytecode::OpCode::jump, 0, 0, begin});
                    out.code[branch].b = static_cast<std::uint32_t>(out.code.size());
                    load(destination);
                    out.code.push_back({bytecode::OpCode::array_size});
                    return;
                }
                if (cast_109->resolved_symbol == "$list.new") {
                    expr(*cast_109->receiver);
                    expr_for_target(*cast_109->arguments.front(),
                                    cast_109->receiver->inferred.element_type());
                    out.code.push_back({bytecode::OpCode::list_new});
                    return;
                }
                if (cast_109->resolved_symbol == "$list.delete") {
                    expr(*cast_109->receiver);
                    expr(*cast_109->arguments.front());
                    out.code.push_back({bytecode::OpCode::list_delete});
                    return;
                }
                if (cast_109->resolved_symbol == "$handle.agree") {
                    out.constants.emplace_back(std::monostate{});
                    out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                        static_cast<std::uint32_t>(out.constants.size() - 1)});
                    return;
                }
                if (cast_109->resolved_symbol == "$handle.free" ||
                    cast_109->resolved_symbol == "$handle.point") {
                    expr(*cast_109->receiver);
                    out.constants.emplace_back(std::int64_t{0});
                    out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                        static_cast<std::uint32_t>(out.constants.size() - 1)});
                    if (cast_109->resolved_symbol == "$handle.point")
                        expr(*cast_109->arguments.front());
                    else {
                        out.constants.emplace_back(std::monostate{});
                        out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                            static_cast<std::uint32_t>(out.constants.size() - 1)});
                    }
                    out.code.push_back({bytecode::OpCode::store_index, 0, 0, 0,
                                        cast_109->resolved_symbol == "$handle.free"
                                            ? bytecode::handle_release
                                            : bytecode::handle_repoint});
                    return;
                }
                if (cast_109->resolved_symbol == "$fhandle.call") {
                    out.minor = 4;
                    expr(*cast_109->receiver);
                    const auto &signature = cast_109->receiver->inferred.signature;
                    std::string codes;
                    for (std::size_t n = 0; n < cast_109->arguments.size(); ++n) {
                        expr_for_target(*cast_109->arguments[n], signature[n + 1]);
                        codes += type_code(signature[n + 1]);
                    }
                    codes += type_code(signature.front());
                    out.code.push_back({bytecode::OpCode::call_indirect, 0, 0, intern_string(codes),
                                        static_cast<std::uint32_t>(cast_109->arguments.size()),
                                        static_cast<std::uint32_t>(signature.front())});
                    return;
                }
                if (cast_109->resolved_symbol == "$str.init" ||
                    cast_109->resolved_symbol == "$str.init_int") {
                    auto *local = dynamic_cast<NameExpr *>(cast_109->receiver.get());
                    auto *member = dynamic_cast<MemberExpr *>(cast_109->receiver.get());
                    auto *index = dynamic_cast<IndexExpr *>(cast_109->receiver.get());
                    auto *deref = dynamic_cast<DerefExpr *>(cast_109->receiver.get());
                    if (deref) {
                        expr(*deref->value);
                        out.constants.emplace_back(std::int64_t{0});
                        out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                            static_cast<std::uint32_t>(out.constants.size() - 1)});
                    } else if (member)
                        expr(*member->value);
                    else if (index) {
                        expr(*index->value);
                        expr(*index->index);
                    }
                    expr(*cast_109->arguments.front());
                    if (cast_109->resolved_symbol == "$str.init_int")
                        emit_call(lookup_function(function_symbol("$str_int_str", {Type::integer},
                                                                  Type::string)),
                                  1);
                    if (local)
                        out.code.push_back({bytecode::OpCode::SLCL, 0,
                                            bytecode::local_store_keep_flag,
                                            locals.at(local->name)});
                    else if (member)
                        out.code.push_back(
                            {bytecode::OpCode::store_member, 0, 0, member->member_index});
                    else
                        out.code.push_back({bytecode::OpCode::store_index, 0, 0, 0,
                                            deref ? bytecode::handle_access : 0});
                    out.code.push_back({bytecode::OpCode::pop});
                    out.constants.push_back(std::int64_t{0});
                    out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                        static_cast<std::uint32_t>(out.constants.size() - 1)});
                    return;
                }
                auto function_index = lookup_function(cast_109->resolved_symbol);
                auto *target = units.at(function_index);
                if (target->inline_function) {
                    inline_call(*target, cast_109->arguments,
                                cast_109->static_call ? nullptr : cast_109->receiver.get());
                    return;
                }
                if (!cast_109->static_call)
                    expr(*cast_109->receiver);
                for (std::size_t n = 0; n < cast_109->arguments.size(); ++n)
                    expr_for_target(
                        *cast_109->arguments[n],
                        target
                            ->parameters[n + (target->owner.empty() && !cast_109->static_call ? 1u
                                                                                              : 0u)]
                            .type);
                out.code.push_back({bytecode::OpCode::call, 0, 0, function_index,
                                    static_cast<std::uint32_t>(cast_109->arguments.size() +
                                                               (cast_109->static_call ? 0 : 1))});
                return;
            }
            if (auto *array = dynamic_cast<ArrayLiteralExpr *>(&e)) {
                for (auto &value : array->values) {
                    expr(*value);
                }
                out.code.push_back(typed_array(out, array->inferred.element_type(),
                                               static_cast<std::uint32_t>(array->values.size())));
                return;
            }
            if (auto *slice = dynamic_cast<SliceExpr *>(&e)) {
                using O = bytecode::OpCode;
                const auto source = temporary_slot();
                const auto lower = temporary_slot();
                const auto upper = temporary_slot();
                const auto result = temporary_slot();
                const auto cursor = temporary_slot();
                expr(*slice->value);
                out.code.push_back({O::SLCL, 0, 0, source});
                expr(*slice->lower);
                out.code.push_back({O::SLCL, 0, 0, lower});
                expr(*slice->upper);
                out.code.push_back({O::SLCL, 0, 0, upper});
                for (const auto bound : {lower, upper}) {
                    out.code.push_back({O::LLCL, 0, 0, source});
                    out.code.push_back({O::LLCL, 0, 0, bound});
                    out.code.push_back({O::load_index});
                    out.code.push_back({O::pop});
                }
                out.code.push_back({O::LLCL, 0, 0, lower});
                out.code.push_back({O::LLCL, 0, 0, upper});
                out.code.push_back({O::greater});
                const auto range = out.code.size();
                out.code.push_back({O::BR, 0, 0, static_cast<std::uint32_t>(range + 1)});
                out.code.push_back({O::LLCL, 0, 0, source});
                out.constants.emplace_back(std::int64_t{-1});
                out.code.push_back(
                    {O::constant, 0, 0, static_cast<std::uint32_t>(out.constants.size() - 1)});
                out.code.push_back({O::load_index});
                out.code.push_back({O::pop});
                out.code[range].b = static_cast<std::uint32_t>(out.code.size());
                out.code.push_back(typed_array(out, e.inferred.element_type(), 0));
                out.code.push_back({O::SLCL, 0, 0, result});
                out.code.push_back({O::LLCL, 0, 0, lower});
                out.code.push_back({O::SLCL, 0, 0, cursor});
                const auto loop = static_cast<std::uint32_t>(out.code.size());
                out.code.push_back({O::LLCL, 0, 0, cursor});
                out.code.push_back({O::LLCL, 0, 0, upper});
                out.code.push_back({O::less_equal});
                const auto branch = out.code.size();
                out.code.push_back({O::BR, 0, 0, static_cast<std::uint32_t>(branch + 1)});
                out.code.push_back({O::LLCL, 0, 0, result});
                out.code.push_back({O::LLCL, 0, 0, source});
                out.code.push_back({O::LLCL, 0, 0, cursor});
                out.code.push_back({O::load_index});
                out.code.push_back({O::list_new});
                out.code.push_back({O::pop});
                out.code.push_back({O::LLCL, 0, 0, cursor});
                out.constants.emplace_back(std::int64_t{1});
                out.code.push_back(
                    {O::constant, 0, 0, static_cast<std::uint32_t>(out.constants.size() - 1)});
                out.code.push_back({O::ADD});
                out.code.push_back({O::SLCL, 0, 0, cursor});
                out.code.push_back({O::jump, 0, 0, loop});
                out.code[branch].b = static_cast<std::uint32_t>(out.code.size());
                out.code.push_back({O::LLCL, 0, 0, result});
                return;
            }
            if (auto *cast_111 = dynamic_cast<IndexExpr *>(&e)) {
                expr(*cast_111->value);
                expr(*cast_111->index);
                if (cast_111->overloaded)
                    emit_call(lookup_function(cast_111->resolved_symbol), 2);
                else
                    out.code.push_back({bytecode::OpCode::load_index});
                return;
            }
            if (auto *cast_112 = dynamic_cast<SizeExpr *>(&e)) {
                expr(*cast_112->value);
                out.code.push_back({bytecode::OpCode::array_size});
                return;
            }
            if (auto *member = dynamic_cast<MemberExpr *>(&e); member && member->caught_message) {
                out.code.push_back({bytecode::OpCode::LLCL, 0, 0, caught_message_slot.value()});
                return;
            }
            if (auto *cast_113 = dynamic_cast<MemberExpr *>(&e)) {
                if (cast_113->container_type) {
                    expr(*cast_113->value);
                    out.code.push_back({bytecode::OpCode::container_type});
                } else if (cast_113->static_member)
                    out.code.push_back(
                        {bytecode::OpCode::load_static, 0, 0, cast_113->member_index});
                else {
                    expr(*cast_113->value);
                    out.code.push_back(
                        {bytecode::OpCode::load_member, 0, 0, cast_113->member_index});
                }
                return;
            }
            auto *cast_114 = dynamic_cast<BinaryExpr *>(&e);
            if (cast_114->none_test) {
                auto &value = dynamic_cast<NoneExpr *>(cast_114->left.get()) ? cast_114->right
                                                                             : cast_114->left;
                expr(*value);
                out.code.push_back({bytecode::OpCode::load_member, 0, 0, 0});
                out.constants.emplace_back(cast_114->op == "!=");
                out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                    static_cast<std::uint32_t>(out.constants.size() - 1)});
                out.code.push_back({bytecode::OpCode::equal});
                return;
            }
            if (cast_114->nullable_equality) {
                // Evaluate each operand once, before testing either presence bit.
                std::array<std::uint32_t, 2> slots{};
                std::array<ExprPtr *, 2> operands{&cast_114->left, &cast_114->right};
                std::vector<std::pair<ExprPtr *, ExprPtr>> saved;
                for (std::size_t index = 0; index < 2; ++index) {
                    auto *read = dynamic_cast<NullableReadExpr *>(operands[index]->get());
                    auto &value = read ? read->value : *operands[index];
                    const auto type = read ? value->inferred : Type::nullable(value->inferred);
                    expr_for_target(*value, type);
                    slots[index] = temporary_slot();
                    out.code.push_back({bytecode::OpCode::SLCL, 0, 0, slots[index]});
                    auto name = std::make_unique<NameExpr>();
                    name->name = "$update" + std::to_string(slots[index]);
                    name->inferred = type;
                    saved.emplace_back(&value, std::move(value));
                    if (read)
                        value = std::move(name);
                    else {
                        auto checked = std::make_unique<NullableReadExpr>();
                        checked->inferred = type.element_type();
                        checked->value = std::move(name);
                        value = std::move(checked);
                    }
                }
                auto presence = [&](std::size_t index) {
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, slots[index]});
                    out.code.push_back({bytecode::OpCode::load_member, 0, 0, 0});
                };
                presence(0);
                presence(1);
                out.code.push_back({bytecode::OpCode::equal});
                const auto same = out.code.size();
                out.code.push_back({bytecode::OpCode::BR});
                out.code[same].a = static_cast<std::uint32_t>(out.code.size());
                presence(0);
                const auto present = out.code.size();
                out.code.push_back({bytecode::OpCode::BR});
                out.code[present].a = static_cast<std::uint32_t>(out.code.size());
                cast_114->nullable_equality = false;
                expr(e);
                cast_114->nullable_equality = true;
                const auto end_value = out.code.size();
                out.code.push_back({bytecode::OpCode::jump});
                out.code[present].b = static_cast<std::uint32_t>(out.code.size());
                out.constants.emplace_back(cast_114->op == "==");
                out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                    static_cast<std::uint32_t>(out.constants.size() - 1)});
                const auto end_empty = out.code.size();
                out.code.push_back({bytecode::OpCode::jump});
                out.code[same].b = static_cast<std::uint32_t>(out.code.size());
                out.constants.emplace_back(cast_114->op == "!=");
                out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                    static_cast<std::uint32_t>(out.constants.size() - 1)});
                const auto end = static_cast<std::uint32_t>(out.code.size());
                out.code.push_back({bytecode::OpCode::nop});
                out.code[end_value].a = end;
                out.code[end_empty].a = end;
                for (auto &entry : saved)
                    *entry.first = std::move(entry.second);
                return;
            }
            if (cast_114->overloaded) {
                if (is_unary_expression(cast_114->op)) {
                    expr(*cast_114->left);
                    emit_call(lookup_function(cast_114->resolved_symbol), 1);
                    return;
                }
                if (cast_114->receiver_right &&
                    (cast_114->op == "and" || cast_114->op == "or" ||
                     detail::is_bitwise(cast_114->op) || is_shift(cast_114->op))) {
                    expr(*cast_114->left);
                    const auto left_slot = temporary_slot();
                    out.code.push_back({bytecode::OpCode::SLCL, 0, 0, left_slot});
                    expr(*cast_114->right);
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, left_slot});
                } else {
                    expr(cast_114->receiver_right ? *cast_114->right : *cast_114->left);
                    expr(cast_114->receiver_right ? *cast_114->left : *cast_114->right);
                }
                emit_call(lookup_function(cast_114->resolved_symbol), 2);
                return;
            }
            if (cast_114->op == "()") {
                expr(*cast_114->left);
                return;
            }
            if (cast_114->op == "u+" || cast_114->op == "u-") {
                expr(*cast_114->left);
                if (cast_114->op == "u-")
                    out.code.push_back({bytecode::OpCode::negate});
                return;
            }
            if (is_shift(cast_114->op)) {
                expr(*cast_114->left);
                expr(*cast_114->right);
                out.code.push_back(
                    {cast_114->op == "<<" ? bytecode::OpCode::SHL : bytecode::OpCode::SHR, 0,
                     shift_kind(cast_114->left->inferred)});
                return;
            }
            if (cast_114->op == "!") {
                expr(*cast_114->left);
                const auto flags = cast_114->left->inferred == Type::byte
                                       ? bytecode::bitnot_byte_flag
                                       : std::uint8_t{0};
                out.code.push_back({bytecode::OpCode::BITNOT, 0, flags});
                return;
            }
            if (cast_114->op == "not") {
                expr(*cast_114->left);
                out.constants.emplace_back(false);
                out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                    static_cast<std::uint32_t>(out.constants.size() - 1)});
                out.code.push_back({bytecode::OpCode::equal});
                return;
            }
            if (cast_114->op == "and") {
                expr(*cast_114->left);
                auto branch = out.code.size();
                out.code.push_back(
                    {bytecode::OpCode::BR, 0, 0, static_cast<std::uint32_t>(branch + 1)});
                expr(*cast_114->right);
                auto end_jump = out.code.size();
                out.code.push_back({bytecode::OpCode::jump});
                out.code[branch].b = static_cast<std::uint32_t>(out.code.size());
                out.constants.emplace_back(false);
                out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                    static_cast<std::uint32_t>(out.constants.size() - 1)});
                out.code.push_back({bytecode::OpCode::nop});
                out.code[end_jump].a = static_cast<std::uint32_t>(out.code.size() - 1);
                return;
            }
            if (cast_114->op == "or") {
                expr(*cast_114->left);
                auto branch = out.code.size();
                out.code.push_back(
                    {bytecode::OpCode::BR, 0, 0, static_cast<std::uint32_t>(branch + 1)});
                out.constants.emplace_back(true);
                out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                    static_cast<std::uint32_t>(out.constants.size() - 1)});
                auto end_jump = out.code.size();
                out.code.push_back({bytecode::OpCode::jump});
                out.code[branch].b = static_cast<std::uint32_t>(out.code.size());
                expr(*cast_114->right);
                out.code.push_back({bytecode::OpCode::nop});
                out.code[end_jump].a = static_cast<std::uint32_t>(out.code.size() - 1);
                return;
            }
            expr(*cast_114->left);
            expr(*cast_114->right);
            if (e.inferred.is_unsigned_numeric()) {
                emit_unsigned_binary(*cast_114);
                return;
            }
            if (cast_114->op == "-") {
                out.code.push_back({bytecode::OpCode::negate});
                out.code.push_back({bytecode::OpCode::ADD});
                return;
            }
            static const std::unordered_map<std::string, bytecode::OpCode> ops{
                {"+", bytecode::OpCode::ADD},           {"*", bytecode::OpCode::multiply},
                {"/", bytecode::OpCode::divide},        {"%", bytecode::OpCode::modulo},
                {"<<", bytecode::OpCode::SHL},          {">>", bytecode::OpCode::SHR},
                {"&", bytecode::OpCode::BITAND},        {"|", bytecode::OpCode::BITOR},
                {"^", bytecode::OpCode::BITXOR},        {"==", bytecode::OpCode::equal},
                {"!=", bytecode::OpCode::not_equal},    {"<", bytecode::OpCode::less},
                {">", bytecode::OpCode::greater},       {"<=", bytecode::OpCode::less_equal},
                {"=<", bytecode::OpCode::less_equal},   {">=", bytecode::OpCode::greater_equal},
                {"=>", bytecode::OpCode::greater_equal}};
            out.code.push_back({ops.at(cast_114->op)});
        };
        expr_for_target = [&](Expr &e, const Type &target) {
            if (target.is_nullable() && !e.inferred.is_nullable()) {
                const bool none = dynamic_cast<NoneExpr *>(&e) != nullptr;
                const auto payload = temporary_slot();
                if (!none) {
                    expr(e);
                    out.code.push_back({bytecode::OpCode::SLCL, 0, 0, payload});
                }
                const auto box = temporary_slot();
                out.code.push_back(
                    {bytecode::OpCode::new_object, 0, 0, intern_string(type_code(target)), 2});
                out.code.push_back({bytecode::OpCode::SLCL, 0, 0, box});
                out.code.push_back({bytecode::OpCode::LLCL, 0, 0, box});
                out.constants.emplace_back(!none);
                out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                    static_cast<std::uint32_t>(out.constants.size() - 1)});
                out.code.push_back({bytecode::OpCode::store_member, 0, 0, 0});
                out.code.push_back({bytecode::OpCode::pop});
                out.code.push_back({bytecode::OpCode::LLCL, 0, 0, box});
                if (!none)
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, payload});
                else {
                    // A typed placeholder keeps native member inference independent of None.
                    auto base = target.element_type();
                    if (base.is_custom() || base.is_container())
                        out.code.push_back(
                            {bytecode::OpCode::new_object, 0, 0, intern_string(base.name), 0});
                    else if (base.is_fhandle())
                        out.code.push_back({bytecode::OpCode::function_ref, 0, 0, 0});
                    else if (base.is_array())
                        out.code.push_back(typed_array(out, base.element_type(), 0));
                    else {
                        if (base.kind == TypeKind::floating)
                            out.constants.emplace_back(0.0);
                        else if (base == Type::boolean)
                            out.constants.emplace_back(false);
                        else if (base == Type::string)
                            out.constants.emplace_back(std::string{});
                        else
                            out.constants.emplace_back(std::int64_t{0});
                        out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                            static_cast<std::uint32_t>(out.constants.size() - 1)});
                    }
                }
                out.code.push_back({bytecode::OpCode::store_member, 0, 0, 1});
                out.code.push_back({bytecode::OpCode::pop});
                out.code.push_back({bytecode::OpCode::LLCL, 0, 0, box});
                return;
            }
            expr(e);
            if (target.is_container() && !e.inferred.is_container())
                out.code.push_back(
                    {bytecode::OpCode::make_container, 0, 0, intern_string(e.inferred.display())});
        };
        std::function<void(Expr &, std::uint32_t, const Type &)> expr_to_local =
            [&](Expr &e, std::uint32_t target, const Type &target_type) {
                if ((target_type.is_nullable() && !e.inferred.is_nullable()) ||
                    (target_type.is_container() && !e.inferred.is_container())) {
                    expr_for_target(e, target_type);
                    out.code.push_back({bytecode::OpCode::SLCL, 0, 0, target});
                    return;
                }
                if (target < 16 && !e.inferred.is_unsigned_numeric()) {
                    if (auto *null_value = dynamic_cast<NullExpr *>(&e);
                        null_value && !null_value->builtin_default) {
                        auto key = null_value->resolved_origin.empty()
                                       ? null_value->resolved_symbol
                                       : function_key(null_value->resolved_symbol,
                                                      null_value->resolved_origin);
                        if (units.at(lookup_function(key))->inline_function) {
                            expr(e);
                            out.code.push_back({bytecode::OpCode::SLCL, 0, 0, target});
                        } else {
                            out.code.push_back(
                                {bytecode::OpCode::LCALL, 0, 0, lookup_function(key), 0, target});
                        }
                        return;
                    }
                    if (auto *cast_116 = dynamic_cast<CallExpr *>(&e);
                        cast_116 && !cast_116->constructs_space) {
                        auto symbol = cast_116->resolved_symbol.empty() ? cast_116->name
                                                                        : cast_116->resolved_symbol;
                        auto key = cast_116->resolved_origin.empty()
                                       ? symbol
                                       : function_key(symbol, cast_116->resolved_origin);
                        auto function_index = lookup_function(key);
                        auto *callee = units.at(function_index);
                        if (!callee->inline_function &&
                            std::none_of(callee->parameters.begin(), callee->parameters.end(),
                                         [](const Parameter &p) {
                                             return p.type.is_container() || p.type.is_nullable();
                                         })) {
                            for (auto &argument : cast_116->arguments)
                                expr(*argument);
                            out.code.push_back(
                                {bytecode::OpCode::LCALL, 0, 0, function_index,
                                 static_cast<std::uint32_t>(cast_116->arguments.size()), target});
                            return;
                        }
                    }
                    if (auto *cast_117 = dynamic_cast<MethodCallExpr *>(&e);
                        cast_117 && !cast_117->resolved_symbol.starts_with("$")) {
                        auto function_index = lookup_function(cast_117->resolved_symbol);
                        auto *callee = units.at(function_index);
                        if (!callee->inline_function &&
                            std::none_of(callee->parameters.begin(), callee->parameters.end(),
                                         [](const Parameter &p) {
                                             return p.type.is_container() || p.type.is_nullable();
                                         })) {
                            if (!cast_117->static_call)
                                expr(*cast_117->receiver);
                            for (auto &argument : cast_117->arguments)
                                expr(*argument);
                            out.code.push_back(
                                {bytecode::OpCode::LCALL, 0, 0, function_index,
                                 static_cast<std::uint32_t>(cast_117->arguments.size() +
                                                            (cast_117->static_call ? 0 : 1)),
                                 target});
                            return;
                        }
                    }
                    if (auto *x = dynamic_cast<BinaryExpr *>(&e)) {
                        if (x->overloaded) {
                            if (units.at(lookup_function(x->resolved_symbol))->inline_function ||
                                is_unary_expression(x->op) || x->op == "and" || x->op == "or" ||
                                detail::is_bitwise(x->op) || is_shift(x->op)) {
                                expr(e);
                                out.code.push_back({bytecode::OpCode::SLCL, 0, 0, target});
                                return;
                            }
                            expr(x->receiver_right ? *x->right : *x->left);
                            expr(x->receiver_right ? *x->left : *x->right);
                            out.code.push_back({bytecode::OpCode::LCALL, 0, 0,
                                                lookup_function(x->resolved_symbol), 2, target});
                            return;
                        }
                        if (x->left->inferred.is_unsigned_numeric() ||
                            x->right->inferred.is_unsigned_numeric()) {
                            expr(e);
                            out.code.push_back({bytecode::OpCode::SLCL, 0, 0, target});
                            return;
                        }
                        auto *left = dynamic_cast<NameExpr *>(x->left.get());
                        auto *right = dynamic_cast<NameExpr *>(x->right.get());
                        if (x->op == "u-" && left && !left->global && locals.at(left->name) < 16) {
                            out.code.push_back(
                                {bytecode::OpCode::LNEG, 0, 0, locals.at(left->name), 0, target});
                            return;
                        }
                        if (x->op == "!" && left && !left->global && locals.at(left->name) < 16) {
                            const auto flags = x->left->inferred == Type::byte
                                                   ? bytecode::bitnot_byte_flag
                                                   : std::uint8_t{0};
                            out.code.push_back({bytecode::OpCode::LBITNOT, 0, flags,
                                                locals.at(left->name), 0, target});
                            return;
                        }
                        if (left && right && !left->global && !right->global &&
                            locals.at(left->name) < 16 && locals.at(right->name) < 16) {
                            static const std::unordered_map<std::string, bytecode::OpCode> ops{
                                {"+", bytecode::OpCode::LADD},   {"-", bytecode::OpCode::LSUB},
                                {"*", bytecode::OpCode::LMUL},   {"/", bytecode::OpCode::LDIV},
                                {"%", bytecode::OpCode::LMOD},   {"<<", bytecode::OpCode::LSHL},
                                {">>", bytecode::OpCode::LSHR},  {"&", bytecode::OpCode::LBITAND},
                                {"|", bytecode::OpCode::LBITOR}, {"^", bytecode::OpCode::LBITXOR},
                                {"==", bytecode::OpCode::LEQ},   {"!=", bytecode::OpCode::LNE},
                                {"<", bytecode::OpCode::LLT},    {"<=", bytecode::OpCode::LLE},
                                {"=<", bytecode::OpCode::LLE},   {">", bytecode::OpCode::LGT},
                                {">=", bytecode::OpCode::LGE},   {"=>", bytecode::OpCode::LGE},
                                {"and", bytecode::OpCode::LAND}, {"or", bytecode::OpCode::LOR}};
                            if (auto found = ops.find(x->op); found != ops.end()) {
                                out.code.push_back({found->second, 0,
                                                    is_shift(x->op) ? shift_kind(x->left->inferred)
                                                                    : std::uint8_t{0},
                                                    locals.at(left->name), locals.at(right->name),
                                                    target});
                                return;
                            }
                        }
                        if (x->op == "-") {
                            auto *zero = dynamic_cast<LiteralExpr *>(x->left.get());
                            if (zero && std::holds_alternative<std::int64_t>(zero->value) &&
                                std::get<std::int64_t>(zero->value) == 0 && right &&
                                !right->global && locals.at(right->name) < 16) {
                                out.code.push_back({bytecode::OpCode::LNEG, 0, 0,
                                                    locals.at(right->name), 0, target});
                                return;
                            }
                        }
                    }
                }
                expr(e);
                out.code.push_back({bytecode::OpCode::SLCL, 0, 0, target});
            };

        struct Control {
            std::vector<std::size_t> breaks;
            std::optional<std::uint32_t> continue_target;
        };

        std::vector<Control> controls;
        auto patch_breaks = [&](Control &control, std::uint32_t target) {
            for (auto position : control.breaks)
                out.code[position].a = target;
        };
        const auto terminates = [](bytecode::OpCode opcode) {
            return opcode == bytecode::OpCode::RET || opcode == bytecode::OpCode::throw_value ||
                   opcode == bytecode::OpCode::jump;
        };
        stmts = [&](std::vector<StmtPtr> &body) {
            for (auto &s : body) {
                struct DebugScope {
                    bytecode::Program &program;
                    const FunctionAst &function;
                    const Statement &statement;
                    std::uint32_t begin;
                    std::size_t &depth;
                    bool enabled;
                    DebugScope(bytecode::Program &p, const FunctionAst &fn, const Statement &st,
                               std::uint32_t pc, std::size_t &d)
                        : program(p), function(fn), statement(st), begin(pc), depth(d),
                          enabled(d > 0 ||
                                  std::any_of(fn.annotations.begin(), fn.annotations.end(),
                                              [](const Annotation &a) {
                                                  return a.name == "debug";
                                              }) ||
                                  std::any_of(st.annotations.begin(), st.annotations.end(),
                                              [](const Annotation &a) {
                                                  return a.name == "debug";
                                              })) {
                        if (enabled)
                            ++depth;
                    }
                    ~DebugScope() {
                        if (enabled)
                            --depth;
                        std::string tags;
                        for (const auto &a : statement.annotations) {
                            tags += "@" + a.name +
                                    (a.argument.empty() ? "" : "(" + a.argument + ")") + " ";
                            program.strings.push_back("@axiom.block|" +
                                                      ast_function_symbol(function) + "|" + a.name +
                                                      "|" + std::to_string(statement.line));
                        }
                        if (enabled)
                            program.debug_records.push_back(
                                {function.source_path, ast_function_symbol(function), tags,
                                 statement.line, statement.column, begin,
                                 static_cast<std::uint32_t>(program.code.size())});
                    }
                } debug_scope{out, inline_stack.empty() ? f : *inline_stack.back(), *s,
                              static_cast<std::uint32_t>(out.code.size()), debug_depth};
                if (auto *variable = dynamic_cast<VariableStmt *>(s.get())) {
                    if (variable->managed)
                        out.flags |= bytecode::managed_heap_flag;
                    const auto found = locals.find(variable->name);
                    const auto slot = found == locals.end()
                                          ? static_cast<std::uint32_t>(locals.size())
                                          : found->second;
                    locals[variable->name] = slot;
                    if (inline_stack.empty())
                        describe_local(variable->name, variable->type.display(), variable->line, slot);
                    if (variable->initializer) {
                        expr_to_local(*variable->initializer, slot, variable->type);
                    } else if (variable->type.is_list()) {
                        out.code.push_back(typed_array(out, variable->type.element_type(), 0));
                        out.code.push_back({bytecode::OpCode::SLCL, 0, 0, slot});
                    } else if (variable->type.kind == TypeKind::array && variable->type.length) {
                        out.constants.emplace_back(std::monostate{});
                        const auto empty = static_cast<std::uint32_t>(out.constants.size() - 1);
                        for (std::uint32_t index = 0; index < *variable->type.length; ++index) {
                            out.code.push_back({bytecode::OpCode::constant, 0, 0, empty});
                        }
                        out.code.push_back(typed_array(out, variable->type.element_type(),
                                                       *variable->type.length));
                        out.code.push_back({bytecode::OpCode::SLCL, 0, 0, slot});
                    }
                } else if (auto *assembly = dynamic_cast<AsmStmt *>(s.get())) {
                    std::map<std::string, bytecode::AssemblyLocal> bindings;
                    // Semantic checking has already rejected const writes and non-scalar access.
                    // Obtain final slots here: inline expansion and temporaries can change them.
                    for (const auto &name : assembly->referenced_locals) {
                        const auto slot = locals.at(name);
                        bindings.emplace(name, bytecode::AssemblyLocal{slot, false, true, true});
                    }
                    // Preserve each binding's declared int/bool type from semantic analysis.
                    for (auto &[name, binding] : bindings)
                        binding.boolean = std::find(assembly->boolean_locals.begin(),
                                                    assembly->boolean_locals.end(),
                                                    name) != assembly->boolean_locals.end();
                    bytecode::AssemblyBlock block;
                    try {
                        block = bytecode::assemble_block(assembly->source, bindings);
                    } catch (const bytecode::FormatError &error) {
                        throw SourceError(error.what(), s->line, s->column);
                    }
                    const auto offset = static_cast<std::uint32_t>(out.code.size());
                    const auto constant_offset = static_cast<std::uint32_t>(out.constants.size());
                    out.constants.insert(out.constants.end(), block.constants.begin(),
                                         block.constants.end());
                    for (auto instruction : block.code) {
                        if (instruction.opcode == bytecode::OpCode::constant)
                            instruction.a += constant_offset;
                        else if (instruction.opcode == bytecode::OpCode::jump)
                            instruction.a += offset;
                        else if (instruction.opcode == bytecode::OpCode::BR) {
                            instruction.a += offset;
                            instruction.b += offset;
                        } else if (instruction.opcode == bytecode::OpCode::LIFJUMP) {
                            instruction.b += offset;
                            instruction.c += offset;
                        }
                        out.code.push_back(instruction);
                    }
                } else if (auto *cast_119 = dynamic_cast<FreeStmt *>(s.get()))
                    out.code.push_back(
                        {bytecode::OpCode::free_local, 0, 0, locals.at(cast_119->name)});
                else if (auto *x = dynamic_cast<AssignStmt *>(s.get())) {
                    if (auto *name = dynamic_cast<NameExpr *>(x->target.get()))
                        expr_to_local(*x->value, locals.at(name->name), name->inferred);
                    else if (auto *deref = dynamic_cast<DerefExpr *>(x->target.get())) {
                        expr(*deref->value);
                        out.constants.emplace_back(std::int64_t{0});
                        out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                            static_cast<std::uint32_t>(out.constants.size() - 1)});
                        expr(*x->value);
                        out.code.push_back(
                            {bytecode::OpCode::store_index, 0, 0, 0, bytecode::handle_access});
                        out.code.push_back({bytecode::OpCode::pop});
                    } else if (auto *member = dynamic_cast<MemberExpr *>(x->target.get())) {
                        if (member->static_member) {
                            expr_for_target(*x->value, member->inferred);
                            out.code.push_back(
                                {bytecode::OpCode::store_static, 0, 0, member->member_index});
                        } else {
                            expr(*member->value);
                            expr_for_target(*x->value, member->inferred);
                            out.code.push_back(
                                {bytecode::OpCode::store_member, 0, 0, member->member_index});
                        }
                        out.code.push_back({bytecode::OpCode::pop});
                    } else if (auto *index = dynamic_cast<IndexExpr *>(x->target.get())) {
                        expr(*index->value);
                        expr(*index->index);
                        expr_for_target(*x->value, index->inferred);
                        out.code.push_back({bytecode::OpCode::store_index});
                        out.code.push_back({bytecode::OpCode::pop});
                    }
                } else if (auto *cast_120 = dynamic_cast<ReturnStmt *>(s.get())) {
                    if (!inline_returns.empty()) {
                        const auto result = inline_returns.back().result;
                        const auto slot = inline_returns.back().slot;
                        if (cast_120->value)
                            expr_for_target(*cast_120->value, result);
                        else {
                            out.constants.emplace_back(std::monostate{});
                            out.code.push_back(
                                {bytecode::OpCode::constant, 0, 0,
                                 static_cast<std::uint32_t>(out.constants.size() - 1)});
                        }
                        if (result != Type::void_type)
                            out.code.push_back({bytecode::OpCode::SLCL, 0, 0, slot});
                        else
                            out.code.push_back({bytecode::OpCode::pop});
                        for (std::size_t index = 0; index < active_tries; ++index)
                            out.code.push_back({bytecode::OpCode::try_end});
                        inline_returns.back().exits.push_back(out.code.size());
                        out.code.push_back({bytecode::OpCode::jump});
                    } else if (cast_120->value) {
                        expr_for_target(*cast_120->value, f.result);
                        out.code.push_back({bytecode::OpCode::RET, 0, 0, 1});
                    } else
                        out.code.push_back({bytecode::OpCode::RET});
                } else if (auto *cast_121 = dynamic_cast<ThrowStmt *>(s.get())) {
                    expr(*cast_121->value);
                    out.code.push_back({bytecode::OpCode::throw_value});
                } else if (auto *attempt = dynamic_cast<TryStmt *>(s.get())) {
                    std::vector<std::size_t> handlers, exits;
                    for (const auto &clause : attempt->catches) {
                        const auto slot = static_cast<std::uint32_t>(locals.size());
                        locals["$catch" + std::to_string(slot)] = slot;
                        const auto filter =
                            clause.error_type ? intern_string(clause.error_type->name) : UINT32_MAX;
                        const auto flags = static_cast<std::uint8_t>(
                            bytecode::typed_catch_flag |
                            (handlers.empty() ? bytecode::catch_group_first_flag : 0));
                        handlers.push_back(out.code.size());
                        out.code.push_back(
                            {bytecode::OpCode::try_begin, 0, flags, 0, filter, slot});
                    }
                    ++active_tries;
                    stmts(attempt->body);
                    --active_tries;
                    out.code.push_back({bytecode::OpCode::try_end});
                    exits.push_back(out.code.size());
                    out.code.push_back({bytecode::OpCode::jump});
                    const auto outer_message_slot = caught_message_slot;
                    for (std::size_t index = 0; index < attempt->catches.size(); ++index) {
                        out.code[handlers[index]].a = static_cast<std::uint32_t>(out.code.size());
                        caught_message_slot = out.code[handlers[index]].c;
                        stmts(attempt->catches[index].body);
                        exits.push_back(out.code.size());
                        out.code.push_back({bytecode::OpCode::jump});
                    }
                    caught_message_slot = outer_message_slot;
                    const auto end = static_cast<std::uint32_t>(out.code.size());
                    out.code.push_back({bytecode::OpCode::nop});
                    for (const auto position : exits) {
                        out.code[position].a = end;
                    }
                } else if (auto *cast_123 = dynamic_cast<ExprStmt *>(s.get())) {
                    expr(*cast_123->value);
                    out.code.push_back({bytecode::OpCode::pop});
                } else if (auto *conditional = dynamic_cast<IfStmt *>(s.get());
                           conditional && std::any_of(s->annotations.begin(), s->annotations.end(),
                                                      [](const Annotation &a) {
                                                          return a.name == "unlike";
                                                      })) {
                    expr(*conditional->condition);
                    auto branch = out.code.size();
                    out.code.push_back(
                        {bytecode::OpCode::BR, 0, 0, 0, static_cast<std::uint32_t>(branch + 1)});
                    stmts(conditional->else_body);
                    std::optional<std::size_t> exit;
                    if (out.code.empty() || !terminates(out.code.back().opcode)) {
                        exit = out.code.size();
                        out.code.push_back({bytecode::OpCode::jump});
                    }
                    out.code[branch].a = static_cast<std::uint32_t>(out.code.size());
                    stmts(conditional->then_body);
                    out.code.push_back({bytecode::OpCode::nop});
                    if (exit)
                        out.code[*exit].a = static_cast<std::uint32_t>(out.code.size() - 1);
                } else if (auto *cast_124 = dynamic_cast<IfStmt *>(s.get())) {
                    auto *condition = dynamic_cast<NameExpr *>(cast_124->condition.get());
                    auto branch = out.code.size();
                    if (condition && !condition->global && locals.at(condition->name) < 16)
                        out.code.push_back({bytecode::OpCode::LIFJUMP, 0, 0,
                                            locals.at(condition->name),
                                            static_cast<std::uint32_t>(branch + 1)});
                    else {
                        expr(*cast_124->condition);
                        branch = out.code.size();
                        out.code.push_back(
                            {bytecode::OpCode::BR, 0, 0, static_cast<std::uint32_t>(branch + 1)});
                    }
                    stmts(cast_124->then_body);
                    std::optional<std::size_t> je;
                    if (out.code.empty() || !terminates(out.code.back().opcode)) {
                        je = out.code.size();
                        out.code.push_back({bytecode::OpCode::jump});
                    }
                    if (out.code[branch].opcode == bytecode::OpCode::LIFJUMP)
                        out.code[branch].c = static_cast<std::uint32_t>(out.code.size());
                    else
                        out.code[branch].b = static_cast<std::uint32_t>(out.code.size());
                    stmts(cast_124->else_body);
                    out.code.push_back({bytecode::OpCode::nop});
                    if (je)
                        out.code[*je].a = static_cast<std::uint32_t>(out.code.size() - 1);
                } else if (auto *cast_125 = dynamic_cast<WhileStmt *>(s.get())) {
                    auto begin = static_cast<std::uint32_t>(out.code.size());
                    auto *condition = dynamic_cast<NameExpr *>(cast_125->condition.get());
                    auto branch = out.code.size();
                    if (condition && !condition->global && locals.at(condition->name) < 16)
                        out.code.push_back({bytecode::OpCode::LIFJUMP, 0, 0,
                                            locals.at(condition->name),
                                            static_cast<std::uint32_t>(branch + 1)});
                    else {
                        expr(*cast_125->condition);
                        branch = out.code.size();
                        out.code.push_back(
                            {bytecode::OpCode::BR, 0, 0, static_cast<std::uint32_t>(branch + 1)});
                    }
                    controls.push_back({{}, begin});
                    stmts(cast_125->body);
                    if (out.code.empty() || !terminates(out.code.back().opcode))
                        out.code.push_back({bytecode::OpCode::jump, 0, 0, begin});
                    out.code.push_back({bytecode::OpCode::nop});
                    auto target = static_cast<std::uint32_t>(out.code.size() - 1);
                    if (out.code[branch].opcode == bytecode::OpCode::LIFJUMP)
                        out.code[branch].c = target;
                    else
                        out.code[branch].b = target;
                    patch_breaks(controls.back(), target);
                    controls.pop_back();
                } else if (auto *cast_126 = dynamic_cast<LoopStmt *>(s.get())) {
                    auto begin = static_cast<std::uint32_t>(out.code.size());
                    controls.push_back({{}, begin});
                    stmts(cast_126->body);
                    if (out.code.empty() || !terminates(out.code.back().opcode))
                        out.code.push_back({bytecode::OpCode::jump, 0, 0, begin});
                    out.code.push_back({bytecode::OpCode::nop});
                    auto target = static_cast<std::uint32_t>(out.code.size() - 1);
                    patch_breaks(controls.back(), target);
                    controls.pop_back();
                } else if (dynamic_cast<BreakStmt *>(s.get())) {
                    auto position = out.code.size();
                    out.code.push_back({bytecode::OpCode::jump});
                    controls.back().breaks.push_back(position);
                } else if (dynamic_cast<ContinueStmt *>(s.get())) {
                    auto it =
                        std::find_if(controls.rbegin(), controls.rend(), [](const Control &c) {
                            return c.continue_target.has_value();
                        });
                    out.code.push_back({bytecode::OpCode::jump, 0, 0, it->continue_target.value()});
                } else if (auto *cast_127 = dynamic_cast<SwitchStmt *>(s.get())) {
                    auto slot = static_cast<std::uint32_t>(locals.size());
                    locals["$switch" + std::to_string(slot)] = slot;
                    expr(*cast_127->value);
                    out.code.push_back({bytecode::OpCode::SLCL, 0, 0, slot});
                    controls.push_back({{}, std::nullopt});
                    std::vector<std::size_t> end_jumps;
                    for (auto &item : cast_127->cases) {
                        out.code.push_back({bytecode::OpCode::LLCL, 0, 0, slot});
                        expr(*item.value);
                        if (!cast_127->equality_symbol.empty())
                            emit_call(lookup_function(cast_127->equality_symbol), 2);
                        else
                            out.code.push_back({bytecode::OpCode::equal});
                        auto branch = out.code.size();
                        out.code.push_back(
                            {bytecode::OpCode::BR, 0, 0, static_cast<std::uint32_t>(branch + 1)});
                        stmts(item.body);
                        if (out.code.empty() || !terminates(out.code.back().opcode)) {
                            end_jumps.push_back(out.code.size());
                            out.code.push_back({bytecode::OpCode::jump});
                        }
                        out.code[branch].b = static_cast<std::uint32_t>(out.code.size());
                    }
                    stmts(cast_127->default_body);
                    out.code.push_back({bytecode::OpCode::nop});
                    auto target = static_cast<std::uint32_t>(out.code.size() - 1);
                    for (auto position : end_jumps)
                        out.code[position].a = target;
                    patch_breaks(controls.back(), target);
                    controls.pop_back();
                }
            }
        };
        for (auto &global : module.globals) {
            expr_for_target(*global.initializer, global.type);
            out.code.push_back({bytecode::OpCode::store_static, 0, 0, global.slot});
            out.code.push_back({bytecode::OpCode::pop});
        }
        if (f.name == "main" && f.owner.empty())
            for (auto &space : module.spaces)
                for (auto &member : space.members)
                    if (member.visibility == Visibility::static_access && member.initializer) {
                        expr_for_target(*member.initializer, member.type);
                        out.code.push_back({bytecode::OpCode::store_static, 0, 0,
                                            static_slots.at(space.name + "." + member.name)});
                        out.code.push_back({bytecode::OpCode::pop});
                    }
        stmts(f.body);
        if (f.result == Type::void_type &&
            (out.code.size() == start || out.code.back().opcode != bytecode::OpCode::RET))
            out.code.push_back({bytecode::OpCode::RET});
        auto symbol = ast_function_symbol(f);
        out.strings.push_back(f.name);
        out.strings.push_back(symbol);
        auto has_self = receives_self;
        out.functions.push_back(
            {f.name, std::move(symbol), static_cast<std::uint32_t>(f.result),
             static_cast<std::uint32_t>(f.parameters.size() + (has_self ? 1 : 0)),
             static_cast<std::uint32_t>(locals.size()), 64, start,
             static_cast<std::uint32_t>(out.code.size() - start), has_self ? 1u : 0u});
    }
    for (const auto &instruction : out.code) {
        if (instruction.opcode == bytecode::OpCode::push_local ||
            instruction.opcode == bytecode::OpCode::pop_local) {
            out.minor = std::max<std::uint16_t>(out.minor, 8);
        }
        if (instruction.opcode >= bytecode::OpCode::SHL &&
            instruction.opcode <= bytecode::OpCode::LSHR) {
            out.minor = std::max<std::uint16_t>(out.minor, 7);
        }
        if (instruction.opcode == bytecode::OpCode::BITNOT ||
            instruction.opcode == bytecode::OpCode::LBITNOT) {
            out.minor = std::max<std::uint16_t>(out.minor, 6);
        }
        if (instruction.opcode >= bytecode::OpCode::BITAND &&
            instruction.opcode <= bytecode::OpCode::LBITXOR) {
            out.minor = std::max<std::uint16_t>(out.minor, 5);
        }
    }
    if (std::any_of(out.strings.begin(), out.strings.end(), [](const auto &name) {
            return name.starts_with("__axiom_nullable_");
        }))
        out.minor = 9;
    if (out.flags & bytecode::managed_heap_flag)
        out.minor = 10;
    if (std::any_of(out.code.begin(), out.code.end(),
                    [](const auto &instruction) {
                        return instruction.opcode == bytecode::OpCode::checked_unsigned;
                    }) ||
        std::any_of(out.constants.begin(), out.constants.end(),
                    [](const auto &constant) {
                        const auto *integer = std::get_if<std::int64_t>(&constant);
                        return integer && *integer > axiom_int_max;
                    }) ||
        std::any_of(out.functions.begin(), out.functions.end(), [](const auto &function) {
            return function.symbol.find("__axiom_unsigned_") != std::string::npos;
        }))
        out.minor = 11;
    const bool debug_requested =
        !out.debug_records.empty() ||
        std::any_of(units.begin(), units.end(), [](const FunctionAst *fn) {
            return std::any_of(fn->annotations.begin(), fn->annotations.end(),
                               [](const Annotation &a) {
                                   return a.name == "debug";
                               });
        });
    for (const auto *unit : units) {
        if (unit->annotations.empty())
            continue;
        std::string tags;
        for (const auto &a : unit->annotations) {
            tags += "@" + a.name + (a.argument.empty() ? "" : "(" + a.argument + ")") + " ";
            out.strings.push_back("@axiom.hint|" + ast_function_symbol(*unit) + "|" + a.name);
        }
        for (const auto &function : out.functions)
            if (debug_requested && function.symbol == ast_function_symbol(*unit))
                out.debug_records.push_back({unit->source_path, function.symbol, tags, unit->line,
                                             unit->column, function.code_offset,
                                             function.code_offset + function.code_count});
    }
    auto retain_debug_declaration = [&](const FunctionAst &function) {
        if (!std::any_of(function.annotations.begin(), function.annotations.end(),
                         [](const Annotation &a) {
                             return a.name == "debug";
                         }))
            return;
        auto symbol = function.generic_template
                          ? function.owner + "::" + function.name + "<template>"
                          : ast_function_symbol(function);
        if (std::any_of(out.debug_records.begin(), out.debug_records.end(), [&](const auto &r) {
                return r.symbol == symbol;
            }))
            return;
        std::string tags;
        for (const auto &a : function.annotations)
            tags += "@" + a.name + (a.argument.empty() ? "" : "(" + a.argument + ")") + " ";
        out.debug_records.push_back(
            {function.source_path, symbol, tags, function.line, function.column, 0, 0});
    };
    for (const auto &function : module.functions)
        retain_debug_declaration(function);
    for (const auto &space : module.spaces)
        for (const auto &method : space.methods)
            retain_debug_declaration(method);
    // Debug ranges refer to the final instruction stream; do not invalidate them by peephole rewrites.
    if (out.debug_records.empty())
        (void)bytecode::optimize(out);
    for (auto &[index, record] : local_debug) {
        const auto &function = out.functions.at(index);
        record.begin = function.code_offset;
        record.end = function.code_offset + function.code_count;
        out.debug_records.push_back(std::move(record));
    }
    for (auto &space : module.spaces) {
        if (space.source_path.empty())
            continue;
        auto record_type = [&](std::string text, std::uint32_t slot = 0) {
            out.debug_records.push_back({space.source_path, space.name, std::move(text),
                                         space.line, slot, 0, 0});
        };
        record_type("@type " + space.base_name);
        std::uint32_t slot = 0;
        for (const auto *member : physical_members(space)) {
            std::ostringstream field;
            field << "@field " << std::quoted(member->name) << ' '
                  << std::quoted(member->type.display());
            record_type(field.str(), slot++);
        }
        for (const auto &method : space.methods) {
            std::string signature = "@method " + method.name + "(";
            for (std::size_t n = 0; n < method.parameters.size(); ++n) {
                if (n)
                    signature += ", ";
                signature += method.parameters[n].type.display();
            }
            record_type(signature + ") -> " + method.result.display());
        }
    }
    return out;
}

namespace {
template <class T> T c_argument(const Value &value);

template <> std::int64_t c_argument<std::int64_t>(const Value &value) {
    return std::get<std::int64_t>(value);
}

template <> std::uint8_t c_argument<std::uint8_t>(const Value &value) {
    auto raw = std::get<std::int64_t>(value);
    if (raw < 0 || raw > 255)
        throw SourceError("C extension byte argument is out of range");
    return static_cast<std::uint8_t>(raw);
}

template <> double c_argument<double>(const Value &value) {
    return number(value);
}

template <> bool c_argument<bool>(const Value &value) {
    return std::get<bool>(value);
}

template <> const char *c_argument<const char *>(const Value &value) {
    return std::get<std::string>(value).c_str();
}

template <class R> Value c_result(R result) {
    if constexpr (std::is_same_v<R, std::uint8_t>)
        return static_cast<std::int64_t>(result);
    else if constexpr (std::is_same_v<R, const char *>) {
        if (!result)
            throw SourceError("C extension returned a null string");
        return std::string(result);
    } else
        return Value{result};
}

template <class R> struct CCallResult {
    bool crashed{};
    R value{};
};

template <> struct CCallResult<void> {
    bool crashed{};
};
#ifndef _WIN32
thread_local sigjmp_buf c_ffi_jump;

void c_ffi_signal_handler(int) {
    siglongjmp(c_ffi_jump, 1);
}
#endif
template <class R, class... Args> CCallResult<R> guarded_c_call(void *pointer, Args... arguments) {
    auto function = reinterpret_cast<R (*)(Args...)>(pointer);
    CCallResult<R> result;
#if defined(_WIN32) && defined(_MSC_VER)
    __try {
        if constexpr (std::is_void_v<R>)
            function(arguments...);
        else
            result.value = function(arguments...);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        result.crashed = true;
    }
#else
    struct sigaction action{}, old_segv{}, old_bus{}, old_ill{}, old_fpe{};
    action.sa_handler = c_ffi_signal_handler;
    sigemptyset(&action.sa_mask);
    sigaction(SIGSEGV, &action, &old_segv);
    sigaction(SIGBUS, &action, &old_bus);
    sigaction(SIGILL, &action, &old_ill);
    sigaction(SIGFPE, &action, &old_fpe);
    if (sigsetjmp(c_ffi_jump, 1) == 0) {
        if constexpr (std::is_void_v<R>)
            function(arguments...);
        else
            result.value = function(arguments...);
    } else
        result.crashed = true;
    sigaction(SIGSEGV, &old_segv, nullptr);
    sigaction(SIGBUS, &old_bus, nullptr);
    sigaction(SIGILL, &old_ill, nullptr);
    sigaction(SIGFPE, &old_fpe, nullptr);
#endif
    return result;
}

template <class R, class... Args, std::size_t... I>
Value call_c_pointer(void *pointer, const std::vector<Value> &values, std::index_sequence<I...>) {
    auto result = guarded_c_call<R, Args...>(pointer, c_argument<Args>(values[I])...);
    if (result.crashed)
        throw SourceError("C extension crashed during FFI call");
    if constexpr (std::is_void_v<R>)
        return std::monostate{};
    else
        return c_result(result.value);
}

template <class R, class... Args>
Value select_c_arguments(void *pointer, const std::vector<Value> &values,
                         const std::string &codes) {
    if constexpr (sizeof...(Args) >= 4) {
        if (sizeof...(Args) != values.size())
            throw SourceError("C extensions support at most four parameters");
        return call_c_pointer<R, Args...>(pointer, values, std::index_sequence_for<Args...>{});
    } else {
        if (sizeof...(Args) == values.size())
            return call_c_pointer<R, Args...>(pointer, values, std::index_sequence_for<Args...>{});
        switch (codes.at(sizeof...(Args))) {
        case 'i':
            return select_c_arguments<R, Args..., std::int64_t>(pointer, values, codes);
        case 'y':
            return select_c_arguments<R, Args..., std::uint8_t>(pointer, values, codes);
        case 'f':
            return select_c_arguments<R, Args..., double>(pointer, values, codes);
        case 'b':
            return select_c_arguments<R, Args..., bool>(pointer, values, codes);
        case 's':
            return select_c_arguments<R, Args..., const char *>(pointer, values, codes);
        default:
            throw SourceError("unsupported C extension parameter type code");
        }
    }
}
} // namespace

VirtualMachine::VirtualMachine(bytecode::Program p, std::vector<std::string> process_arguments)
    : program_(std::move(p)), process_arguments_(std::move(process_arguments)) {
}

struct VirtualMachine::DynamicImports {
    struct Library {
        std::filesystem::path path;
        std::unique_ptr<VirtualMachine> machine;
        std::unordered_set<std::string> exports;
        void *native{};

        ~Library() {
            if (native) {
#ifdef _WIN32
                FreeLibrary(static_cast<HMODULE>(native));
#else
                dlclose(native);
#endif
            }
        }
    };

    std::unordered_map<std::string, std::unique_ptr<Library>> aliases;
};

VirtualMachine::VirtualMachine(bytecode::Program p, const std::filesystem::path &library_directory,
                               std::vector<std::string> process_arguments)
    : program_(std::move(p)), owned_dynamic_imports_(std::make_unique<DynamicImports>()),
      dynamic_imports_(owned_dynamic_imports_.get()),
      library_directory_(library_directory.empty() ? std::filesystem::current_path()
                                                   : std::filesystem::absolute(library_directory)),
      process_arguments_(std::move(process_arguments)) {
    auto static_count = [](const bytecode::Program &program) {
        std::uint32_t count{};
        for (const auto &instruction : program.code)
            if (instruction.opcode == bytecode::OpCode::load_static ||
                instruction.opcode == bytecode::OpCode::store_static)
                count = std::max(count, instruction.a + 1);
        return count;
    };

    struct BinaryLibrary {
        std::string file;
        std::filesystem::path directory;
        bytecode::Program program;
        std::vector<std::uint32_t> native_dependencies;
    };

    struct NativeLibraries {
        std::vector<void *> handles;

        ~NativeLibraries() {
            for (auto handle : handles) {
#ifdef _WIN32
                FreeLibrary(static_cast<HMODULE>(handle));
#else
                dlclose(handle);
#endif
            }
        }
    } native_libraries;

    std::unordered_map<std::string, std::uint32_t> native_paths;
    auto load_native = [&](const std::filesystem::path &path) {
        const auto absolute = std::filesystem::weakly_canonical(path);
        const auto key = absolute.generic_string();
        if (const auto found = native_paths.find(key); found != native_paths.end()) {
            return found->second;
        }
#ifdef _WIN32
        auto handle = LoadLibraryW(absolute.c_str());
        if (!handle) {
            throw SourceError("cannot load C extension DLL: " + absolute.string());
        }
#else
        auto handle = dlopen(absolute.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!handle) {
            const auto *error = dlerror();
            throw SourceError("cannot load C extension shared object: " +
                              (error ? std::string(error) : absolute.string()));
        }
#endif
        const auto index = static_cast<std::uint32_t>(native_libraries.handles.size());
        native_libraries.handles.push_back(handle);
        native_paths.emplace(key, index);
        return index;
    };
    auto is_native = [](const std::filesystem::path &path) {
        auto extension = path.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char value) {
                           return static_cast<char>(std::tolower(value));
                       });
        return extension == ".dll" || extension == ".so" || extension == ".dylib";
    };
    std::unordered_map<std::string, int> states;
    std::vector<BinaryLibrary> libraries;
    std::function<void(const std::filesystem::path &)> load =
        [&](const std::filesystem::path &path) {
            const auto absolute = std::filesystem::weakly_canonical(path);
            const auto key = absolute.generic_string();
            if (const auto found = states.find(key); found != states.end()) {
                if (found->second == 1) {
                    throw SourceError("circular binary dependency: " + key);
                }
                return;
            }
            states[key] = 1;
            if (!std::filesystem::is_regular_file(absolute)) {
                throw SourceError("missing library dependency: " + absolute.string());
            }
            auto library = bytecode::read_file(absolute);
            std::vector<std::uint32_t> native_dependencies(library.dependencies.size(), UINT32_MAX);
            for (std::size_t index = 0; index < library.dependencies.size(); ++index) {
                if (detail::is_dynamic_import(library.dependencies[index])) {
                    (void)detail::parse_dynamic_import(library.dependencies[index]);
                    continue;
                }
                const auto dependency = detail::resolve_library_dependency(
                    absolute.parent_path(), library.dependencies[index]);
                if (is_native(dependency)) {
                    native_dependencies[index] = load_native(dependency);
                } else {
                    load(dependency);
                }
            }
            libraries.push_back({absolute.filename().string(), absolute.parent_path(),
                                 std::move(library), std::move(native_dependencies)});
            states[key] = 2;
        };
    std::vector<std::uint32_t> native_dependencies(program_.dependencies.size(), UINT32_MAX);
    for (std::size_t index = 0; index < program_.dependencies.size(); ++index) {
        if (detail::is_dynamic_import(program_.dependencies[index])) {
            (void)detail::parse_dynamic_import(program_.dependencies[index]);
            continue;
        }
        const auto path =
            detail::resolve_library_dependency(library_directory, program_.dependencies[index]);
        if (is_native(path)) {
            native_dependencies[index] = load_native(path);
        } else {
            load(path);
        }
    }
    auto relocate_native = [](bytecode::Function &function,
                              const std::vector<std::uint32_t> &dependencies) {
        if ((function.flags & c_external_flag) == 0) {
            return;
        }
        const auto dependency = function.flags & 0x1fffffffu;
        if (dependency >= dependencies.size() || dependencies[dependency] == UINT32_MAX) {
            throw SourceError("invalid C extension dependency: " + function.symbol);
        }
        function.flags = c_external_flag | dependencies[dependency];
    };
    for (auto &function : program_.functions) {
        relocate_native(function, native_dependencies);
    }
    std::vector<std::string> definition_origins(program_.functions.size()),
        external_dependencies(program_.functions.size());
    for (std::size_t index = 0; index < program_.functions.size(); ++index)
        if ((program_.functions[index].flags & external_flag) != 0) {
            auto dependency = program_.functions[index].flags & 0x1fffffffu;
            if (dependency < program_.dependencies.size())
                external_dependencies[index] =
                    detail::is_dynamic_import(program_.dependencies[dependency])
                        ? program_.dependencies[dependency]
                        : std::filesystem::path(program_.dependencies[dependency])
                              .filename()
                              .string();
        }
    for (auto &item : libraries) {
        auto &library = item.program;
        program_.minor = std::max(program_.minor, library.minor);
        program_.flags |= library.flags & bytecode::managed_heap_flag;
        const auto string_offset = static_cast<std::uint32_t>(program_.strings.size());
        const auto constant_offset = static_cast<std::uint32_t>(program_.constants.size());
        const auto function_offset = static_cast<std::uint32_t>(program_.functions.size());
        const auto code_offset = static_cast<std::uint32_t>(program_.code.size());
        const auto static_offset = static_count(program_);
        program_.strings.insert(program_.strings.end(), library.strings.begin(),
                                library.strings.end());
        program_.constants.insert(program_.constants.end(), library.constants.begin(),
                                  library.constants.end());
        for (auto function : library.functions) {
            relocate_native(function, item.native_dependencies);
            if (function.code_count) {
                function.code_offset += code_offset;
            }
            definition_origins.push_back(item.file);
            if ((function.flags & external_flag) != 0) {
                const auto dependency = function.flags & 0x1fffffffu;
                external_dependencies.push_back(
                    dependency < library.dependencies.size() &&
                            detail::is_dynamic_import(library.dependencies[dependency])
                        ? library.dependencies[dependency]
                    : dependency < library.dependencies.size()
                        ? std::filesystem::path(library.dependencies[dependency])
                              .filename()
                              .string()
                        : std::string{});
                if (detail::is_dynamic_import(external_dependencies.back())) {
                    const auto spec = detail::parse_dynamic_import(external_dependencies.back());
                    external_dependencies.back() = detail::dynamic_import_dependency(
                        spec.alias,
                        detail::resolve_library_dependency(item.directory, spec.path).string());
                }
            } else {
                external_dependencies.emplace_back();
            }
            program_.functions.push_back(std::move(function));
        }
        for (auto instruction : library.code) {
            switch (instruction.opcode) {
            case bytecode::OpCode::call_indirect:
                instruction.a += string_offset;
                break;
            case bytecode::OpCode::constant:
                instruction.a += constant_offset;
                break;
            case bytecode::OpCode::function_ref:
            case bytecode::OpCode::call:
            case bytecode::OpCode::LCALL:
                instruction.a += function_offset;
                break;
            case bytecode::OpCode::jump:
                instruction.a += code_offset;
                break;
            case bytecode::OpCode::try_begin:
                instruction.a += code_offset;
                if ((instruction.flags & bytecode::typed_catch_flag) != 0 &&
                    instruction.b != UINT32_MAX) {
                    instruction.b += string_offset;
                }
                break;
            case bytecode::OpCode::BR:
                instruction.a += code_offset;
                instruction.b += code_offset;
                break;
            case bytecode::OpCode::LIFJUMP:
                instruction.b += code_offset;
                instruction.c += code_offset;
                break;
            case bytecode::OpCode::new_object:
                instruction.a += string_offset;
                if ((instruction.flags & bytecode::object_ancestry_flag) != 0) {
                    instruction.c += string_offset;
                }
                break;
            case bytecode::OpCode::make_array:
                if ((instruction.flags & bytecode::array_element_type_flag) != 0) {
                    instruction.b += string_offset;
                }
                break;
            case bytecode::OpCode::make_container:
                instruction.a += string_offset;
                break;
            case bytecode::OpCode::load_static:
            case bytecode::OpCode::store_static:
                instruction.a += static_offset;
                break;
            default:
                break;
            }
            program_.code.push_back(instruction);
        }
    }
    std::unordered_map<std::string, std::vector<std::uint32_t>> definitions;
    for (std::uint32_t index = 0; index < external_dependencies.size(); ++index) {
        if (detail::is_dynamic_import(external_dependencies[index]))
            dynamic_functions_.emplace(index, external_dependencies[index]);
    }
    for (std::uint32_t index = 0; index < program_.functions.size(); ++index)
        if ((program_.functions[index].flags & external_flag) == 0)
            definitions[program_.functions[index].symbol].push_back(index);
    for (auto &instruction : program_.code)
        if (instruction.opcode == bytecode::OpCode::call ||
            instruction.opcode == bytecode::OpCode::LCALL ||
            instruction.opcode == bytecode::OpCode::function_ref) {
            auto &target = program_.functions.at(instruction.a);
            if ((target.flags & external_flag) == 0)
                continue;
            if (dynamic_functions_.contains(instruction.a))
                continue;
            auto found = definitions.find(target.symbol);
            if (found == definitions.end())
                throw SourceError("unresolved external symbol: " + target.symbol);
            auto candidates = found->second;
            const auto &requested = external_dependencies.at(instruction.a);
            if (!requested.empty())
                std::erase_if(candidates, [&](std::uint32_t candidate) {
                    return definition_origins.at(candidate) != requested;
                });
            if (candidates.size() != 1)
                throw SourceError("ambiguous external symbol: " + target.symbol);
            instruction.a = candidates.front();
        }
    c_libraries_ = std::move(native_libraries.handles);
    native_libraries.handles.clear();
}

template <class T> std::shared_ptr<T> VirtualMachine::allocate_value() {
    const bool managed = (program_.flags & bytecode::managed_heap_flag) != 0;
    if (managed && ++allocations_since_collection_ >= 256)
        collect_cycles();
    auto object = std::make_shared<T>();
    if (managed)
        heap_nodes_.emplace_back(std::weak_ptr<T>{object});
    return object;
}

void VirtualMachine::collect_cycles() {
    allocations_since_collection_ = 0;
    std::vector<Value> nodes;
    std::unordered_map<const void *, std::size_t> indices;
    std::erase_if(heap_nodes_, [&](const HeapNode &weak) {
        return std::visit(
            [&](const auto &entry) {
                auto object = entry.lock();
                if (!object)
                    return true;
                indices.emplace(object.get(), nodes.size());
                nodes.emplace_back(std::move(object));
                return false;
            },
            weak);
    });
    auto children = [](Value &value) -> std::vector<Value> & {
        if (auto *array = std::get_if<std::shared_ptr<ArrayValue>>(&value))
            return (*array)->elements;
        return std::get<std::shared_ptr<ObjectValue>>(value)->members;
    };
    auto address = [](const Value &value) -> const void * {
        if (const auto *array = std::get_if<std::shared_ptr<ArrayValue>>(&value))
            return array->get();
        if (const auto *object = std::get_if<std::shared_ptr<ObjectValue>>(&value))
            return object->get();
        return nullptr;
    };
    std::vector<long> external;
    external.reserve(nodes.size());
    for (const auto &node : nodes) {
        if (const auto *array = std::get_if<std::shared_ptr<ArrayValue>>(&node))
            external.push_back(array->use_count() - 1);
        else
            external.push_back(std::get<std::shared_ptr<ObjectValue>>(node).use_count() - 1);
    }
    for (auto &node : nodes)
        for (const auto &child : children(node))
            if (const auto found = indices.find(address(child)); found != indices.end())
                --external[found->second];
    std::vector<bool> marked(nodes.size());
    std::vector<std::size_t> work;
    auto mark = [&](std::size_t index) {
        if (!marked[index]) {
            marked[index] = true;
            work.push_back(index);
        }
    };
    for (std::size_t index = 0; index < nodes.size(); ++index)
        if (external[index] > 0)
            mark(index);
    while (!work.empty()) {
        const auto index = work.back();
        work.pop_back();
        for (const auto &child : children(nodes[index]))
            if (const auto found = indices.find(address(child)); found != indices.end())
                mark(found->second);
    }
    for (std::size_t index = 0; index < nodes.size(); ++index)
        if (!marked[index])
            children(nodes[index]).clear();
}

VirtualMachine::~VirtualMachine() {
    statics_.clear();
    if (!heap_nodes_.empty()) {
        try {
            collect_cycles();
        } catch (const std::bad_alloc &) {
            // Destruction must not throw if the collector cannot allocate scratch space.
        }
    }
    for (auto handle : c_libraries_)
        if (handle) {
#ifdef _WIN32
            FreeLibrary(static_cast<HMODULE>(handle));
#else
            dlclose(handle);
#endif
        }
}

Value VirtualMachine::call(std::string_view name, const std::vector<Value> &args) {
    if (name == "main" && (program_.flags & bytecode::stripped_symbols_flag))
        return execute(program_.entry_function, args);
    for (std::uint32_t i = 0; i < program_.functions.size(); ++i)
        if (program_.functions[i].name == name)
            return execute(i, args);
    throw SourceError("unknown function");
}

void restore_native_function_symbols(bytecode::Program &program) {
    if (!(program.flags & bytecode::stripped_symbols_flag))
        return;
    ModuleAst builtins;
    install_std(builtins);
    install_cpp(builtins);
    install_os(builtins);
    install_core(builtins);
    std::vector<const FunctionAst *> candidates;
    for (const auto &function : builtins.functions)
        candidates.push_back(&function);
    for (const auto &space : builtins.spaces)
        for (const auto &function : space.methods)
            candidates.push_back(&function);
    for (auto &function : program.functions) {
        if (!(function.flags & native_flag))
            continue;
        const auto marker = function.symbol.rfind("_F" + function.name);
        if (marker == std::string::npos)
            throw SourceError("invalid anonymous native signature");
        const auto owner = function.symbol.substr(0, marker + 2);
        const auto signature = function.symbol.substr(marker + 2 + function.name.size());
        const auto found =
            std::find_if(candidates.begin(), candidates.end(), [&](const auto *candidate) {
                return !candidate->native_name.empty() &&
                       (native_flag | native_id(candidate->native_name)) == function.flags &&
                       ast_function_symbol(*candidate) == owner + candidate->name + signature;
            });
        if (found == candidates.end())
            throw SourceError("unknown anonymous native function");
        function.name = (*found)->name;
        function.symbol = ast_function_symbol(**found);
    }
}

void VirtualMachine::load_dynamic(const std::string &path, const std::string &requested_alias) {
    if (path.empty() || path.find('\0') != std::string::npos)
        throw SourceError("import() requires a non-empty library path without NUL bytes");
    auto resolved = detail::resolve_library_dependency(library_directory_, path);
    const auto absolute = std::filesystem::weakly_canonical(resolved);
    std::string alias = requested_alias;
    if (alias.empty()) {
        alias = absolute.stem().string();
        if ((absolute.extension() == ".so" || absolute.extension() == ".dylib") &&
            alias.starts_with("lib"))
            alias.erase(0, 3);
    }
    if (!detail::valid_dynamic_alias(alias))
        throw SourceError("import() alias must be an identifier");
    if (const auto found = dynamic_imports_->aliases.find(alias);
        found != dynamic_imports_->aliases.end()) {
        if (found->second->path != absolute)
            throw SourceError("dynamic import alias is already bound to another library: " + alias);
        return;
    }
    if (!std::filesystem::is_regular_file(absolute))
        throw SourceError("dynamic library not found: " + absolute.string());
    auto library = std::make_unique<DynamicImports::Library>();
    library->path = absolute;
    const auto extension = absolute.extension().string();
    if (extension == ".axbin") {
        auto symbols = absolute;
        symbols.replace_extension(".symbol");
        std::ifstream input(symbols, std::ios::binary);
        if (!input)
            throw SourceError("dynamic AXBIN library requires an export .symbol file: " +
                              symbols.string());
        for (std::string line; std::getline(input, line);) {
            std::istringstream fields(line);
            std::string name, kind, symbol;
            if (std::getline(fields, name, '|') && std::getline(fields, kind, '|') &&
                std::getline(fields, symbol, '|') && kind == "function")
                library->exports.insert(detail::decode_symbol_field(std::move(symbol)));
        }
        library->machine = std::make_unique<VirtualMachine>(
            bytecode::read_file(absolute), absolute.parent_path(), process_arguments_);
        library->machine->owned_dynamic_imports_.reset();
        library->machine->dynamic_imports_ = dynamic_imports_;
    } else if (extension == ".dll" || extension == ".so" || extension == ".dylib") {
#ifdef _WIN32
        library->native = LoadLibraryW(absolute.c_str());
#else
        library->native = dlopen(absolute.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
        if (!library->native)
            throw SourceError("cannot load dynamic library: " + absolute.string());
    } else {
        throw SourceError("import() requires an .axbin, .dll, .so or .dylib library");
    }
    dynamic_imports_->aliases.emplace(alias, std::move(library));
}

Value VirtualMachine::execute_dynamic(std::uint32_t index, const std::vector<Value> &args) {
    const auto spec = detail::parse_dynamic_import(dynamic_functions_.at(index));
    if (!dynamic_imports_->aliases.contains(spec.alias))
        load_dynamic(spec.path, spec.alias);
    auto &library = *dynamic_imports_->aliases.at(spec.alias);
    const auto &declaration = program_.functions.at(index);
    if (library.native)
        return execute_c(declaration, args, library.native, library.path.string());
    const auto marker = declaration.symbol.rfind("_F" + declaration.name);
    if (marker == std::string::npos)
        throw SourceError("invalid dynamic function signature: " + declaration.symbol);
    const auto symbol = declaration.symbol.substr(marker);
    if (!library.exports.contains(symbol))
        throw SourceError("dynamic library has no matching exported signature: " + symbol);
    std::optional<std::uint32_t> selected;
    const auto &functions = library.machine->program_.functions;
    for (std::uint32_t candidate = 0; candidate < functions.size(); ++candidate) {
        const auto &function = functions[candidate];
        if (function.symbol == symbol && function.parameter_count == declaration.parameter_count &&
            function.return_type == declaration.return_type &&
            (function.flags & external_flag) == 0) {
            if (selected)
                throw SourceError("ambiguous dynamic library signature: " + symbol);
            selected = candidate;
        }
    }
    if (!selected)
        throw SourceError("dynamic library has no matching function: " + symbol);
    library.machine->hooks_.debug_frame = hooks_.debug_frame;
    library.machine->hooks_.instruction = hooks_.instruction;
    library.machine->hooks_.fault = hooks_.fault;
    library.machine->hooks_.instruction_result = hooks_.instruction_result;
    library.machine->hooks_.external_call = hooks_.external_call;
    return library.machine->execute(*selected, args);
}

Value VirtualMachine::execute_c(const bytecode::Function &function, const std::vector<Value> &args,
                                void *library, std::string_view origin) {
    auto dependency = function.flags & 0x1fffffffu;
    if (!library) {
        if (dependency >= c_libraries_.size() || !c_libraries_[dependency])
            throw SourceError("C extension library is not loaded: " + function.name);
        library = c_libraries_[dependency];
    }
    if (hooks_.external_call) {
        if (origin.empty() && dependency < program_.dependencies.size())
            origin = program_.dependencies[dependency];
        hooks_.external_call(program_, origin, function, args, nullptr);
    }
    auto marker = function.symbol.rfind("_F" + function.name);
    if (marker == std::string::npos)
        throw SourceError("invalid C extension symbol: " + function.symbol);
    auto external_symbol = function.symbol.substr(marker);
    void *pointer{};
#ifdef _WIN32
    pointer = reinterpret_cast<void *>(
        GetProcAddress(static_cast<HMODULE>(library), external_symbol.c_str()));
#else
    pointer = dlsym(library, external_symbol.c_str());
#endif
    if (!pointer)
        throw SourceError("C extension shorthand symbol is not exported: " + external_symbol);
    auto codes = function.symbol.substr(marker + 2 + function.name.size());
    if (codes.size() < args.size() + 1)
        throw SourceError("invalid C extension signature: " + function.symbol);
    codes.resize(args.size());
    const auto invoke = [&]() -> Value {
        switch (static_cast<TypeKind>(function.return_type)) {
        case TypeKind::integer:
            return select_c_arguments<std::int64_t>(pointer, args, codes);
        case TypeKind::byte:
            return select_c_arguments<std::uint8_t>(pointer, args, codes);
        case TypeKind::floating:
            return select_c_arguments<double>(pointer, args, codes);
        case TypeKind::boolean:
            return select_c_arguments<bool>(pointer, args, codes);
        case TypeKind::string:
            return select_c_arguments<const char *>(pointer, args, codes);
        case TypeKind::void_type:
            return select_c_arguments<void>(pointer, args, codes);
        default:
            throw SourceError("unsupported C extension return type: " + function.name);
        }
    };
    auto result = invoke();
    if (hooks_.external_call)
        hooks_.external_call(program_, origin, function, args, &result);
    return result;
}

Value VirtualMachine::execute_native(std::uint32_t id, const std::vector<Value> &args) {
    auto name = native_names().at(id);
    const bool scalar_text =
        name.starts_with("str.") || (name.starts_with("file.") && name.ends_with("_str"));
    if (name == "str.copy")
        return std::get<std::string>(args.at(0));
    if (name == "str.empty")
        return std::string{};
    if (name == "str.from_int")
        return std::to_string(std::get<std::int64_t>(args.at(0)));
    if (name == "str.printf")
        name = "oiput.printf";
    else if (name == "str.input")
        name = "oiput.input";
    else if (name.starts_with("str."))
        name = "string." + name.substr(4);
    else if (name.starts_with("file.") && name.ends_with("_str"))
        name.resize(name.size() - 4);
    if (name == "runtime.import") {
        load_dynamic(std::get<std::string>(args.at(0)),
                     args.size() == 2 ? std::get<std::string>(args[1]) : std::string{});
        return std::monostate{};
    }
    auto object = [](const Value &value) {
        auto result = std::get_if<std::shared_ptr<ObjectValue>>(&value);
        if (!result || !*result)
            throw SourceError("native function requires an object");
        return *result;
    };
    auto text = [&](const Value &value) -> const std::string & {
        if (auto *raw = std::get_if<std::string>(&value))
            return *raw;
        auto result = object(value);
        if (result->type_name != "string")
            throw SourceError("string object required");
        return result->native_state;
    };
    auto make_string = [this, scalar_text](std::string value) -> Value {
        if (scalar_text)
            return value;
        auto result = allocate_value<ObjectValue>();
        result->type_name = "string";
        result->native_state = std::move(value);
        return result;
    };
    if (name == "string.init_int") {
        auto self = object(args.at(0));
        self->native_state = std::to_string(std::get<std::int64_t>(args.at(1)));
        return std::int64_t{0};
    }
    if (name == "Error.init") {
        auto self = object(args.at(0));
        self->members.at(0) = std::get<std::string>(args.at(1));
        return std::monostate{};
    }
    if (name == "string.init") {
        auto self = object(args.at(0));
        self->native_state = std::get<std::string>(args.at(1));
        return std::int64_t{0};
    }
    if (name == "string.size")
        return static_cast<std::int64_t>(text(args.at(0)).size());
    if (name == "string.index") {
        const auto &value = text(args.at(0));
        auto index = std::get<std::int64_t>(args.at(1));
        if (index < 0 || static_cast<std::size_t>(index) >= value.size())
            throw SourceError("string index out of bounds");
        return std::string(1, value[static_cast<std::size_t>(index)]);
    }
    if (name == "string.paste")
        return make_string(text(args.at(0)) + text(args.at(1)));
    if (name == "string.equal")
        return detail::runtime_compare_strings(text(args.at(0)), text(args.at(1))) == 0;
    if (name == "string.not_equal")
        return detail::runtime_compare_strings(text(args.at(0)), text(args.at(1))) != 0;
    if (name == "string.int_str")
        return make_string(std::to_string(std::get<std::int64_t>(args.at(0))));
    if (name.starts_with("object.binary.")) {
        try {
            if (name.starts_with("object.binary.encode.")) {
                detail::BinaryBytes data;
                if (name.ends_with(".int"))
                    data = detail::encode_int(std::get<std::int64_t>(args.at(0)));
                else if (name.ends_with(".float"))
                    data = detail::encode_float(std::get<double>(args.at(0)));
                else if (name.ends_with(".bool"))
                    data = {std::get<bool>(args.at(0)) ? 1u : 0u};
                else if (name.ends_with(".byte")) {
                    auto value = std::get<std::int64_t>(args.at(0));
                    if (value < 0 || value > 255)
                        throw SourceError("byte value outside 0..255");
                    data = {static_cast<std::uint64_t>(value)};
                } else
                    data = detail::encode_text(std::get<std::string>(args.at(0)));
                auto result = allocate_value<ArrayValue>();
                for (auto byte : data)
                    result->elements.emplace_back(static_cast<std::int64_t>(byte));
                return result;
            }
            auto *input = std::get_if<std::shared_ptr<ArrayValue>>(&args.at(0));
            if (!input || !*input)
                throw SourceError("binary conversion requires List<byte>");
            if ((*input)->elements.size() > 65536)
                throw SourceError("byte list exceeds 65536 elements");
            detail::BinaryBytes data;
            for (const auto &item : (*input)->elements) {
                auto *byte = std::get_if<std::int64_t>(&item);
                if (!byte || *byte < 0 || *byte > 255)
                    throw SourceError("byte list values must be in 0..255");
                data.push_back(static_cast<std::uint64_t>(*byte));
            }
            if (name.ends_with(".int"))
                return detail::decode_int(data);
            if (name.ends_with(".float"))
                return detail::decode_float(data);
            if (name.ends_with(".bool"))
                return detail::decode_single(data, true) != 0;
            if (name.ends_with(".byte"))
                return static_cast<std::int64_t>(detail::decode_single(data));
            if (name.ends_with(".str"))
                return detail::decode_text(data);
            return make_string(detail::decode_text(data));
        } catch (const std::invalid_argument &error) {
            throw SourceError(error.what());
        } catch (const std::length_error &error) {
            throw SourceError(error.what());
        }
    }
    if (name == "string.bytes") {
        const auto &value = text(args.at(0));
        if (value.size() > 65536)
            throw SourceError("string.bytes exceeds List<byte> capacity of 65536");
        auto bytes = allocate_value<ArrayValue>();
        bytes->elements.reserve(value.size());
        for (const unsigned char byte : value)
            bytes->elements.emplace_back(static_cast<std::int64_t>(byte));
        return bytes;
    }
    if (name == "cpp.crc32") {
        auto bytes = std::get_if<std::shared_ptr<ArrayValue>>(&args.at(0));
        if (!bytes || !*bytes)
            throw SourceError("crc32 requires List<byte>");
        try {
            auto result = detail::crc32_ieee((*bytes)->elements.size(), [&](std::size_t index) {
                auto *byte = std::get_if<std::int64_t>(&(*bytes)->elements[index]);
                if (!byte)
                    throw SourceError("crc32 requires List<byte> containing byte values");
                return *byte;
            });
            return static_cast<std::int64_t>(result);
        } catch (const std::invalid_argument &error) {
            throw SourceError(error.what());
        } catch (const std::length_error &error) {
            throw SourceError(error.what());
        }
    }
    auto file_path = [&](const Value &value) {
        auto result = object(value);
        if (result->type_name != "file")
            throw SourceError("file object required");
        if (result->native_state.empty())
            throw SourceError("file is not initialized");
        return std::filesystem::path(result->native_state);
    };
    if (name == "file.init") {
        auto self = object(args.at(0));
        if (self->type_name != "file")
            throw SourceError("file object required");
        self->native_state = std::get<std::string>(args.at(1));
        std::ofstream stream(file_path(args.at(0)), std::ios::app);
        if (!stream)
            throw SourceError("cannot initialize file: " + self->native_state);
        return std::int64_t{0};
    }
    if (name == "file.read") {
        std::ifstream stream(file_path(args.at(0)), std::ios::binary);
        if (!stream)
            throw SourceError("cannot read file");
        return make_string(std::string(std::istreambuf_iterator<char>(stream), {}));
    }
    if (name == "file.write" || name == "file.overwrite") {
        const auto &value = text(args.at(1));
        std::ofstream stream(file_path(args.at(0)),
                             std::ios::binary |
                                 (name == "file.write" ? std::ios::app : std::ios::trunc));
        if (!stream)
            throw SourceError("cannot write file");
        stream.write(value.data(), static_cast<std::streamsize>(value.size()));
        return static_cast<std::int64_t>(value.size());
    }
    if (name == "file.size")
        return static_cast<std::int64_t>(std::filesystem::file_size(file_path(args.at(0))));
    if (name == "file.binary") {
        std::ifstream stream(file_path(args.at(0)), std::ios::binary);
        std::string value(std::istreambuf_iterator<char>(stream), {});
        return detail::runtime_find_character(value, std::string_view("\0", 1)).position !=
               std::string_view::npos;
    }
    if (name == "file.bread") {
        std::ifstream stream(file_path(args.at(0)), std::ios::binary);
        auto result = allocate_value<ArrayValue>();
        for (char value; stream.get(value);)
            result->elements.emplace_back(
                static_cast<std::int64_t>(static_cast<unsigned char>(value)));
        return result;
    }
    if (name == "file.bwrite" || name == "file.boverwrite") {
        auto array = std::get<std::shared_ptr<ArrayValue>>(args.at(1));
        std::ofstream stream(file_path(args.at(0)),
                             std::ios::binary |
                                 (name == "file.bwrite" ? std::ios::app : std::ios::trunc));
        for (const auto &item : array->elements) {
            auto value = std::get<std::int64_t>(item);
            if (value < 0 || value > 255)
                throw SourceError("byte value out of range");
            stream.put(static_cast<char>(value));
        }
        return static_cast<std::int64_t>(array->elements.size());
    }
    if (name == "oiput.printf") {
        const auto &value = text(args.at(0));
        std::cout << value;
        return static_cast<std::int64_t>(value.size());
    }
    if (name == "oiput.input") {
        std::cout << text(args.at(0));
        std::string value;
        std::getline(std::cin, value);
        return make_string(std::move(value));
    }
    if (name == "cpp.abs")
        return std::abs(std::get<std::int64_t>(args.at(0)));
    if (name == "cpp.sqrt")
        return std::sqrt(number(args.at(0)));
    if (name == "cpp.pow")
        return std::pow(number(args.at(0)), number(args.at(1)));
    if (name == "cpp.min")
        return detail::runtime_min(std::get<std::int64_t>(args.at(0)),
                                   std::get<std::int64_t>(args.at(1)));
    if (name == "cpp.max")
        return detail::runtime_max(std::get<std::int64_t>(args.at(0)),
                                   std::get<std::int64_t>(args.at(1)));
    if (name == "cpp.to_string")
        return std::to_string(std::get<std::int64_t>(args.at(0)));
    if (name == "cpp.stoi")
        return std::stoll(std::get<std::string>(args.at(0)));
    if (name == "cpp.stod")
        return std::stod(std::get<std::string>(args.at(0)));
    if (name == "cpp.sin")
        return std::sin(number(args.at(0)));
    if (name == "cpp.cos")
        return std::cos(number(args.at(0)));
    if (name == "string.upper" || name == "string.lower") {
        auto result = text(args.at(0));
        for (char &value : result) {
            auto byte = static_cast<unsigned char>(value);
            value =
                static_cast<char>(name == "string.upper" ? std::toupper(byte) : std::tolower(byte));
        }
        return make_string(std::move(result));
    }
    if (name == "string.cut") {
        const auto &value = text(args.at(0));
        const auto &separator = text(args.at(1));
        if (!is_single_utf8_character(separator)) {
            throw SourceError("string.cut separator must contain exactly one character");
        }

        auto result = allocate_value<ArrayValue>();
        std::size_t begin{};
        for (;;) {
            const auto match = detail::runtime_find_character(value, separator, begin);
            const auto end = match.position;
            result->elements.push_back(
                make_string(value.substr(begin, end == std::string::npos ? end : end - begin)));
            if (end == std::string::npos)
                break;
            begin = match.next;
        }
        return result;
    }
    if (name == "os.argv") {
        auto result = allocate_value<ArrayValue>();
        for (const auto &argument : process_arguments_)
            result->elements.emplace_back(argument);
        return result;
    }
    if (name == "os.command") {
        return detail::os_command(std::get<std::string>(args.at(0)));
    }
    if (name == "os.radom") {
        try {
            return detail::os_radom(std::get<std::int64_t>(args.at(0)));
        } catch (const std::invalid_argument &error) {
            throw SourceError(error.what());
        }
    }
    if (name == "os.sleep") {
        try {
            detail::os_sleep(std::get<std::int64_t>(args.at(0)));
            return std::monostate{};
        } catch (const std::invalid_argument &error) {
            throw SourceError(error.what());
        }
    }
    if (name == "os.platform") {
#if defined(_WIN32)
        return std::string("windows");
#elif defined(__APPLE__)
        return std::string("macos");
#elif defined(__linux__)
        return std::string("linux");
#else
        return std::string("unknown");
#endif
    }
    if (name == "object.convert.int.byte") {
        auto *value = std::get_if<std::int64_t>(&args.at(0));
        if (!value || *value < 0 || *value > 255)
            throw SourceError("byte value outside 0..255");
        return *value;
    }
    if (name.starts_with("object.convert.")) {
        auto split = name.rfind('.');
        auto target = name.substr(split + 1);
        Value value = args.at(0);
        std::string string_value;
        if (auto *string = std::get_if<std::string>(&value))
            string_value = *string;
        else if (auto *object_value = std::get_if<std::shared_ptr<ObjectValue>>(&value))
            string_value = (*object_value)->native_state;
        else if (auto *integer = std::get_if<std::int64_t>(&value))
            string_value = std::to_string(*integer);
        else if (auto *floating = std::get_if<double>(&value))
            string_value = std::to_string(*floating);
        else if (auto *boolean = std::get_if<bool>(&value))
            string_value = *boolean ? "true" : "false";
        if (target == "string")
            return make_string(string_value);
        if (target == "str")
            return string_value;
        if (target == "int" || target == "byte")
            return std::stoll(string_value);
        if (target == "float")
            return std::stod(string_value);
        if (target == "bool")
            return string_value == "true";
    }
    throw SourceError("unsupported native function: " + name);
}

Value VirtualMachine::execute(std::uint32_t fi, const std::vector<Value> &args) {
    // Include calls crossing dynamically loaded VM instances in the depth limit.
    static thread_local std::size_t thread_depth{};
    if (++thread_depth > axiom_call_depth_max) {
        --thread_depth;
        throw SourceError("maximum function call depth exceeded");
    }

    struct DepthGuard {
        std::size_t &depth;

        ~DepthGuard() {
            --depth;
        }
    } depth_guard{thread_depth};

    const auto &f = program_.functions.at(fi);
    if (args.size() != f.parameter_count)
        throw SourceError("argument count mismatch");
    if (dynamic_functions_.contains(fi))
        return execute_dynamic(fi, args);
    if ((f.flags & c_external_flag) != 0)
        return execute_c(f, args);
    if ((f.flags & external_flag) != 0)
        throw SourceError("unlinked external function: " + f.symbol);
    if ((f.flags & native_flag) != 0)
        return execute_native(f.flags & ~native_flag, args);
    std::vector<Value> locals(f.local_count);
    std::copy(args.begin(), args.end(), locals.begin());
    std::vector<Value> stack;
    std::vector<Value> protection;
    stack.reserve(f.max_stack);
    if (hooks_.frame)
        hooks_.frame(fi, true);
    if (hooks_.debug_frame)
        hooks_.debug_frame(program_, fi, true);

    struct ExecutionFrameGuard {
        ExecutionHooks &hooks;
        const bytecode::Program &program;
        std::uint32_t function;

        ~ExecutionFrameGuard() {
            if (hooks.debug_frame)
                hooks.debug_frame(program, function, false);
            if (hooks.frame)
                hooks.frame(function, false);
        }
    } execution_frame_guard{hooks_, program_, fi};

    auto pop = [&]() {
        if (stack.empty())
            throw SourceError("stack underflow");
        auto value = std::move(stack.back());
        stack.pop_back();
        return value;
    };
    auto constant = [&](std::uint32_t index) -> Value {
        return std::visit(
            [](const auto &value) -> Value {
                return value;
            },
            program_.constants.at(index));
    };
    auto array_of = [](const Value &value) {
        auto pointer = std::get_if<std::shared_ptr<ArrayValue>>(&value);
        if (!pointer || !*pointer)
            throw SourceError("array value required");
        return *pointer;
    };
    auto object_of = [](const Value &value) {
        auto pointer = std::get_if<std::shared_ptr<ObjectValue>>(&value);
        if (!pointer || !*pointer)
            throw SourceError("object value required");
        return *pointer;
    };
    auto index_of = [](const Value &value) {
        auto pointer = std::get_if<std::int64_t>(&value);
        if (!pointer || *pointer < 0)
            throw SourceError("array index must be a non-negative int");
        return static_cast<std::size_t>(*pointer);
    };
    std::uint32_t pc = f.code_offset;
    const auto code_end = f.code_offset + f.code_count;

    struct HandlerGroup {
        std::uint32_t begin{}, end{};
        std::vector<bytecode::Instruction> clauses;
        std::vector<Value> protection;
    };

    std::vector<HandlerGroup> exception_handlers;
    exception_handlers.reserve(4);
    auto handle_error = [&](const SourceError &error) {
        const auto &object = error.object();
        while (!exception_handlers.empty()) {
            auto group = std::move(exception_handlers.back());
            exception_handlers.pop_back();
            for (const auto &clause : group.clauses) {
                const bool typed = (clause.flags & bytecode::typed_catch_flag) != 0;
                bool matches = !typed || clause.b == UINT32_MAX;
                if (!matches) {
                    const auto &filter = program_.strings.at(clause.b);
                    matches =
                        filter == "Error" ||
                        (object && (object->type_name == filter ||
                                    std::find(object->base_types.begin(), object->base_types.end(),
                                              filter) != object->base_types.end()));
                }
                if (!matches) {
                    continue;
                }
                if (typed) {
                    locals.at(clause.c) = object ? std::get<std::string>(object->members.front())
                                                 : error.original_message();
                }
                pc = clause.a;
                stack.clear();
                protection = std::move(group.protection);
                return true;
            }
        }
        return false;
    };
    while (pc < code_end) {
        // A break/continue can leave a protected region without executing try_end.
        while (!exception_handlers.empty() &&
               (pc <= exception_handlers.back().begin || pc >= exception_handlers.back().end)) {
            exception_handlers.pop_back();
        }
        if (hooks_.region)
            hooks_.region(fi, pc, locals, stack);
        // Native regions may finish beyond the end of a protected VM range.
        while (!exception_handlers.empty() &&
               (pc <= exception_handlers.back().begin || pc >= exception_handlers.back().end)) {
            exception_handlers.pop_back();
        }
        if (pc >= code_end)
            break;
        const auto manual =
            hooks_.instruction ? hooks_.instruction(program_, fi, pc, locals, stack) : std::nullopt;
        const auto &i = manual ? *manual : program_.code[pc++];
        std::vector<Value> saved_stack, saved_locals;
        if (manual) {
            saved_stack = stack;
            saved_locals = locals;
        }
        auto report_instruction = [&](const Value *returned, const std::exception *error) {
            if (hooks_.instruction_result)
                hooks_.instruction_result(i, pc, locals, stack, returned, error);
        };
        auto restore_manual = [&] {
            stack = std::move(saved_stack);
            locals = std::move(saved_locals);
        };
        try {
            switch (i.opcode) {
            case bytecode::OpCode::nop:
                break;
            case bytecode::OpCode::constant:
                stack.push_back(constant(i.a));
                break;
            case bytecode::OpCode::function_ref:
                stack.push_back(FunctionValue{i.a});
                break;
            case bytecode::OpCode::call_indirect: {
                std::vector<Value> values(i.b);
                for (std::size_t n = i.b; n-- > 0;)
                    values[n] = pop();
                auto pointer = pop();
                auto *function = std::get_if<FunctionValue>(&pointer);
                if (!function || function->index >= program_.functions.size())
                    throw SourceError("invalid fhandle value");
                const auto &target = program_.functions[function->index];
                const auto marker = target.symbol.rfind("_F" + target.name);
                if (target.parameter_count != i.b || target.return_type != i.c ||
                    marker == std::string::npos ||
                    target.symbol.substr(marker + 2 + target.name.size()) != program_.strings[i.a])
                    throw SourceError("fhandle runtime signature mismatch");
                stack.push_back(execute(function->index, values));
                break;
            }
            case bytecode::OpCode::LLCL:
                if (std::holds_alternative<std::monostate>(locals.at(i.a)))
                    throw SourceError("use of uninitialized local variable");
                stack.push_back(locals.at(i.a));
                break;
            case bytecode::OpCode::push_local:
                if (std::holds_alternative<std::monostate>(locals.at(i.a)))
                    throw SourceError("use of uninitialized local variable");
                if (protection.size() == bytecode::protection_stack_limit)
                    throw SourceError("protection stack exceeds 256 values");
                protection.push_back(locals.at(i.a));
                break;
            case bytecode::OpCode::pop_local:
                if (protection.empty())
                    throw SourceError("protection stack underflow");
                locals.at(i.a) = std::move(protection.back());
                protection.pop_back();
                break;
            case bytecode::OpCode::SLCL:
                if ((i.flags & bytecode::local_store_keep_flag) != 0) {
                    if (stack.empty()) {
                        throw SourceError("stack underflow");
                    }
                    locals.at(i.a) = stack.back();
                    if (std::holds_alternative<std::monostate>(locals.at(i.a))) {
                        throw SourceError("use of uninitialized local variable");
                    }
                } else {
                    locals.at(i.a) = pop();
                }
                break;
            case bytecode::OpCode::free_local:
                locals.at(i.a) = std::monostate{};
                break;
            case bytecode::OpCode::pop:
                (void)pop();
                break;
            case bytecode::OpCode::make_array: {
                auto result = allocate_value<ArrayValue>();
                result->elements.resize(i.a);
                for (std::size_t n = i.a; n-- > 0;)
                    result->elements[n] = pop();
                stack.push_back(result);
                break;
            }
            case bytecode::OpCode::load_index: {
                auto index = index_of(pop());
                auto value = pop();
                if (auto *object = std::get_if<std::shared_ptr<ObjectValue>>(&value);
                    object && *object && (*object)->type_name == "string") {
                    if (index >= (*object)->native_state.size())
                        throw SourceError("string index out of bounds");
                    auto result = allocate_value<ObjectValue>();
                    result->type_name = "string";
                    result->native_state = std::string(1, (*object)->native_state[index]);
                    stack.push_back(std::move(result));
                    break;
                }
                auto array = array_of(value);
                if (index >= array->elements.size())
                    throw SourceError("array index out of bounds");
                if (std::holds_alternative<std::monostate>(array->elements[index])) {
                    if (i.b == bytecode::handle_access) {
                        auto error = allocate_value<ObjectValue>();
                        error->type_name = "NullReferenceException";
                        error->base_types.push_back("Error");
                        error->members.emplace_back(
                            std::string("cannot dereference a None handle"));
                        throw SourceError(
                            "NullReferenceException: cannot dereference a None handle", 0, 0,
                            std::move(error));
                    }
                    throw SourceError("use of uninitialized array element");
                }
                stack.push_back(array->elements[index]);
                break;
            }
            case bytecode::OpCode::store_index: {
                auto value = pop();
                auto index = index_of(pop());
                auto array = array_of(pop());
                if (index >= array->elements.size())
                    throw SourceError("array index out of bounds");
                if (i.b == bytecode::handle_access &&
                    std::holds_alternative<std::monostate>(array->elements[index])) {
                    auto error = allocate_value<ObjectValue>();
                    error->type_name = "NullReferenceException";
                    error->base_types.push_back("Error");
                    error->members.emplace_back(std::string("cannot dereference a None handle"));
                    throw SourceError("NullReferenceException: cannot dereference a None handle", 0,
                                      0, std::move(error));
                }
                array->elements[index] = value;
                stack.push_back(std::move(value));
                break;
            }
            case bytecode::OpCode::array_size: {
                auto array = array_of(pop());
                stack.push_back(static_cast<std::int64_t>(array->elements.size()));
                break;
            }
            case bytecode::OpCode::list_new: {
                auto value = pop();
                auto array = array_of(pop());
                array->elements.push_back(std::move(value));
                stack.push_back(static_cast<std::int64_t>(array->elements.size()));
                break;
            }
            case bytecode::OpCode::list_delete: {
                auto index = index_of(pop());
                auto array = array_of(pop());
                if (index >= array->elements.size())
                    throw SourceError("List.delete index out of bounds");
                array->elements.erase(array->elements.begin() + static_cast<std::ptrdiff_t>(index));
                stack.push_back(static_cast<std::int64_t>(array->elements.size()));
                break;
            }
            case bytecode::OpCode::new_object: {
                auto object = allocate_value<ObjectValue>();
                object->type_name = program_.strings.at(i.a);
                object->members.resize(i.b);
                if ((i.flags & bytecode::object_ancestry_flag) != 0) {
                    std::istringstream ancestry(program_.strings.at(i.c));
                    std::string base;
                    while (std::getline(ancestry, base)) {
                        object->base_types.push_back(std::move(base));
                    }
                }
                stack.push_back(object);
                break;
            }
            case bytecode::OpCode::make_container: {
                auto object = allocate_value<ObjectValue>();
                object->type_name = "container";
                object->native_state = program_.strings.at(i.a);
                object->members.push_back(pop());
                stack.push_back(object);
                break;
            }
            case bytecode::OpCode::container_type: {
                auto object = object_of(pop());
                if (object->type_name != "container")
                    throw SourceError("container value required");
                stack.push_back(object->native_state);
                break;
            }
            case bytecode::OpCode::load_member: {
                auto object = object_of(pop());
                if (i.a == 1 && object->type_name.starts_with("__axiom_nullable_") &&
                    object->members.size() == 2 && !std::get<bool>(object->members.front())) {
                    auto error = allocate_value<ObjectValue>();
                    error->type_name = "NullReferenceException";
                    error->base_types.push_back("Error");
                    error->members.emplace_back(std::string("cannot use None as a value"));
                    throw SourceError("NullReferenceException: cannot use None as a value", 0, 0,
                                      std::move(error));
                }
                if (i.a >= object->members.size())
                    throw SourceError("object member index out of bounds");
                if (std::holds_alternative<std::monostate>(object->members[i.a]))
                    throw SourceError("use of uninitialized object member");
                stack.push_back(object->members[i.a]);
                break;
            }
            case bytecode::OpCode::store_member: {
                auto value = pop();
                auto object = object_of(pop());
                if (i.a >= object->members.size())
                    throw SourceError("object member index out of bounds");
                object->members[i.a] = value;
                stack.push_back(std::move(value));
                break;
            }
            case bytecode::OpCode::load_static:
                if (i.a >= statics_.size() || std::holds_alternative<std::monostate>(statics_[i.a]))
                    throw SourceError("static member is not initialized");
                stack.push_back(statics_[i.a]);
                break;
            case bytecode::OpCode::store_static: {
                auto value = pop();
                if (i.a >= statics_.size())
                    statics_.resize(static_cast<std::size_t>(i.a) + 1);
                statics_[i.a] = value;
                stack.push_back(std::move(value));
                break;
            }
            case bytecode::OpCode::call: {
                std::vector<Value> values(i.b);
                for (std::size_t n = i.b; n-- > 0;)
                    values[n] = pop();
                stack.push_back(execute(i.a, values));
                break;
            }
            case bytecode::OpCode::LCALL: {
                std::vector<Value> values(i.b);
                for (std::size_t n = i.b; n-- > 0;)
                    values[n] = pop();
                locals.at(i.c) = execute(i.a, values);
                break;
            }
            case bytecode::OpCode::try_begin: {
                const bool typed = (i.flags & bytecode::typed_catch_flag) != 0;
                if (!typed || (i.flags & bytecode::catch_group_first_flag) != 0) {
                    exception_handlers.push_back({pc - 1, i.a, {}, protection});
                }
                if (exception_handlers.empty()) {
                    throw SourceError("invalid catch handler group");
                }
                exception_handlers.back().clauses.push_back(i);
                break;
            }
            case bytecode::OpCode::floor_divide: {
                const auto right = pop();
                const auto left = pop();
                const auto *divisor = std::get_if<std::int64_t>(&right);
                const auto *dividend = std::get_if<std::int64_t>(&left);
                if (!dividend || !divisor) {
                    throw SourceError("floor division requires int operands");
                }
                if (*divisor == 0) {
                    throw SourceError("division by zero");
                }
                (void)checked_axiom_int(static_cast<long double>(*dividend));
                (void)checked_axiom_int(static_cast<long double>(*divisor));
                // Language ints are range checked to +/- 2^32, so signed division is safe.
                auto quotient = *dividend / *divisor;
                if (*dividend % *divisor != 0 && ((*dividend < 0) != (*divisor < 0))) {
                    --quotient;
                }
                stack.push_back(checked_axiom_int(static_cast<long double>(quotient)));
                break;
            }
            case bytecode::OpCode::try_end:
                if (exception_handlers.empty())
                    throw SourceError("invalid try handler stack");
                exception_handlers.pop_back();
                break;
            case bytecode::OpCode::throw_value: {
                auto error = object_of(pop());
                if (error->members.empty())
                    throw SourceError("invalid Error object");
                auto message = std::get_if<std::string>(&error->members.front());
                if (!message)
                    throw SourceError("invalid Error message");
                throw SourceError(*message, 0, 0, error);
            }
            case bytecode::OpCode::jump:
                pc = i.a;
                break;
            case bytecode::OpCode::BR: {
                auto value = pop();
                const bool taken = std::get<bool>(value);
                if (hooks_.branch)
                    hooks_.branch(fi, pc - 1, taken);
                pc = taken ? i.a : i.b;
                break;
            }
            case bytecode::OpCode::LIFJUMP: {
                const auto &value = locals.at(i.a);
                if (std::holds_alternative<std::monostate>(value))
                    throw SourceError("use of uninitialized local variable");
                const bool taken = std::get<bool>(value);
                if (hooks_.branch)
                    hooks_.branch(fi, pc - 1, taken);
                pc = taken ? i.b : i.c;
                break;
            }
            case bytecode::OpCode::RET: {
                auto returned = i.a == 1 ? pop() : Value{std::monostate{}};
                report_instruction(&returned, nullptr);
                return returned;
            }
            case bytecode::OpCode::negate: {
                auto value = pop();
                if (auto *integer = std::get_if<std::int64_t>(&value))
                    stack.push_back(checked_axiom_int(-static_cast<long double>(*integer)));
                else if (auto *floating = std::get_if<double>(&value))
                    stack.push_back(-*floating);
                else
                    throw SourceError("numeric value required");
                break;
            }
            case bytecode::OpCode::LNEG: {
                const auto &value = locals.at(i.a);
                if (std::holds_alternative<std::monostate>(value))
                    throw SourceError("use of uninitialized local variable");
                if (auto *integer = std::get_if<std::int64_t>(&value))
                    locals.at(i.c) = checked_axiom_int(-static_cast<long double>(*integer));
                else if (auto *floating = std::get_if<double>(&value))
                    locals.at(i.c) = -*floating;
                else
                    throw SourceError("numeric value required");
                break;
            }
            case bytecode::OpCode::LBITAND:
            case bytecode::OpCode::LBITOR:
            case bytecode::OpCode::LBITXOR:
            case bytecode::OpCode::LADD:
            case bytecode::OpCode::LSUB:
            case bytecode::OpCode::LMUL:
            case bytecode::OpCode::LDIV:
            case bytecode::OpCode::LMOD:
            case bytecode::OpCode::LEQ:
            case bytecode::OpCode::LNE:
            case bytecode::OpCode::LLT:
            case bytecode::OpCode::LLE:
            case bytecode::OpCode::LGT:
            case bytecode::OpCode::LGE:
            case bytecode::OpCode::LAND:
            case bytecode::OpCode::LOR: {
                const auto &left = locals.at(i.a);
                const auto &right = locals.at(i.b);
                if (std::holds_alternative<std::monostate>(left) ||
                    std::holds_alternative<std::monostate>(right))
                    throw SourceError("use of uninitialized local variable");
                Value result;
                if (i.opcode == bytecode::OpCode::LBITAND || i.opcode == bytecode::OpCode::LBITOR ||
                    i.opcode == bytecode::OpCode::LBITXOR) {
                    const auto *l = std::get_if<std::int64_t>(&left);
                    const auto *r = std::get_if<std::int64_t>(&right);
                    if (!l || !r)
                        throw SourceError("bitwise operands must be integers");
                    const auto operation = i.opcode == bytecode::OpCode::LBITAND  ? "&"
                                           : i.opcode == bytecode::OpCode::LBITOR ? "|"
                                                                                  : "^";
                    result = checked_axiom_int(
                        static_cast<long double>(detail::bitwise_value(operation, *l, *r)));
                } else if (i.opcode == bytecode::OpCode::LAND ||
                           i.opcode == bytecode::OpCode::LOR) {
                    auto l = std::get_if<bool>(&left), r = std::get_if<bool>(&right);
                    if (!l || !r)
                        throw SourceError("bool operands required");
                    result = i.opcode == bytecode::OpCode::LAND ? *l && *r : *l || *r;
                } else if (auto *string_left = std::get_if<std::string>(&left)) {
                    auto *string_right = std::get_if<std::string>(&right);
                    if (!string_right)
                        throw SourceError("string operands must have the same type");
                    switch (i.opcode) {
                    case bytecode::OpCode::LADD: {
                        auto value = *string_left + *string_right;
                        if (value.size() > axiom_str_max)
                            throw SourceError("str value exceeds runtime size limit");
                        result = std::move(value);
                        break;
                    }
                    case bytecode::OpCode::LEQ:
                        result = detail::runtime_compare_strings(*string_left, *string_right) == 0;
                        break;
                    case bytecode::OpCode::LNE:
                        result = detail::runtime_compare_strings(*string_left, *string_right) != 0;
                        break;
                    case bytecode::OpCode::LLT:
                        result = detail::runtime_compare_strings(*string_left, *string_right) < 0;
                        break;
                    case bytecode::OpCode::LLE:
                        result = detail::runtime_compare_strings(*string_left, *string_right) <= 0;
                        break;
                    case bytecode::OpCode::LGT:
                        result = detail::runtime_compare_strings(*string_left, *string_right) > 0;
                        break;
                    case bytecode::OpCode::LGE:
                        result = detail::runtime_compare_strings(*string_left, *string_right) >= 0;
                        break;
                    default:
                        throw SourceError("unsupported string operation");
                    }
                } else if (auto *bool_left = std::get_if<bool>(&left)) {
                    auto *bool_right = std::get_if<bool>(&right);
                    if (!bool_right ||
                        (i.opcode != bytecode::OpCode::LEQ && i.opcode != bytecode::OpCode::LNE))
                        throw SourceError("unsupported bool operation");
                    result = i.opcode == bytecode::OpCode::LEQ ? *bool_left == *bool_right
                                                               : *bool_left != *bool_right;
                } else {
                    double a = number(left), b = number(right);
                    bool integral = std::holds_alternative<std::int64_t>(left) &&
                                    std::holds_alternative<std::int64_t>(right);
                    switch (i.opcode) {
                    case bytecode::OpCode::LADD:
                        result = integral
                                     ? Value{checked_axiom_int(
                                           static_cast<long double>(std::get<std::int64_t>(left)) +
                                           std::get<std::int64_t>(right))}
                                     : Value{a + b};
                        break;
                    case bytecode::OpCode::LSUB:
                        result = integral
                                     ? Value{checked_axiom_int(
                                           static_cast<long double>(std::get<std::int64_t>(left)) -
                                           std::get<std::int64_t>(right))}
                                     : Value{a - b};
                        break;
                    case bytecode::OpCode::LMUL:
                        result = integral
                                     ? Value{checked_axiom_int(
                                           static_cast<long double>(std::get<std::int64_t>(left)) *
                                           std::get<std::int64_t>(right))}
                                     : Value{a * b};
                        break;
                    case bytecode::OpCode::LDIV:
                        if (b == 0.0)
                            throw SourceError("division by zero");
                        result = a / b;
                        break;
                    case bytecode::OpCode::LMOD: {
                        auto divisor = std::get<std::int64_t>(right);
                        if (divisor == 0)
                            throw SourceError("modulo by zero");
                        result = std::get<std::int64_t>(left) % divisor;
                        break;
                    }
                    case bytecode::OpCode::LEQ:
                        result = a == b;
                        break;
                    case bytecode::OpCode::LNE:
                        result = a != b;
                        break;
                    case bytecode::OpCode::LLT:
                        result = a < b;
                        break;
                    case bytecode::OpCode::LLE:
                        result = a <= b;
                        break;
                    case bytecode::OpCode::LGT:
                        result = a > b;
                        break;
                    case bytecode::OpCode::LGE:
                        result = a >= b;
                        break;
                    default:
                        throw SourceError("unsupported local opcode");
                    }
                }
                locals.at(i.c) = std::move(result);
                break;
            }
            case bytecode::OpCode::checked_unsigned: {
                const auto operation = static_cast<bytecode::OpCode>(i.a);
                const auto right = pop();
                const auto left = operation == bytecode::OpCode::nop ? Value{} : pop();
                stack.push_back(evaluate_unsigned(operation, i.b != 0, left, right));
                break;
            }
            case bytecode::OpCode::SHL:
            case bytecode::OpCode::SHR: {
                auto count = pop();
                auto value = pop();
                stack.push_back(
                    shift_value(value, count, i.opcode == bytecode::OpCode::SHL, i.flags));
                break;
            }
            case bytecode::OpCode::LSHL:
            case bytecode::OpCode::LSHR: {
                auto result = shift_value(locals.at(i.a), locals.at(i.b),
                                          i.opcode == bytecode::OpCode::LSHL, i.flags);
                locals.at(i.c) = std::move(result);
                break;
            }
            case bytecode::OpCode::BITNOT:
            case bytecode::OpCode::LBITNOT: {
                const auto input = i.opcode == bytecode::OpCode::BITNOT ? pop() : locals.at(i.a);
                const auto *integer = std::get_if<std::int64_t>(&input);
                if (!integer)
                    throw SourceError("! operand must be an initialized integer");
                const bool byte = (i.flags & bytecode::bitnot_byte_flag) != 0;
                if (byte && (*integer < 0 || *integer > 255))
                    throw SourceError("byte value outside 0..255");
                Value result = checked_axiom_int(static_cast<long double>(
                    byte ? detail::runtime_byte_not(static_cast<std::uint8_t>(*integer))
                         : detail::bitnot_value(*integer)));
                if (i.opcode == bytecode::OpCode::BITNOT)
                    stack.push_back(std::move(result));
                else
                    locals.at(i.c) = std::move(result);
                break;
            }
            case bytecode::OpCode::BITAND:
            case bytecode::OpCode::BITOR:
            case bytecode::OpCode::BITXOR: {
                const auto right = pop();
                const auto left = pop();
                const auto *l = std::get_if<std::int64_t>(&left);
                const auto *r = std::get_if<std::int64_t>(&right);
                if (!l || !r)
                    throw SourceError("bitwise operands must be integers");
                const auto operation = i.opcode == bytecode::OpCode::BITAND  ? "&"
                                       : i.opcode == bytecode::OpCode::BITOR ? "|"
                                                                             : "^";
                stack.push_back(checked_axiom_int(
                    static_cast<long double>(detail::bitwise_value(operation, *l, *r))));
                break;
            }
            default: {
                auto right = pop(), left = pop();
                if (i.opcode == bytecode::OpCode::ADD &&
                    std::holds_alternative<std::string>(left)) {
                    auto value = std::get<std::string>(left) + std::get<std::string>(right);
                    if (value.size() > axiom_str_max)
                        throw SourceError("str value exceeds runtime size limit");
                    stack.push_back(std::move(value));
                    break;
                }
                if (auto *l = std::get_if<bool>(&left)) {
                    auto *r = std::get_if<bool>(&right);
                    if (!r || (i.opcode != bytecode::OpCode::equal &&
                               i.opcode != bytecode::OpCode::not_equal))
                        throw SourceError("unsupported bool operation");
                    stack.push_back(i.opcode == bytecode::OpCode::equal ? *l == *r : *l != *r);
                    break;
                }
                if (auto *l = std::get_if<std::string>(&left)) {
                    auto *r = std::get_if<std::string>(&right);
                    if (!r)
                        throw SourceError("string operands must have the same type");
                    const auto order = detail::runtime_compare_strings(*l, *r);
                    switch (i.opcode) {
                    case bytecode::OpCode::equal:
                        stack.push_back(order == 0);
                        break;
                    case bytecode::OpCode::not_equal:
                        stack.push_back(order != 0);
                        break;
                    case bytecode::OpCode::less:
                        stack.push_back(order < 0);
                        break;
                    case bytecode::OpCode::less_equal:
                        stack.push_back(order <= 0);
                        break;
                    case bytecode::OpCode::greater:
                        stack.push_back(order > 0);
                        break;
                    case bytecode::OpCode::greater_equal:
                        stack.push_back(order >= 0);
                        break;
                    default:
                        throw SourceError("unsupported string operation");
                    }
                    break;
                }
                double a = number(left), b = number(right);
                bool integral = std::holds_alternative<std::int64_t>(left) &&
                                std::holds_alternative<std::int64_t>(right);
                switch (i.opcode) {
                case bytecode::OpCode::ADD:
                    stack.push_back(
                        integral ? Value{checked_axiom_int(
                                       static_cast<long double>(std::get<std::int64_t>(left)) +
                                       std::get<std::int64_t>(right))}
                                 : Value{a + b});
                    break;
                case bytecode::OpCode::multiply:
                    stack.push_back(
                        integral ? Value{checked_axiom_int(
                                       static_cast<long double>(std::get<std::int64_t>(left)) *
                                       std::get<std::int64_t>(right))}
                                 : Value{a * b});
                    break;
                case bytecode::OpCode::divide:
                    if (b == 0.0)
                        throw SourceError("division by zero");
                    stack.push_back(a / b);
                    break;
                case bytecode::OpCode::modulo: {
                    auto divisor = std::get<std::int64_t>(right);
                    if (divisor == 0)
                        throw SourceError("modulo by zero");
                    stack.push_back(std::get<std::int64_t>(left) % divisor);
                    break;
                }
                case bytecode::OpCode::equal:
                    stack.push_back(a == b);
                    break;
                case bytecode::OpCode::not_equal:
                    stack.push_back(a != b);
                    break;
                case bytecode::OpCode::less:
                    stack.push_back(a < b);
                    break;
                case bytecode::OpCode::less_equal:
                    stack.push_back(a <= b);
                    break;
                case bytecode::OpCode::greater:
                    stack.push_back(a > b);
                    break;
                case bytecode::OpCode::greater_equal:
                    stack.push_back(a >= b);
                    break;
                default:
                    throw SourceError("unsupported opcode");
                }
            }
            }
        } catch (const SourceError &error) {
            if (manual) {
                restore_manual();
                report_instruction(nullptr, &error);
                continue;
            }
            if (hooks_.fault && error.mark_debug_reported())
                hooks_.fault(error);
            report_instruction(nullptr, &error);
            if (!handle_error(error)) {
                auto message = error.message() + "\n  at " + bytecode::function_label(program_, f) +
                               " pc=" + std::to_string(pc - 1);
                SourceError propagated(std::move(message), error.line(), error.column(),
                                       error.object(), error.original_message());
                if (hooks_.fault)
                    (void)propagated.mark_debug_reported();
                throw propagated;
            }
            continue;
        } catch (const std::exception &error) {
            if (manual) {
                restore_manual();
                report_instruction(nullptr, &error);
                continue;
            }
            if (hooks_.fault)
                hooks_.fault(error);
            report_instruction(nullptr, &error);
            SourceError wrapped(error.what());
            if (!handle_error(wrapped)) {
                if (hooks_.fault) {
                    (void)wrapped.mark_debug_reported();
                    throw wrapped;
                }
                throw;
            }
            continue;
        }
        if (manual && stack.size() > f.max_stack) {
            restore_manual();
            const std::runtime_error error("manual instruction exceeds frame stack limit");
            report_instruction(nullptr, &error);
        } else {
            report_instruction(nullptr, nullptr);
        }
    }
    throw SourceError("function ended without return");
}

std::string format_source_warning(std::string_view source, const SourceWarning &warning,
                                  std::string_view path) {
    SourceError error(warning.message, warning.line, warning.column);
    auto text = format_source_diagnostic(source, error, path);
    if (const auto at = text.find(": error:"); at != std::string::npos)
        text.replace(at, 8, ": warning:");
    const auto marker = text.rfind('\n');
    if (marker != std::string::npos)
        for (auto at = marker + 1; at < text.size(); ++at)
            if (text[at] == '~')
                text[at] = '^';
    return text;
}

std::string format_source_diagnostic(std::string_view source, const SourceError &error,
                                     std::string_view path) {
    std::ostringstream out;
    if (!path.empty())
        out << path << ':';
    if (error.has_location())
        out << error.line() << ':' << error.column() << ": ";
    out << "error: " << error.message();
    if (!error.has_location())
        return out.str();
    std::size_t begin{}, line_number = 1;
    while (line_number < error.line() && begin < source.size()) {
        auto next = source.find('\n', begin);
        if (next == std::string_view::npos)
            return out.str();
        begin = next + 1;
        ++line_number;
    }
    auto end = source.find('\n', begin);
    if (end == std::string_view::npos)
        end = source.size();
    if (end > begin && source[end - 1] == '\r')
        --end;
    const auto line = source.substr(begin, end - begin);
    const auto column = std::min<std::size_t>(error.column() ? error.column() - 1 : 0, line.size());
    const auto diagnostic_part = [](char value) {
        return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') ||
               (value >= '0' && value <= '9') || value == '_' || value == ':' || value == '$';
    };
    std::size_t length = 1;
    if (column + 1 < line.size() &&
        (line.substr(column, 2) == "<<" || line.substr(column, 2) == ">>"))
        length = 2;
    else if (column < line.size() && diagnostic_part(line[column]))
        while (column + length < line.size() && diagnostic_part(line[column + length]))
            ++length;
    const auto width = std::to_string(error.line()).size();
    out << '\n'
        << std::string(width, ' ') << " |\n"
        << error.line() << " | " << line << '\n'
        << std::string(width, ' ') << " | " << std::string(column, '-') << std::string(length, '~');
    return out.str();
}

bytecode::Program compile_source(std::string_view source, std::vector<SourceWarning> *warnings) {
    Parser p(Lexer(source).scan());
    auto ast = p.parse();
    for (const auto &item : ast.imports) {
        if (!item.dynamic_path.empty())
            continue;
        const auto &name = item.name;
        if (item.source == ImportSource::file || item.source == ImportSource::local)
            throw SourceError("file and local imports require compile_file");
        if (name == "std")
            install_std(ast);
        else if (name == "cpp")
            install_cpp(ast);
        else if (name == "os")
            install_os(ast);
        else
            throw SourceError("external imports require compile_file");
    }
    install_core(ast);
    TypeChecker{}.check(ast);
    if (warnings)
        *warnings = ast.warnings;
    Optimizer{}.optimize(ast);
    return Compiler{}.compile(ast);
}

namespace {
std::string symbol_text(ModuleAst &module, std::string_view origin = {});

struct LoadedModule {
    ModuleAst module;
    bool root_exported{};
    std::string root_symbols;
};

std::vector<std::string> split_type_list(const std::string &text) {
    std::vector<std::string> result;
    std::size_t begin{};
    int angle{}, square{};
    for (std::size_t i = 0; i <= text.size(); ++i) {
        const char value = i < text.size() ? text[i] : ',';
        if (value == '<')
            ++angle;
        else if (value == '>')
            --angle;
        else if (value == '[')
            ++square;
        else if (value == ']')
            --square;
        else if (value == ',' && angle == 0 && square == 0) {
            result.push_back(text.substr(begin, i - begin));
            begin = i + 1;
        }
    }
    return result;
}

Type symbol_type(std::string text) {
    if (text == "unsigned int")
        return Type::unsigned_integer;
    if (text == "unsigned float")
        return Type::unsigned_floating;
    if (text.ends_with("?"))
        return Type::nullable(symbol_type(text.substr(0, text.size() - 1)));
    if (text.starts_with("fhandle<") && text.ends_with(">")) {
        std::vector<Type> signature;
        for (auto &item : split_type_list(text.substr(8, text.size() - 9)))
            signature.push_back(symbol_type(item));
        return Type::function_handle(std::move(signature));
    }
    if (text == "container")
        return Type::container();
    if (text.starts_with("container<") && text.ends_with(">")) {
        std::vector<std::string> allowed;
        for (auto &item : split_type_list(text.substr(10, text.size() - 11)))
            allowed.push_back(symbol_type(item).display());
        return Type::container(std::move(allowed));
    }
    if (text.starts_with("List<") && text.ends_with(">"))
        return Type::list(symbol_type(text.substr(5, text.size() - 6)));
    if (text.starts_with("handle<") && text.ends_with(">"))
        return Type::handle(symbol_type(text.substr(7, text.size() - 8)));
    if (text.ends_with("]")) {
        auto open = text.rfind('[');
        if (open == std::string::npos)
            throw SourceError("invalid symbol array type: " + text);
        auto element = symbol_type(text.substr(0, open));
        auto length = text.substr(open + 1, text.size() - open - 2);
        return Type::array(std::move(element),
                           length.empty() ? std::nullopt
                                          : std::optional<std::uint32_t>{
                                                static_cast<std::uint32_t>(std::stoul(length))});
    }
    if (text == "int")
        return Type::integer;
    if (text == "float")
        return Type::floating;
    if (text == "bool")
        return Type::boolean;
    if (text == "str")
        return Type::string;
    if (text == "byte")
        return Type::byte;
    if (text == "void")
        return Type::void_type;
    const auto opening = text.find('<');
    if (opening != std::string::npos && text.ends_with(">"))
        return Type::model(text.substr(0, opening),
                           symbol_type(text.substr(opening + 1, text.size() - opening - 2)));
    return Type::custom(std::move(text));
}

std::vector<std::string> split_fields(const std::string &line, char delimiter) {
    std::vector<std::string> result;
    std::size_t begin{};
    while (true) {
        auto end = line.find(delimiter, begin);
        result.push_back(line.substr(begin, end == std::string::npos ? end : end - begin));
        if (end == std::string::npos)
            return result;
        begin = end + 1;
    }
}

std::string hex_text(std::string_view value) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(value.size() * 2);
    for (unsigned char byte : value) {
        result.push_back(digits[byte >> 4]);
        result.push_back(digits[byte & 15]);
    }
    return result;
}

std::string unhex_text(std::string_view value) {
    if (value.size() % 2)
        throw SourceError("invalid hex text in symbol file");
    auto digit = [](char c) -> unsigned {
        if (c >= '0' && c <= '9')
            return static_cast<unsigned>(c - '0');
        if (c >= 'a' && c <= 'f')
            return static_cast<unsigned>(c - 'a' + 10);
        if (c >= 'A' && c <= 'F')
            return static_cast<unsigned>(c - 'A' + 10);
        throw SourceError("invalid hex text in symbol file");
    };
    std::string result;
    result.reserve(value.size() / 2);
    for (std::size_t i = 0; i < value.size(); i += 2)
        result.push_back(static_cast<char>((digit(value[i]) << 4) | digit(value[i + 1])));
    return result;
}

std::string global_literal(const GlobalAst &global) {
    if (dynamic_cast<NoneExpr *>(global.initializer.get()))
        return "n:";
    auto *literal = dynamic_cast<LiteralExpr *>(global.initializer.get());
    if (!literal)
        throw SourceError("exported global const initializer must be a literal: " + global.name,
                          global.line, global.column);
    if (auto *value = std::get_if<std::int64_t>(&literal->value))
        return "i:" + std::to_string(*value);
    if (auto *value = std::get_if<double>(&literal->value)) {
        std::ostringstream text;
        text << std::setprecision(17) << *value;
        return "f:" + text.str();
    }
    if (auto *value = std::get_if<bool>(&literal->value))
        return std::string("b:") + (*value ? '1' : '0');
    return std::string(literal->object_string ? "S:" : "s:") +
           hex_text(std::get<std::string>(literal->value));
}

std::string_view canonical_symbol_kind(std::string_view kind) {
    // Legacy symbol files remain readable, but newly emitted tags are ASCII.
    if (kind == "空间") {
        return "class";
    }
    if (kind == "枚举") {
        return "enum";
    }
    if (kind == "成员") {
        return "member";
    }
    if (kind == "方法") {
        return "method";
    }
    if (kind == "静态方法") {
        return "static_method";
    }
    if (kind == "函数") {
        return "function";
    }
    return kind;
}

void import_symbols(const std::filesystem::path &path, const std::string &library,
                    const std::string &origin, ModuleAst &module) {
    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw SourceError("cannot open symbol file: " + path.string());
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line == "__compile_time__|source_required||void|") {
            continue;
        }
        auto fields = split_fields(line, '|');
        if (fields.size() != 5) {
            throw SourceError("invalid symbol line in " + path.string() + ": " + line);
        }
        fields[0] = detail::decode_symbol_field(std::move(fields[0]));
        fields[2] = detail::decode_symbol_field(std::move(fields[2]));
        constexpr std::string_view withobj_suffix = "_withobj";
        auto kind = canonical_symbol_kind(fields[1]);
        const bool withobj = kind.ends_with(withobj_suffix);
        if (withobj)
            kind.remove_suffix(withobj_suffix.size());
        if (kind == "alias") {
            module.aliases.push_back({fields[0], symbol_type(fields[3]), 0, 0, origin});
            continue;
        }
        if (kind == "global") {
            auto metadata = split_fields(fields[4], ',');
            if (metadata.size() != 2 || metadata[1].size() < 2 || metadata[1][1] != ':') {
                throw SourceError("invalid global symbol: " + fields[0]);
            }
            GlobalAst global;
            global.name = fields[0];
            global.namespace_name = metadata[0];
            global.origin = origin;
            global.type = symbol_type(fields[3]);
            global.constant = true;
            if (metadata[1] == "n:") {
                if (!global.type.is_nullable())
                    throw SourceError("None global requires nullable type: " + global.name);
                global.initializer = std::make_unique<NoneExpr>();
                module.globals.push_back(std::move(global));
                continue;
            }
            auto literal = std::make_unique<LiteralExpr>();
            auto payload = metadata[1].substr(2);
            switch (metadata[1][0]) {
            case 'i':
                literal->value = std::stoll(payload);
                break;
            case 'f':
                literal->value = std::stod(payload);
                break;
            case 'b':
                literal->value = payload == "1";
                break;
            case 'S':
                literal->object_string = true;
                [[fallthrough]];
            case 's':
                literal->value = unhex_text(payload);
                break;
            default:
                throw SourceError("invalid global literal tag: " + fields[0]);
            }
            global.initializer = std::move(literal);
            module.globals.push_back(std::move(global));
            continue;
        }
        if (kind == "class" || kind == "enum") {
            SpaceAst space;
            space.name = fields[0];
            space.unsigned_class = fields[4].starts_with("unsigned,");
            space.base_name = space.unsigned_class ? fields[4].substr(9) : fields[4];
            space.visibility = Visibility::public_access;
            space.non_type = true;
            space.enumeration = kind == "enum";
            module.spaces.push_back(std::move(space));
            continue;
        }
        if (kind == "friend_function" || kind == "friend_class" || kind == "friend_method") {
            auto space = std::find_if(module.spaces.begin(), module.spaces.end(),
                                      [&](const SpaceAst &candidate) {
                                          return candidate.name == fields[0];
                                      });
            if (space == module.spaces.end()) {
                throw SourceError("friend appears before its space symbol: " + fields[0]);
            }
            FriendAst item;
            item.kind = kind == "friend_function" ? FriendKind::function
                        : kind == "friend_class"  ? FriendKind::class_type
                                                  : FriendKind::method;
            item.target = fields[4];
            if (item.kind == FriendKind::method) {
                auto separator = item.target.rfind("::");
                if (separator == std::string::npos) {
                    throw SourceError("invalid friend method symbol: " + fields[0]);
                }
                item.member = item.target.substr(separator + 2);
                item.target.resize(separator);
            }
            space->friends.push_back(std::move(item));
            continue;
        }
        if (kind == "member" || kind == "override_member") {
            auto separator = fields[0].find('.');
            if (separator == std::string::npos) {
                throw SourceError("invalid member symbol name: " + fields[0]);
            }
            auto owner = fields[0].substr(0, separator);
            auto space = std::find_if(module.spaces.begin(), module.spaces.end(),
                                      [&](const SpaceAst &candidate) {
                                          return candidate.name == owner;
                                      });
            if (space == module.spaces.end()) {
                throw SourceError("member appears before its space symbol: " + fields[0]);
            }
            auto metadata = split_fields(fields[4], ',');
            if (metadata.size() < 2 || metadata.size() > 3) {
                throw SourceError("invalid member metadata: " + fields[0]);
            }
            SpaceMember member;
            member.name = fields[0].substr(separator + 1);
            member.type = symbol_type(fields[3]);
            member.visibility = kind == "override_member"  ? Visibility::override_access
                                : metadata[0] == "private" ? Visibility::private_access
                                : metadata[0] == "static"  ? Visibility::static_access
                                                           : Visibility::public_access;
            member.constant = metadata[1] == "1";
            if (metadata.size() == 3) {
                auto initializer = std::make_unique<LiteralExpr>();
                initializer->value = std::stoll(metadata[2]);
                member.initializer = std::move(initializer);
            }
            space->members.push_back(std::move(member));
            continue;
        }
        FunctionAst function;
        function.result = symbol_type(fields[3]);
        function.external_library = library;
        function.external_symbol = fields[2];
        function.origin = origin;
        function.visibility = Visibility::public_access;
        if (function.external_symbol.empty()) {
            throw SourceError("missing shorthand symbol: " + fields[0]);
        }
        if (!fields[4].empty()) {
            auto parameters = split_type_list(fields[4]);
            for (std::size_t index = 0; index < parameters.size(); ++index) {
                function.parameters.push_back(
                    {"arg" + std::to_string(index), symbol_type(parameters[index])});
            }
        }
        if (kind == "function" || kind == "free_operator") {
            function.name = fields[0];
            function.operator_result = kind == "free_operator";
            module.functions.push_back(std::move(function));
            continue;
        }
        const auto private_tag = kind == "private_method" || kind == "private_static_method" ||
                                 kind == "private_operator_left" ||
                                 kind == "private_operator_right";
        const auto scoped_tag = kind == "static_method" || kind == "private_static_method";
        const auto scoped_name = fields[0].find("::") != std::string::npos;
        auto separator = fields[0].find(scoped_name ? "::" : ".");
        if (separator == std::string::npos) {
            throw SourceError("invalid method symbol name: " + fields[0]);
        }
        auto owner = fields[0].substr(0, separator);
        function.owner = owner;
        function.name = fields[0].substr(separator + (scoped_name ? 2 : 1));
        if (withobj) {
            if (scoped_name ||
                (kind != "method" && kind != "private_method" && kind != "override_method"))
                throw SourceError("invalid @withobj method symbol: " + fields[0]);
            function.annotations.push_back({"withobj", 0, 0});
        }
        if (function.name == "null")
            function.operator_result = true;
        function.visibility = private_tag                 ? Visibility::private_access
                              : kind == "override_method" ? Visibility::override_access
                              : scoped_tag                ? Visibility::static_access
                                                          : Visibility::public_access;
        if (kind == "operator_left" || kind == "operator_right" ||
            kind == "private_operator_left" || kind == "private_operator_right") {
            function.operator_result = true;
            function.self_parameter_index = kind.ends_with("left") ? 0u : 1u;
        }
        auto space = std::find_if(module.spaces.begin(), module.spaces.end(),
                                  [&](const SpaceAst &candidate) {
                                      return candidate.name == owner;
                                  });
        if (space == module.spaces.end()) {
            throw SourceError("method appears before its space symbol: " + fields[0]);
        }
        if (function.name == "init") {
            space->non_type = false;
        }
        space->methods.push_back(std::move(function));
    }
    for (auto &space : module.spaces)
        for (auto &method : space.methods)
            method.non_type_owner = space.non_type;
}

std::string trim_copy(std::string value) {
    auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

Type c_header_type(std::string value) {
    value = trim_copy(std::move(value));
    if (value.starts_with("const "))
        value = trim_copy(value.substr(6));
    if (value == "Axiom::Int" || value == "int64_t" || value == "std::int64_t" ||
        value == "long long")
        return Type::integer;
    if (value == "Axiom::Byte" || value == "uint8_t" || value == "std::uint8_t")
        return Type::byte;
    if (value == "Axiom::Float" || value == "double" || value == "float")
        return Type::floating;
    if (value == "Axiom::Bool" || value == "bool")
        return Type::boolean;
    if (value == "Axiom::Str" || value == "Axiom::String" || value == "const char*" ||
        value == "char const*" || value == "char*")
        return Type::string;
    if (value == "Axiom::Void" || value == "void")
        return Type::void_type;
    throw SourceError("unsupported C extension type in header: " + value);
}

void import_c_header(const std::filesystem::path &header, const std::string &library_file,
                     const std::string &owner, ModuleAst &module) {
    std::ifstream input(header, std::ios::binary);
    if (!input)
        throw SourceError("cannot open C extension header: " + header.string());
    std::string text(std::istreambuf_iterator<char>(input), {});
    text = std::regex_replace(text, std::regex(R"(/\*[\s\S]*?\*/|//[^\r\n]*)"), "");
    SpaceAst space;
    space.name = owner;
    space.non_type = true;
    space.visibility = Visibility::public_access;
    const std::regex declaration(
        R"((?:AXIOM_C_EXPORT|extern\s+"C"(?:\s+__declspec\s*\(\s*dllexport\s*\))?)\s+([A-Za-z_][A-Za-z0-9_:]*(?:\s+const)?\s*\*?)\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(([^)]*)\)\s*;)");
    for (std::sregex_iterator it(text.begin(), text.end(), declaration), end; it != end; ++it) {
        FunctionAst function;
        function.owner = owner;
        function.name = (*it)[2].str();
        if (function.name.starts_with("_F"))
            continue;
        function.result = c_header_type((*it)[1].str());
        function.visibility = Visibility::static_access;
        function.non_type_owner = true;
        function.c_external = true;
        function.external_library = library_file;
        auto arguments = trim_copy((*it)[3].str());
        if (!arguments.empty() && arguments != "void") {
            for (auto field : split_fields(arguments, ',')) {
                field = trim_copy(std::move(field));
                auto split = field.find_last_of(" \t");
                auto type_text = split == std::string::npos ? field : field.substr(0, split);
                function.parameters.push_back(
                    {"arg" + std::to_string(function.parameters.size()), c_header_type(type_text)});
            }
        }
        space.methods.push_back(std::move(function));
    }
    if (space.methods.empty())
        throw SourceError(
            "C extension header contains no AXIOM_C_EXPORT or extern \"C\" declarations: " +
            header.string());
    module.spaces.push_back(std::move(space));
}

LoadedModule load_linked_module(const std::filesystem::path &source,
                                const std::vector<std::filesystem::path> &library_paths,
                                ImportPriority priority = ImportPriority::default_order,
                                std::optional<std::string_view> root_source = std::nullopt) {
    enum class Visit {
        visiting,
        done
    };
    std::unordered_map<std::string, Visit> visits;
    std::unordered_set<std::string> imported_interfaces;
    LoadedModule result;
    auto read = [&](const std::filesystem::path &path) {
        if (root_source &&
            std::filesystem::weakly_canonical(path) == std::filesystem::weakly_canonical(source))
            return std::string(*root_source);
        std::ifstream input(path, std::ios::binary);
        if (!input)
            throw SourceError("cannot open source file: " + path.string());
        std::ostringstream text;
        text << input.rdbuf();
        return text.str();
    };
    auto append_unique = [](std::vector<std::filesystem::path> &values,
                            const std::filesystem::path &value) {
        auto normalized = value.lexically_normal();
        if (std::find(values.begin(), values.end(), normalized) == values.end())
            values.push_back(std::move(normalized));
    };
    auto standard_directories = [&]() {
        std::vector<std::filesystem::path> directories;
        for (const auto &directory : library_paths)
            if (directory.filename() == "std")
                append_unique(directories, directory);
        append_unique(directories, std::filesystem::current_path() / "std");
        return directories;
    };
    std::function<void(const std::filesystem::path &, bool, const std::string &, bool)> load;
    load = [&](const std::filesystem::path &path, bool root, const std::string &origin,
               bool file_link) {
        auto absolute = std::filesystem::weakly_canonical(path);
        auto key = absolute.generic_string();
        if (auto state = visits.find(key); state != visits.end()) {
            if (state->second == Visit::visiting)
                throw SourceError("circular import detected at: " + key);
            return;
        }
        visits.emplace(key, Visit::visiting);
        Parser parser(Lexer(read(absolute)).scan());
        auto module = parser.parse();
        if (root) {
            result.root_exported = module.exported;
        }
        if (!root && !file_link && !module.exported)
            throw SourceError("imported library does not begin with export: " + key);
        for (const auto &item : module.imports) {
            if (item.source != ImportSource::file)
                result.module.direct_imports[origin].insert(item.name);
            if (!item.dynamic_path.empty()) {
                result.module.imports.push_back(item);
                continue;
            }
            const auto &name = item.name;
            if (item.source != ImportSource::local && item.source != ImportSource::file) {
                if (name == "std") {
                    install_std(result.module);
                    continue;
                }
                if (name == "cpp") {
                    install_cpp(result.module);
                    continue;
                }
                if (name == "os") {
                    install_os(result.module);
                    continue;
                }
            }
            std::vector<std::filesystem::path> directories;
            if (item.source == ImportSource::local || item.source == ImportSource::file)
                append_unique(directories, absolute.parent_path());
            else if (item.source == ImportSource::standard)
                directories = standard_directories();
            else {
                directories = standard_directories();
                for (const auto &directory : library_paths)
                    append_unique(directories, directory);
                append_unique(directories, absolute.parent_path());
                append_unique(directories, std::filesystem::current_path() / "src" / "Clib");
                append_unique(directories, std::filesystem::current_path() / "Clib");
            }
            if (item.source == ImportSource::file) {
                auto linked = absolute.parent_path() / (name + ".ax");
                if (!std::filesystem::is_regular_file(linked))
                    throw SourceError("linked source file not found: " + linked.string());
                load(linked, false, origin, true);
                continue;
            }
            auto load_header = [&] {
                for (const auto &directory : directories) {
                    const auto declaration_file = directory / (name + ".axi");
                    if (!std::filesystem::is_regular_file(declaration_file))
                        continue;
                    const auto interface_key =
                        name + '\x1f' +
                        std::filesystem::weakly_canonical(declaration_file).generic_string();
                    if (imported_interfaces.contains(interface_key)) {
                        return true;
                    }
                    ModuleAst declarations;
                    try {
                        Parser declaration_parser(Lexer(read(declaration_file)).scan());
                        declarations = declaration_parser.parse_interface(name);
                    } catch (const SourceError &error) {
                        throw SourceError(format_source_diagnostic(read(declaration_file), error,
                                                                   declaration_file.string()));
                    }
                    for (auto &function : declarations.functions) {
                        function.origin = name;
                        function.source_path = declaration_file.string();
                        result.module.functions.push_back(std::move(function));
                    }
                    for (auto &dependency : declarations.imports)
                        result.module.imports.push_back(std::move(dependency));
                    imported_interfaces.insert(interface_key);
                    return true;
                }
                return false;
            };
            auto load_symbols = [&] {
                for (const auto &directory : directories) {
                    auto symbols = directory / (name + ".symbol"),
                         binary = directory / (name + ".axbin");
                    if (std::filesystem::is_regular_file(symbols)) {
                        if (read(symbols).find("__compile_time__|source_required||void|") !=
                            std::string::npos) {
                            auto body = directory / (name + ".ax");
                            if (!std::filesystem::is_regular_file(body))
                                throw SourceError("inline/const library requires source body: " +
                                                  body.string());
                            load(body, false, name, false);
                        } else {
                            if (!std::filesystem::is_regular_file(binary))
                                throw SourceError("library binary missing beside symbol file: " +
                                                  binary.string());
                            import_symbols(symbols, binary.filename().string(), name,
                                           result.module);
                        }
                        return true;
                    }
                }
                return false;
            };
            auto load_c_header = [&] {
                for (const auto &directory : directories) {
                    std::filesystem::path binary;
                    for (const auto &candidate : std::array{
                             directory / (name + ".dll"), directory / ("lib" + name + ".dylib"),
                             directory / (name + ".dylib"), directory / ("lib" + name + ".so"),
                             directory / (name + ".so"), directory / "bin" / (name + ".dll"),
                             directory / "bin" / ("lib" + name + ".so")})
                        if (std::filesystem::is_regular_file(candidate)) {
                            binary = candidate;
                            break;
                        }
                    std::filesystem::path header;
                    for (const auto &candidate :
                         std::array{directory / "include" / (name + ".hpp"),
                                    directory / "include" / (name + ".h"),
                                    directory / (name + ".hpp"), directory / (name + ".h")})
                        if (std::filesystem::is_regular_file(candidate)) {
                            header = candidate;
                            break;
                        }
                    if (!binary.empty() || !header.empty()) {
                        if (binary.empty())
                            throw SourceError("C extension dynamic library missing for import: " +
                                              name);
                        if (header.empty())
                            throw SourceError("C extension header missing for import: " + name);
                        import_c_header(header, binary.filename().string(), name, result.module);
                        return true;
                    }
                }
                return false;
            };
            auto load_source = [&] {
                for (const auto &directory : directories) {
                    const auto candidate = directory / (name + ".ax");
                    if (std::filesystem::is_regular_file(candidate)) {
                        load(candidate, false, name, false);
                        return true;
                    }
                }
                return false;
            };
            const bool source_available =
                std::any_of(directories.begin(), directories.end(), [&](const auto &directory) {
                    return std::filesystem::is_regular_file(directory / (name + ".ax"));
                });
            const auto load_kind = [&](ImportPriority kind) {
                switch (kind) {
                case ImportPriority::source:
                    return load_source();
                case ImportPriority::header:
                    return load_header();
                case ImportPriority::c_header:
                    return load_c_header();
                case ImportPriority::symbol:
                    return load_symbols();
                default:
                    return false;
                }
            };
            if (load_kind(priority) ||
                (priority != ImportPriority::header && !source_available && load_header()) ||
                (priority != ImportPriority::symbol && load_symbols()) ||
                (priority != ImportPriority::c_header && load_c_header()) ||
                (priority != ImportPriority::source && load_source()))
                continue;
            throw SourceError((item.source == ImportSource::standard
                                   ? "standard library not found: "
                               : item.source == ImportSource::local ? "local library not found: "
                                                                    : "library not found: ") +
                              name);
        }
        if (!result.module.aliases.empty()) {
            Parser resolved_parser(Lexer(read(absolute)).scan(), result.module.aliases);
            module = resolved_parser.parse();
        }
        for (auto &global : module.globals)
            global.origin = origin;
        for (auto &function : module.functions) {
            function.origin = origin;
            function.source_path = absolute.string();
        }
        for (auto *collection : {&module.spaces, &module.models})
            for (auto &space : *collection) {
                space.origin = origin;
                space.source_path = absolute.string();
                for (auto &method : space.methods) {
                    method.origin = origin;
                    method.source_path = absolute.string();
                }
            }
        for (auto &alias : module.aliases) {
            alias.origin = origin;
            result.module.aliases.push_back(std::move(alias));
        }
        const bool include_all = root || file_link;
        for (auto &global : module.globals)
            result.module.globals.push_back(std::move(global));
        for (auto &function : module.functions)
            result.module.functions.push_back(std::move(function));
        for (auto &space : module.spaces)
            if (include_all || space.visibility == Visibility::public_access)
                result.module.spaces.push_back(std::move(space));
        for (auto &space : module.models)
            if (include_all || space.visibility == Visibility::public_access)
                result.module.models.push_back(std::move(space));
        visits[key] = Visit::done;
    };
    load(source, true, "__root", false);
    result.module.restrict_imports = true;
    apply_declaration_moves(result.module);
    if (result.root_exported)
        result.root_symbols = symbol_text(result.module, "__root");
    install_core(result.module);
    return result;
}

std::string symbol_text(ModuleAst &module, std::string_view origin) {
    prepare_compile_time_globals(module);
    std::ostringstream output;
    for (const auto &alias : module.aliases)
        if (origin.empty() || alias.origin == origin)
            output << alias.name << "|alias||" << alias.type.display() << "|\n";
    bool source_required = std::any_of(
        module.functions.begin(), module.functions.end(), [&](const FunctionAst &function) {
            if (!origin.empty() && function.origin != origin)
                return false;
            return data_annotation(function.annotations, "database") ||
                   data_annotation(function.annotations, "datamove") || function.generic_template ||
                   function.inline_function || function.const_function ||
                   !function.model_parameter.empty();
        });
    for (const auto &space : module.spaces)
        if (origin.empty() || space.origin == origin)
            source_required =
                source_required || data_annotation(space.annotations, "database") ||
                std::any_of(space.methods.begin(), space.methods.end(),
                            [](const FunctionAst &function) {
                                return function.inline_function || function.const_function;
                            });
    source_required =
        source_required ||
        std::any_of(module.models.begin(), module.models.end(), [&](const auto &model) {
            return origin.empty() || model.origin == origin;
        });
    if (source_required)
        output << "__compile_time__|source_required||void|\n";
    for (const auto &global : module.globals)
        if (origin.empty() || global.origin == origin)
            output << global.name << "|global|_G" << global.name << '|' << global.type.display()
                   << '|' << global.namespace_name << ',' << global_literal(global) << '\n';
    for (const auto &function : module.functions) {
        if ((!origin.empty() && function.origin != origin) ||
            function.visibility != Visibility::public_access || function.generic_template)
            continue;
        std::vector<Type> types;
        for (const auto &parameter : function.parameters)
            types.push_back(parameter.type);
        output << detail::encode_symbol_field(function.name) << '|'
               << ((is_binary_operator_name(function.name) || is_unary_operator_name(function.name))
                       ? "free_operator"
                       : "function")
               << '|' << detail::encode_symbol_field(ast_function_symbol(function)) << '|'
               << function.result.display() << '|';
        for (std::size_t index = 0; index < types.size(); ++index) {
            if (index)
                output << ',';
            output << types[index].display();
        }
        output << '\n';
    }
    for (const auto &space : module.spaces) {
        if ((!origin.empty() && space.origin != origin) ||
            space.visibility != Visibility::public_access || space.dynamic_interface) {
            continue;
        }
        output << space.name << '|' << (space.enumeration ? "enum" : "class") << '|'
               << space_symbol(space.name) << '|' << space.name << '|'
               << (space.unsigned_class ? "unsigned," : "") << space.base_name << '\n';
        for (const auto &item : space.friends) {
            const auto tag = item.kind == FriendKind::function     ? "friend_function"
                             : item.kind == FriendKind::class_type ? "friend_class"
                                                                   : "friend_method";
            output << space.name << '|' << tag << "||void|" << item.target;
            if (item.kind == FriendKind::method) {
                output << "::" << item.member;
            }
            output << '\n';
        }
        for (const auto &member : space.members) {
            const auto access = member.visibility == Visibility::private_access    ? "private"
                                : member.visibility == Visibility::static_access   ? "static"
                                : member.visibility == Visibility::override_access ? "override"
                                                                                   : "public";
            output << space.name << '.' << member.name << '|'
                   << (member.visibility == Visibility::override_access ? "override_member"
                                                                        : "member")
                   << '|' << space_symbol(space.name) << symbol_separator << "_V" << member.name
                   << '|' << member.type.display() << '|' << access << ','
                   << (member.constant ? 1 : 0);
            if (space.enumeration && member.initializer) {
                output << ','
                       << std::get<std::int64_t>(
                              static_cast<LiteralExpr *>(member.initializer.get())->value);
            }
            output << '\n';
        }
        for (const auto &method : space.methods) {
            if (method.visibility == Visibility::private_access && space.friends.empty()) {
                continue;
            }
            std::vector<Type> types;
            for (const auto &parameter : method.parameters) {
                types.push_back(parameter.type);
            }
            const auto scoped_method = method.visibility == Visibility::static_access ||
                                       space.non_type || method.name == "null";
            std::string tag;
            if (method.self_parameter_index) {
                if (method.visibility == Visibility::private_access) {
                    tag = *method.self_parameter_index == 0 ? "private_operator_left"
                                                            : "private_operator_right";
                } else {
                    tag = *method.self_parameter_index == 0 ? "operator_left" : "operator_right";
                }
            } else if (method.visibility == Visibility::private_access) {
                tag = scoped_method ? "private_static_method" : "private_method";
            } else if (method.visibility == Visibility::override_access) {
                tag = "override_method";
            } else {
                tag = scoped_method ? "static_method" : "method";
            }
            if (std::any_of(method.annotations.begin(), method.annotations.end(),
                            [](const Annotation &a) {
                                return a.name == "withobj";
                            }))
                tag += "_withobj";
            output << detail::encode_symbol_field(space.name + (scoped_method ? "::" : ".") +
                                                  method.name)
                   << '|' << tag << '|' << detail::encode_symbol_field(ast_function_symbol(method))
                   << '|' << method.result.display() << '|';
            for (std::size_t index = 0; index < types.size(); ++index) {
                if (index != 0) {
                    output << ',';
                }
                output << types[index].display();
            }
            output << '\n';
        }
    }
    return output.str();
}
} // namespace

bytecode::Program compile_source_at(std::string_view source,
                                    const std::filesystem::path &source_path,
                                    const std::vector<std::filesystem::path> &library_paths,
                                    std::vector<SourceWarning> *warnings,
                                    const std::function<void(const ModuleAst &)> &inspect) {
    auto loaded =
        load_linked_module(source_path, library_paths, ImportPriority::default_order, source);
    TypeChecker{}.check(loaded.module, true);
    if (inspect)
        inspect(loaded.module);
    if (warnings)
        *warnings = loaded.module.warnings;
    Optimizer{}.optimize(loaded.module);
    return Compiler{}.compile(loaded.module, true);
}

bytecode::Program compile_file(const std::filesystem::path &source,
                               const std::vector<std::filesystem::path> &library_paths,
                               std::vector<SourceWarning> *warnings, ImportPriority priority) {
    return compile_file(source, library_paths, warnings, priority, false);
}

bytecode::Program compile_file(const std::filesystem::path &source,
                               const std::vector<std::filesystem::path> &library_paths,
                               std::vector<SourceWarning> *warnings, ImportPriority priority,
                               bool lto) {
    auto loaded = load_linked_module(source, library_paths, priority);
    TypeChecker{}.check(loaded.module, true);
    if (warnings)
        *warnings = loaded.module.warnings;
    Optimizer{}.optimize(loaded.module);
    auto program = Compiler{}.compile(loaded.module, true);
    if (lto)
        program =
            link_time_optimize(std::move(program), std::filesystem::absolute(source).parent_path(),
                               {false, {}, library_paths});
    return program;
}

LibraryArtifacts compile_library_file(const std::filesystem::path &source,
                                      const std::vector<std::filesystem::path> &library_paths,
                                      std::vector<SourceWarning> *warnings,
                                      ImportPriority priority) {
    return compile_library_file(source, library_paths, warnings, priority, false);
}

LibraryArtifacts compile_library_file(const std::filesystem::path &source,
                                      const std::vector<std::filesystem::path> &library_paths,
                                      std::vector<SourceWarning> *warnings, ImportPriority priority,
                                      bool lto) {
    auto loaded = load_linked_module(source, library_paths, priority);
    if (!loaded.root_exported)
        throw SourceError("library source must begin with export");
    TypeChecker{}.check(loaded.module, false);
    if (warnings)
        *warnings = loaded.module.warnings;
    Optimizer{}.optimize(loaded.module);
    auto program = Compiler{}.compile(loaded.module, false);
    if (lto) {
        std::vector<std::string> public_symbols;
        for (const auto &function : loaded.module.functions)
            if (function.origin == "__root" && function.visibility == Visibility::public_access &&
                !function.generic_template)
                public_symbols.push_back(ast_function_symbol(function));
        for (const auto &space : loaded.module.spaces)
            if (space.origin == "__root" && space.visibility == Visibility::public_access)
                for (const auto &method : space.methods)
                    if (!method.generic_template &&
                        (method.visibility != Visibility::private_access || !space.friends.empty()))
                        public_symbols.push_back(ast_function_symbol(method));
        program =
            link_time_optimize(std::move(program), std::filesystem::absolute(source).parent_path(),
                               {true, std::move(public_symbols), library_paths});
    }
    return {std::move(program), std::move(loaded.root_symbols)};
}

ModuleAst load_aot_module_file(const std::filesystem::path &source,
                               const std::vector<std::filesystem::path> &library_paths) {
    auto loaded = load_linked_module(source, library_paths);
    TypeChecker{}.check(loaded.module, true);
    Optimizer{}.optimize(loaded.module);
    return std::move(loaded.module);
}

std::string assembly_function_symbol(const bytecode::Function &function,
                                     const std::vector<std::string> &signature) {
    if (signature.size() != static_cast<std::size_t>(function.parameter_count) + 1)
        throw SourceError("assembly signature parameter count mismatch: " + function.name);
    std::string declaration =
        "export; func " + function.name + ":public " + signature.front() + "(";
    for (std::size_t index = 1; index < signature.size(); ++index) {
        if (index > 1)
            declaration += ',';
        declaration += signature[index] + " arg" + std::to_string(index);
    }
    declaration += "){}";
    auto module = Parser(Lexer(declaration).scan()).parse();
    if (module.functions.size() != 1 || !module.spaces.empty() || !module.globals.empty() ||
        !module.imports.empty())
        throw SourceError("invalid assembly function signature");
    const auto &parsed = module.functions.front();
    if (parsed.parameters.size() != function.parameter_count ||
        static_cast<std::uint32_t>(parsed.result.kind) != function.return_type ||
        ast_function_symbol(parsed) != function.symbol)
        throw SourceError("assembly signature does not match .function: " + function.name);
    for (const auto &parameter : parsed.parameters)
        if (parameter.type == Type::void_type || parameter.type.is_generic())
            throw SourceError("assembly export requires concrete non-void parameters");
    if (parsed.result.is_generic())
        throw SourceError("assembly export requires a concrete return type");
    return symbol_text(module);
}
} // namespace axiom
