/*
 * Module: Registers language-visible built-in signatures and their stable
 * runtime dispatch identifiers.
 */

#include "language_internal.hpp"
#include "axiom/math_intrinsics.hpp"

namespace axiom::language_detail {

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
        // Append libm primitives without changing existing native IDs.
#define ADD_MATH(name, function, id, runtime_id) result.push_back("cpp." #name);
        AXIOM_MATH_UNARY_INTRINSICS(ADD_MATH)
        AXIOM_MATH_BINARY_INTRINSICS(ADD_MATH)
#undef ADD_MATH
        result.push_back("os.timestamp");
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
#define ADD_UNARY(name, function, id, runtime_id) \
    cpp.methods.push_back(method(#name, Type::floating, {Type::floating}, "cpp." #name));
    AXIOM_MATH_UNARY_INTRINSICS(ADD_UNARY)
#undef ADD_UNARY
#define ADD_BINARY(name, function, id, runtime_id) \
    cpp.methods.push_back(method(#name, Type::floating, {Type::floating, Type::floating}, "cpp." #name));
    AXIOM_MATH_BINARY_INTRINSICS(ADD_BINARY)
#undef ADD_BINARY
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
    os.methods.push_back(method("timestamp", Type::integer, "os.timestamp"));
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
    if (const auto *integer = std::get_if<std::uint64_t>(&value))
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
    scalar("$implicit_byte", Type::byte, {Type::integer}, "object.convert.int.byte");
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

} // namespace axiom::language_detail
