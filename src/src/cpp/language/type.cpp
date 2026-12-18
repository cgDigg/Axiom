/*
 * Module: Implements structural type representation, canonical names and
 * mangling codes used by symbol resolution.
 */

#include "language_internal.hpp"

namespace axiom {
using namespace language_detail;

const Type Type::unsigned_integer{TypeKind::integer, "unsigned int", std::nullopt};
const Type Type::unsigned_floating{TypeKind::floating, "unsigned float", std::nullopt};
const Type Type::integer{TypeKind::integer, "int", std::nullopt};
const Type Type::floating{TypeKind::floating, "float", std::nullopt};
const Type Type::boolean{TypeKind::boolean, "bool", std::nullopt};
const Type Type::string{TypeKind::string, "str", std::nullopt};
const Type Type::byte{TypeKind::byte, "byte", std::nullopt};
const Type Type::void_type{TypeKind::void_type, "void", std::nullopt};

/*
 * Canonicalize a named type before using it in lookup or signature generation.
 */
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

/*
 * Carry the concrete argument together with the template name so instantiated
 * types have distinct identities.
 */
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

/*
 * Preserve optional fixed capacity separately from the element type.
 */
Type Type::array(Type element, std::optional<std::uint32_t> size) {
    if (element.kind == TypeKind::void_type)
        throw SourceError("void array is invalid");
    Type result{TypeKind::array, element.display(), size, element.qualifier};
    result.allowed_types = element.allowed_types;
    result.signature.push_back(std::move(element));
    return result;
}

/*
 * Create a homogeneous dynamic sequence type. Reject unsupported nested
 * sequence combinations here.
 */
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

/*
 * Represent the optional wrapper separately from its contained type so
 * assignment checks remain directional.
 */
Type Type::nullable(Type element) {
    if (element == void_type || element.is_nullable() || element.is_handle())
        throw SourceError("nullable requires a non-void, non-handle, non-nullable type");
    Type result{TypeKind::nullable, element.display(), std::nullopt};
    result.signature.push_back(std::move(element));
    return result;
}

/*
 * Unwrap the structural element type for operations that require a single
 * contained type.
 */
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

/*
 * Encode the canonical type into the compact symbol representation used by
 * libraries and the linker.
 */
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

} // namespace axiom
