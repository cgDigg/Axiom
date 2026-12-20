/*
 * Module: Parses function declarations and constructs canonical linker symbols
 * from complete function signatures.
 */

#include "language_internal.hpp"

namespace axiom {
using namespace language_detail;

std::string space_symbol(std::string_view name) {
    if (name.empty())
        throw SourceError("space symbol requires a name");
    return "_C" + std::string(name);
}

/*
 * Include parameter and result types in the mangled name to distinguish
 * overloaded signatures.
 */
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

/*
 * Read an explicit deferred-library signature; resolution of the target binary
 * occurs during execution.
 */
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

/*
 * Read declaration-only source without requiring bodies or touching the
 * corresponding binary.
 */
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

/*
 * Parse modifiers and the complete declaration before deciding whether a body
 * is permitted.
 */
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
        ">=", "=<", "=>", "&", "|", "^",  "!",  "<<", ">>", "=", "->"};
    if (tokens_[current_].kind == TokenKind::identifier)
        f.name = identifier();
    else if (accept("[")) {
        expect("]");
        f.name = "[]";
    } else if (accept("(")) {
        if (tokens_[current_].text == ")")
            error("conversion operator requires a target type in its name");
        f.conversion_target = type();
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
        f.body = block(&f.using_directives);
    f.generic_template =
        !f.model_parameter.empty() || contains_generic(f.result) ||
        std::any_of(f.parameters.begin(), f.parameters.end(), [](const Parameter &parameter) {
            return contains_generic(parameter.type);
        });
    model_types_ = saved_types;
    return f;
}

} // namespace axiom
