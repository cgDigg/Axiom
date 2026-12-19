/*
 * Module: Provides shared type predicates and checked scalar operations used
 * by compiler and interpreter.
 */

#include "language_internal.hpp"

namespace axiom::language_detail {

bool contains_generic(const Type &type) {
    if (!type.model_name.empty())
        return contains_generic(type.signature.at(0));
    return type.is_generic() || ((type.is_array() || type.is_handle() || type.is_nullable()) &&
                                 contains_generic(type.element_type()));
}

std::optional<std::string_view> binary_operator_spelling(std::string_view name) {
    static constexpr std::array<std::string_view, 26> names{
        "+",  "-",   "*",  "/",   "%", "==", "!=", "<", ">",  "<=", ">=", "=<", "=>",
        "[]", "and", "or", "not", "&", "|",  "^",  "!", "<<", ">>", "()", "=", "->"};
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

double number(const Value &v) {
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

} // namespace axiom::language_detail
