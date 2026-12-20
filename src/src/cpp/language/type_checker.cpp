/*
 * Module: Validates and annotates the AST, resolves calls and operators, and
 * expands generic declarations before lowering.
 */

#include "language_internal.hpp"
#include "compile_time.hpp"
#include "model_classes.hpp"
#include "using_namespaces.hpp"

namespace axiom {
using namespace language_detail;

/*
 * Build declaration lookup tables, resolve concrete signatures and validate
 * expressions and statements before bytecode emission.
 */
void TypeChecker::check(ModuleAst &module, bool require_main) {
    resolve_using(module);
    // Validate the source contract before copying or specializing declarations.
    auto validate_conversion = [](const FunctionAst &function) {
        if (!function.conversion_target)
            return;
        const auto &target = *function.conversion_target;
        if (target == Type::void_type || contains_generic(target))
            throw SourceError("conversion operator requires a concrete value result type",
                              function.line, function.column);
        if (target != function.result)
            throw SourceError("conversion target type must match the return type",
                              function.line, function.column);
    };
    for (const auto &function : module.functions)
        validate_conversion(function);
    for (const auto &space : module.spaces)
        for (const auto &method : space.methods)
            validate_conversion(method);
    for (const auto &model : module.models)
        for (const auto &method : model.methods)
            validate_conversion(method);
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
    /*
     * Walk the already validated inheritance chain to determine whether a
     * custom type satisfies a base-type requirement.
     */
    auto is_space_or_derived = [&](const Type &type, std::string_view base_name) {
        if (!type.is_custom())
            return false;
        for (auto *current = spaces.at(type.name); current;
             current = current->base_name.empty() ? nullptr : spaces.at(current->base_name))
            if (current->name == base_name)
                return true;
        return false;
    };
    /*
     * Construct inherited instance layout in base-to-derived order while
     * excluding static storage.
     */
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
    /*
     * Resolve a member against the declaring class first, then inspect
     * inherited members under the access rules.
     */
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
    /*
     * Validate nested type components recursively before checking operations
     * that use them.
     */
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
    // Only evaluate self-contained scalar expressions or resolved global constants.
    // A local can shadow a global with the same spelling.
    std::function<bool(const Expr &)> byte_constant = [&](const Expr &expression) {
        if (dynamic_cast<const LiteralExpr *>(&expression))
            return true;
        if (const auto *name = dynamic_cast<const NameExpr *>(&expression))
            return name->global;
        if (const auto *binary = dynamic_cast<const BinaryExpr *>(&expression))
            return !binary->overloaded && binary->left && binary->right &&
                   byte_constant(*binary->left) && byte_constant(*binary->right);
        return false;
    };
    // Insert the existing checked scalar conversion, even without importing std.
    auto narrow_byte = [&](ExprPtr &source) {
        if (source->inferred == Type::byte)
            return;
        std::optional<std::int64_t> constant;
        if (byte_constant(*source)) {
            try {
                CompileTimeEngine::Environment environment;
                auto value = compile_time.evaluate(*source, environment);
                if (const auto *integer = std::get_if<std::int64_t>(&value))
                    constant = *integer;
            } catch (const SourceError &) {
                // Runtime expressions retain the checked conversion call.
            }
        }
        if (constant && (*constant < 0 || *constant > 255))
            throw SourceError("byte literal is out of range: " + std::to_string(*constant),
                              source->line, source->column);
        if (constant) {
            auto literal = std::make_unique<LiteralExpr>();
            literal->value = *constant;
            literal->inferred = Type::byte;
            literal->line = source->line;
            literal->column = source->column;
            source = std::move(literal);
            return;
        }
        auto conversion = std::make_unique<CallExpr>();
        conversion->name = "$implicit_byte";
        conversion->resolved_symbol = function_symbol("$implicit_byte", {Type::integer}, Type::byte);
        conversion->inferred = Type::byte;
        conversion->line = source->line;
        conversion->column = source->column;
        conversion->arguments.push_back(std::move(source));
        source = std::move(conversion);
    };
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
            if (std::holds_alternative<std::uint64_t>(literal->value))
                return e.inferred = Type::unsigned_integer;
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
            return e.inferred = array->list_literal ? Type::list(element) :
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
    // A declared List provides an element type even for an empty literal.
    auto contextual_initializer = [&](const Type &target, ExprPtr &source) {
        if (unsigned_literal(target, *source))
            return target;
        const auto expected = target.is_nullable() ? target.element_type() : target;
        if (auto *array = dynamic_cast<ArrayLiteralExpr *>(source.get());
            array && array->list_literal && expected.is_list()) {
            const auto element = expected.element_type();
            for (auto &item : array->values) {
                if (unsigned_literal(element, *item))
                    continue;
                const auto actual = initializer_type(*item);
                if (actual == element)
                    continue;
                if (element == Type::byte && actual == Type::integer) {
                    narrow_byte(item);
                    continue;
                }
                throw SourceError("List initializer element type mismatch");
            }
            return source->inferred = expected;
        }
        const auto actual = initializer_type(*source);
        if (expected == Type::byte && actual == Type::integer) {
            narrow_byte(source);
            return Type::byte;
        }
        return actual;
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
                        auto actual = contextual_initializer(member.type, member.initializer);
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
            auto actual = contextual_initializer(global.type, global.initializer);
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
    /*
     * Determine access from the declaring class and explicit friendship of the
     * calling function.
     */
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
    /*
     * Use the function identity for matching a handle write authorization.
     */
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
    /*
     * Create or reuse a generic specialization from its resolved concrete
     * binding.
     */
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
    /*
     * Cache the visible overload sets by origin so transitive imports do not
     * become implicit public declarations.
     */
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
            if (expected == actual || (expected == Type::byte && actual == Type::integer))
                return true;
            if (expected.is_nullable())
                return actual == expected.element_type() || actual.name == "$None" ||
                       (expected.element_type() == Type::byte && actual == Type::integer);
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
        auto empty_list_literal = [](Expr *expression) {
            const auto *array = dynamic_cast<ArrayLiteralExpr *>(expression);
            return array && array->list_literal && array->values.empty();
        };
        auto byte_list_literal = [&](const Type &type, ExprPtr &argument) {
            const auto expected = type.is_nullable() ? type.element_type() : type;
            const auto *array = dynamic_cast<ArrayLiteralExpr *>(argument.get());
            return expected.is_list() && expected.element_type() == Type::byte &&
                   array && array->list_literal;
        };
        auto byte_argument = [&](const Type &type, ExprPtr &argument) {
            const auto expected = type.is_nullable() ? type.element_type() : type;
            if (expected == Type::byte) {
                const auto actual = expr(*argument);
                return actual == Type::integer ? 1 : actual == Type::byte ? 0 : -1;
            }
            if (byte_list_literal(expected, argument)) {
                auto *array = static_cast<ArrayLiteralExpr *>(argument.get());
                int cost{};
                for (auto &item : array->values) {
                    const auto actual = expr(*item);
                    if (actual != Type::byte && actual != Type::integer)
                        return -1;
                    if (actual == Type::integer)
                        cost = 1;
                }
                return cost;
            }
            return -1;
        };
        auto apply_byte_argument = [&](const Type &type, ExprPtr &argument) {
            const auto expected = type.is_nullable() ? type.element_type() : type;
            if (expected == Type::byte && expr(*argument) == Type::integer)
                narrow_byte(argument);
            else if (byte_list_literal(expected, argument)) {
                auto *array = static_cast<ArrayLiteralExpr *>(argument.get());
                for (auto &item : array->values)
                    if (expr(*item) == Type::integer)
                        narrow_byte(item);
                argument->inferred = expected;
            }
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
            bool narrowed{};
            for (std::size_t n = 0; n < arguments.size(); ++n) {
                Type actual;
                if (auto *null_value = dynamic_cast<NullExpr *>(arguments[n].get())) {
                    if (!null_value->explicit_type)
                        continue;
                    actual = *null_value->explicit_type;
                } else if (empty_list_literal(arguments[n].get())) {
                    // Resolve the empty List after other parameters have bound
                    // the explicitly named template argument, if any.
                    continue;
                } else if (auto *literal = dynamic_cast<LiteralExpr *>(arguments[n].get());
                           literal && !literal->wide_integer_spelling.empty()) {
                    const auto &parameter = candidate.parameters[n].type;
                    if (parameter != Type::unsigned_integer &&
                        !(parameter.is_nullable() && parameter.element_type() == Type::unsigned_integer))
                        return false;
                    actual = Type::unsigned_integer;
                } else if (auto *address = dynamic_cast<NameExpr *>(arguments[n].get());
                           address && address->function_address &&
                           candidate.parameters[n].type.is_fhandle())
                    actual = resolve_address(*address, &candidate.parameters[n].type);
                else if (!candidate.generic_template &&
                         byte_list_literal(candidate.parameters[n].type, arguments[n])) {
                    const auto cost = byte_argument(candidate.parameters[n].type, arguments[n]);
                    if (cost < 0)
                        return false;
                    narrowed = narrowed || cost > 0;
                    actual = candidate.parameters[n].type.is_nullable()
                                 ? candidate.parameters[n].type.element_type()
                                 : candidate.parameters[n].type;
                } else {
                    try {
                        actual = expr(*arguments[n]);
                    } catch (const SourceError &) {
                        if (auto *array = dynamic_cast<ArrayLiteralExpr *>(arguments[n].get());
                            array && array->list_literal)
                            return false;
                        throw;
                    }
                    const auto &parameter = candidate.parameters[n].type;
                    narrowed = narrowed || (actual == Type::integer &&
                        (parameter == Type::byte ||
                         (parameter.is_nullable() && parameter.element_type() == Type::byte)));
                }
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
            for (std::size_t n = 0; n < arguments.size(); ++n) {
                if (!empty_list_literal(arguments[n].get()))
                    continue;
                if (candidate.generic_template &&
                    contains_generic(candidate.parameters[n].type) && !bindings.parameters[n]) {
                    if (candidate.model_parameter.empty())
                        return false;
                    bindings.parameters[n] = bindings.primary;
                }
                auto parameter = candidate.generic_template
                                     ? specialized_parameter(candidate, n, bindings)
                                     : candidate.parameters[n].type;
                if (parameter.is_nullable())
                    parameter = parameter.element_type();
                if (!parameter.is_list() || contains_generic(parameter))
                    return false;
            }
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
            if (!candidate.generic_template && narrowed) {
                // Prefer an exact signature to a checked narrowing conversion.
                const auto &family = candidate.owner.empty()
                                         ? module.functions
                                         : spaces.at(candidate.owner)->methods;
                for (const auto &other : family) {
                    if (&other == &candidate || other.name != candidate.name ||
                        other.origin != candidate.origin || other.generic_template ||
                        other.parameters.size() != arguments.size() ||
                        (!candidate.owner.empty() && other.visibility == Visibility::private_access &&
                         !has_private_access(*spaces.at(candidate.owner), f)))
                        continue;
                    bool exact = true;
                    for (std::size_t n = 0; n < arguments.size(); ++n) {
                        if (dynamic_cast<NullExpr *>(arguments[n].get()) ||
                            empty_list_literal(arguments[n].get())) {
                            exact = false;
                            break;
                        }
                        try {
                            exact = other.parameters[n].type == expr(*arguments[n]);
                        } catch (const SourceError &) {
                            exact = false;
                        }
                        if (!exact)
                            break;
                    }
                    if (exact)
                        return false;
                }
            }
            if (!candidate.generic_template) {
                // An exact signature takes precedence over lifting T arguments to T?.
                bool lifted{};
                for (std::size_t n = 0; n < arguments.size(); ++n)
                    if (!dynamic_cast<NullExpr *>(arguments[n].get()) &&
                        candidate.parameters[n].type.is_nullable() &&
                        (empty_list_literal(arguments[n].get()) ||
                         byte_list_literal(candidate.parameters[n].type, arguments[n]) ||
                         expr(*arguments[n]) == candidate.parameters[n].type.element_type()))
                        lifted = true;
                if (lifted) {
                    auto exact = [&](const FunctionAst &other) {
                        if (&other == &candidate || other.name != candidate.name ||
                            other.origin != candidate.origin || other.generic_template ||
                            other.parameters.size() != arguments.size())
                            return false;
                        for (std::size_t n = 0; n < arguments.size(); ++n) {
                            if (empty_list_literal(arguments[n].get()) ||
                                byte_list_literal(candidate.parameters[n].type, arguments[n])) {
                                const auto &parameter = candidate.parameters[n].type;
                                const auto expected = parameter.is_nullable() ? parameter.element_type() : parameter;
                                if (other.parameters[n].type != expected)
                                    return false;
                            } else if (dynamic_cast<NullExpr *>(arguments[n].get()) ||
                                       other.parameters[n].type != expr(*arguments[n]))
                                return false;
                        }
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
                else if (empty_list_literal(arguments[i].get()))
                    message << "[]";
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
            for (std::size_t n = 0; n < arguments.size(); ++n) {
                auto expected = candidate.generic_template
                                    ? specialized_parameter(candidate, n, *bindings)
                                    : candidate.parameters[n].type;
                if (expected.is_nullable())
                    expected = expected.element_type();
                if (auto *null_value = dynamic_cast<NullExpr *>(arguments[n].get()))
                    resolve_null(*null_value, expected);
                else if (empty_list_literal(arguments[n].get()))
                    arguments[n]->inferred = expected;
                else if (auto *literal = dynamic_cast<LiteralExpr *>(arguments[n].get());
                         literal && !literal->wide_integer_spelling.empty())
                    (void)unsigned_literal(expected, *literal);
                else
                    apply_byte_argument(expected, arguments[n]);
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
        const auto check_expression = [&](Expr &e) -> Type {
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
                if (std::holds_alternative<std::uint64_t>(cast_11->value))
                    return e.inferred = Type::unsigned_integer;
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
                    std::vector<FunctionAst *> candidates;
                    std::vector<FunctionAst *> registered;
                    auto consider = [&](FunctionAst *candidate) {
                        registered.push_back(candidate);
                        GenericBindings bindings;
                        if (!candidate->generic_template &&
                            match_arguments(*candidate, x->arguments, bindings))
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
                    resolve_null_arguments(*selected, x->arguments, std::nullopt);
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
                        resolve_null_arguments(*selected, x->arguments,
                                               selected->generic_template ? generic_binding : std::nullopt);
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
                        else if (empty_list_literal(x->arguments[n].get()) &&
                                 (expected.is_list() ||
                                  (expected.is_nullable() && expected.element_type().is_list())))
                            x->arguments[n]->inferred = expected.is_nullable()
                                                           ? expected.element_type() : expected;
                        else if (byte_list_literal(expected, x->arguments[n]) &&
                                 byte_argument(expected, x->arguments[n]) >= 0)
                            apply_byte_argument(expected, x->arguments[n]);
                        else {
                            if (!accepts_type(expected, expr(*x->arguments[n])))
                                throw SourceError("fhandle.call argument type mismatch at parameter " +
                                                  std::to_string(n + 1) + ": expected " +
                                                  expected.display());
                            apply_byte_argument(expected, x->arguments[n]);
                        }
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
                    if (empty_list_literal(x->arguments.front().get())) {
                        x->arguments.front()->inferred = owner;
                        x->resolved_symbol = "$list.extend";
                        return e.inferred = Type::integer;
                    }
                    if (byte_list_literal(owner, x->arguments.front()) &&
                        byte_argument(owner, x->arguments.front()) >= 0) {
                        apply_byte_argument(owner, x->arguments.front());
                        x->resolved_symbol = "$list.extend";
                        return e.inferred = Type::integer;
                    }
                    auto actual = expr(*x->arguments.front()), element = owner.element_type();
                    if (actual == owner) {
                        x->resolved_symbol = "$list.extend";
                        return e.inferred = Type::integer;
                    }
                    if (!accepts_type(element, actual))
                        throw SourceError("List.new element type mismatch");
                    apply_byte_argument(element, x->arguments.front());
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
                return e.inferred = cast_17->list_literal ? Type::list(element) :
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
            if (cast_20->op == "->")
                return binary_error("no matching operator overload for ->: " + l.display() +
                                    " and " + r.display());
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
        expr = [&](Expr &e) -> Type {
            try {
                return check_expression(e);
            } catch (const SourceError &error) {
                if (e.using_hint.empty())
                    throw;
                throw SourceError(error.message() + "\n  " + e.using_hint,
                                  error.has_location() ? error.line() : e.line,
                                  error.has_location() ? error.column() : e.column);
            }
        };
        std::function<bool(const Type &, ExprPtr &)> assignable = [&](const Type &target,
                                                                      ExprPtr &input) {
            auto &source = *input;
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
            if (auto *array = dynamic_cast<ArrayLiteralExpr *>(&source); array && array->list_literal) {
                const auto expected = target.is_nullable() ? target.element_type() : target;
                if (expected.is_list()) {
                    for (auto &value : array->values)
                        if (!assignable(expected.element_type(), value))
                            return false;
                    source.inferred = expected;
                    return true;
                }
                if (expected.is_array())
                    return false;
            }
            const auto actual = expr(source);
            if (actual == target)
                return true;
            if (target.is_nullable()) {
                if (dynamic_cast<NoneExpr *>(&source))
                    return true;
                return target.element_type() == Type::byte ? assignable(Type::byte, input)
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
            if (target == Type::byte && actual == Type::integer) {
                narrow_byte(input);
                return true;
            }
            if (target.is_array() && target.element_type() == Type::byte) {
                if (auto *array = dynamic_cast<ArrayLiteralExpr *>(&source)) {
                    if (target.length && *target.length != array->values.size())
                        return false;
                    for (auto &value : array->values)
                        if (!assignable(Type::byte, value))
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
                            !assignable(cast_21->type, cast_21->initializer))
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
                            FunctionAst *selected{};
                            for (auto &method : space.methods) {
                                const auto accessible_init =
                                    method.visibility == Visibility::public_access ||
                                    (method.visibility == Visibility::private_access &&
                                     has_private_access(space, f));
                                if (method.name != "init" || !accessible_init ||
                                    method.generic_template)
                                    continue;
                                GenericBindings bindings;
                                if (match_arguments(method, init->arguments, bindings)) {
                                    if (selected) {
                                        throw SourceError("ambiguous init overload: " + space.name);
                                    }
                                    selected = &method;
                                }
                            }
                            if (!selected) {
                                throw SourceError("no matching accessible init: " + space.name);
                            }
                            resolve_null_arguments(*selected, init->arguments, std::nullopt);
                            init->space_name = space.name;
                            init->member_count =
                                static_cast<std::uint32_t>(physical_members(space).size());
                            init->resolved_symbol = ast_function_symbol(*selected);
                            init->inferred = target_type;
                        } else {
                            if (!assignable(target_type, x->value))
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
                            if (!cast_23->value || !assignable(f.result, cast_23->value))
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

} // namespace axiom
