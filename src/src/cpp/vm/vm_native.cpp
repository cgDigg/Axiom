/*
 * Module: Dispatches stable native function identifiers to built-in
 * implementations and checks runtime argument contracts.
 */

#include "../language/language_internal.hpp"
#include "vm_internal.hpp"
#include "axiom/math_intrinsics.hpp"
#include <ctime>

namespace axiom {
using namespace language_detail;

/*
 * Dispatch built-in calls by stable numeric identifier; validate values before
 * performing host operations.
 */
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
    if (name == "cpp.abs") {
        const auto value = std::get<std::int64_t>(args.at(0));
        if (value == INT64_MIN)
            throw SourceError("int value out of range");
        return std::abs(value);
    }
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
#define VM_UNARY(name_id, function, id, runtime_id) \
    if (name == "cpp." #name_id) return std::function(number(args.at(0)));
    AXIOM_MATH_UNARY_INTRINSICS(VM_UNARY)
#undef VM_UNARY
#define VM_BINARY(name_id, function, id, runtime_id) \
    if (name == "cpp." #name_id) return std::function(number(args.at(0)), number(args.at(1)));
    AXIOM_MATH_BINARY_INTRINSICS(VM_BINARY)
#undef VM_BINARY
    if (name == "os.timestamp")
        return static_cast<std::int64_t>(std::time(nullptr));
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
    if (name == "object.convert.byte.int")
        return std::get<std::int64_t>(args.at(0));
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

} // namespace axiom
