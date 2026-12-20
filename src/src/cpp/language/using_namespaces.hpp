/*
 * Module: Resolves source-level using directives against visible declarations
 * before generic instantiation and symbol generation.
 */
#pragma once
#include "compile_time.hpp"

namespace axiom::language_detail {

class UsingResolver {
    ModuleAst &module_;

    bool visible(std::string_view origin, std::string_view candidate) const {
        if (!module_.restrict_imports || candidate.empty() || candidate == origin)
            return true;
        const auto found = module_.direct_imports.find(std::string(origin));
        return found != module_.direct_imports.end() && found->second.contains(std::string(candidate));
    }

    static std::string qualified(std::string_view prefix, std::string_view name) {
        if (name.starts_with("nsp_"))
            name.remove_prefix(4);
        return std::string(prefix) + "::" + std::string(name);
    }

    bool space_exists(std::string_view name, std::string_view origin) const {
        const auto key = lower_namespace_name(std::string(name));
        const auto matches = [&](const SpaceAst &space) {
            return space.name == key && visible(origin, space.origin);
        };
        return std::any_of(module_.spaces.begin(), module_.spaces.end(), matches) ||
               std::any_of(module_.models.begin(), module_.models.end(), matches);
    }

    const TypeAlias *alias(std::string_view name, std::string_view origin) const {
        const auto key = lower_namespace_name(std::string(name));
        for (const auto &candidate : module_.aliases)
            if (candidate.name == key && visible(origin, candidate.origin))
                return &candidate;
        return nullptr;
    }

    bool callable(std::string_view name, std::string_view origin) const {
        if (space_exists(name, origin) || alias(name, origin))
            return true;
        const auto key = lower_namespace_name(std::string(name));
        for (const auto &function : module_.functions)
            if (function.name == key && visible(origin, function.origin) &&
                (function.origin.empty() || function.origin == origin ||
                 function.visibility == Visibility::public_access))
                return true;
        if (const auto split = name.rfind("::"); split != std::string_view::npos) {
            const auto owner = lower_namespace_name(std::string(name.substr(0, split)));
            for (const auto &space : module_.spaces)
                if (space.name == owner && visible(origin, space.origin))
                    for (const auto &method : space.methods)
                        if (method.name == name.substr(split + 2) &&
                            (space.non_type || method.visibility == Visibility::static_access))
                            return true;
        }
        return false;
    }

    bool namespace_exists(std::string_view target, std::string_view origin) const {
        const auto key = lower_namespace_name(std::string(target));
        for (const auto &space : module_.spaces)
            if (space.name == key && visible(origin, space.origin))
                return space.non_type && !space.enumeration &&
                       std::any_of(space.methods.begin(), space.methods.end(),
                                   [](const FunctionAst &method) {
                                       return method.c_external || !method.native_name.empty();
                                   });
        for (const auto &[name, declared_origin] : module_.namespaces)
            if ((name == target || name.starts_with(std::string(target) + "::")) &&
                visible(origin, declared_origin))
                return true;
        // Older symbol tables contain the flattened public declaration names.
        const auto prefix = lower_namespace_name(std::string(target) + "::");
        const auto in_namespace = [&](const auto &item) {
            return module_.restrict_imports && !item.origin.empty() &&
                   item.origin != "__root" && item.name.starts_with(prefix) &&
                   visible(origin, item.origin) &&
                   std::none_of(module_.namespaces.begin(), module_.namespaces.end(),
                                [&](const auto &entry) { return entry.second == item.origin; });
        };
        if (std::any_of(module_.functions.begin(), module_.functions.end(), in_namespace) ||
            std::any_of(module_.spaces.begin(), module_.spaces.end(), in_namespace) ||
            std::any_of(module_.models.begin(), module_.models.end(), in_namespace) ||
            std::any_of(module_.aliases.begin(), module_.aliases.end(), in_namespace))
            return true;
        if (target == "std")
            return std::any_of(module_.spaces.begin(), module_.spaces.end(),
                               [](const SpaceAst &space) { return space.name == "ioput"; });
        return false;
    }

    using Directives = std::vector<const UsingAst *>;
    struct Match {
        std::string name, hint;
    };

    void validate(const UsingAst &directive, std::string_view origin) const {
        if (!namespace_exists(directive.target, origin))
            throw SourceError("using requires a namespace or C library: " + directive.target,
                              directive.line, directive.column);
    }

    Directives active(std::string_view origin, std::string_view scope, std::uint32_t line,
                      std::uint32_t column) const {
        Directives result;
        for (const auto &directive : module_.using_directives)
            if (directive.origin == origin &&
                (directive.scope.empty() || directive.scope == scope ||
                 scope.starts_with(directive.scope + "::")) &&
                (line == 0 || directive.line < line ||
                 (directive.line == line && directive.column < column)))
                result.push_back(&directive);
        return result;
    }

    template <typename Predicate>
    Match resolve(std::string_view name, std::string_view origin, std::string_view scope,
                  const Directives &directives, Predicate exists, std::uint32_t line,
                  std::uint32_t column) const {
        if (directives.empty() || name.empty() || name.starts_with("$"))
            return {std::string(name), {}};
        const bool explicitly_qualified = name.find("::") != std::string_view::npos ||
                                           name.starts_with("nsp_");
        if (explicitly_qualified && exists(name, origin))
            return {std::string(name), {}};
        std::vector<Match> matches;
        auto add = [&](std::string candidate, std::string hint) {
            if (!exists(candidate, origin))
                return;
            const auto key = lower_namespace_name(candidate);
            if (std::none_of(matches.begin(), matches.end(), [&](const Match &match) {
                    return lower_namespace_name(match.name) == key;
                }))
                matches.push_back({std::move(candidate), std::move(hint)});
        };
        add(std::string(name), {});
        if (!scope.empty() && !explicitly_qualified)
            add(qualified(scope, name), {});
        for (const auto *directive : directives) {
            auto full = qualified(directive->target, name);
            add(full, "using " + directive->target + "; " + std::string(name) + " -> " + full);
        }
        const bool imported = std::any_of(matches.begin(), matches.end(),
                                          [](const Match &match) { return !match.hint.empty(); });
        if (!imported)
            return {std::string(name), {}};
        if (matches.size() > 1) {
            std::string message = "ambiguous name introduced by using: " + std::string(name);
            for (const auto &match : matches)
                message += "\n  " + match.name + (match.hint.empty() ? "" : " (" + match.hint + ")");
            throw SourceError(message, line, column);
        }
        return matches.front();
    }

    struct Context {
        std::string_view origin, scope;
        Directives directives;
    };

    void type(Type &value, const Context &context, std::uint32_t line, std::uint32_t column) const {
        const auto qualifier = value.qualifier;
        auto find = [&](std::string_view name) {
            return resolve(name, context.origin, context.scope, context.directives,
                           [&](std::string_view candidate, std::string_view origin) {
                               return space_exists(candidate, origin) || alias(candidate, origin);
                           }, line, column);
        };
        if (!value.model_name.empty()) {
            auto argument = value.signature.at(0);
            type(argument, context, line, column);
            const auto model = find(value.model_name);
            value = Type::model(lower_namespace_name(model.name), std::move(argument));
        } else if (value.is_custom()) {
            const auto match = find(value.name);
            if (match.hint.empty())
                return;
            if (const auto *resolved = alias(match.name, context.origin))
                value = resolved->type;
            else
                value = Type::custom(lower_namespace_name(match.name));
        } else if (value.is_list() || value.kind == TypeKind::array || value.is_handle() ||
                   value.is_nullable()) {
            auto element = value.element_type();
            type(element, context, line, column);
            if (value.is_list())
                value = Type::list(std::move(element));
            else if (value.kind == TypeKind::array)
                value = Type::array(std::move(element), value.length);
            else if (value.is_handle())
                value = Type::handle(std::move(element));
            else
                value = Type::nullable(std::move(element));
        } else if (value.is_fhandle()) {
            for (auto &component : value.signature)
                type(component, context, line, column);
            value = Type::function_handle(std::move(value.signature));
        } else if (value.is_container() || value.is_generic()) {
            for (auto &name : value.allowed_types) {
                auto component = symbol_type(name);
                type(component, context, line, column);
                name = component.display();
            }
        }
        value.qualifier = qualifier;
    }

    void expression(Expr &value, const Context &context) const {
        if (value.model_type)
            type(*value.model_type, context, value.line, value.column);
        const auto resolve_call = [&](std::string_view name) {
            return resolve(name, context.origin, context.scope, context.directives,
                           [&](std::string_view candidate, std::string_view origin) {
                               return callable(candidate, origin);
                           }, value.line, value.column);
        };
        if (auto *call = dynamic_cast<CallExpr *>(&value);
            call && (call->qualifier.empty() || call->qualifier == "class")) {
            const auto match = resolve_call(call->name);
            call->name = match.name;
            if (!match.hint.empty())
                if (const auto *resolved = alias(match.name, context.origin);
                    resolved && resolved->type.is_custom())
                    call->name = resolved->type.name;
            value.using_hint = match.hint;
        } else if (auto *binary = dynamic_cast<BinaryExpr *>(&value);
                   binary && binary->cast_target)
            type(*binary->cast_target, context, value.line, value.column);
        else if (auto *list = dynamic_cast<ListExpr *>(&value))
            type(list->element, context, value.line, value.column);
        else if (auto *handle = dynamic_cast<HandleExpr *>(&value))
            type(handle->element, context, value.line, value.column);
        else if (auto *null_value = dynamic_cast<NullExpr *>(&value);
                 null_value && null_value->explicit_type)
            type(*null_value->explicit_type, context, value.line, value.column);
        auto resolve_receiver = [&](ExprPtr &receiver) {
            if (auto *name = dynamic_cast<NameExpr *>(receiver.get()); name && name->qualifier.empty()) {
                const auto match = resolve(name->name, context.origin, context.scope,
                                           context.directives,
                                           [&](std::string_view candidate, std::string_view origin) {
                                               return space_exists(candidate, origin);
                                           }, name->line, name->column);
                name->name = match.name;
                value.using_hint = match.hint;
            }
        };
        if (auto *method = dynamic_cast<MethodCallExpr *>(&value); method && method->scope_access)
            resolve_receiver(method->receiver);
        if (auto *member = dynamic_cast<MemberExpr *>(&value); member && member->scope_access)
            resolve_receiver(member->value);
        CompileTimeEngine::children(value, [&](ExprPtr &child) {
            if (child)
                expression(*child, context);
        });
    }

    void statements(std::vector<StmtPtr> &body, const Context &context) const {
        auto visit = [&](ExprPtr &expression_value) {
            if (expression_value)
                expression(*expression_value, context);
        };
        for (auto &statement : body) {
            if (auto *variable = dynamic_cast<VariableStmt *>(statement.get())) {
                type(variable->type, context, variable->line, variable->column);
                visit(variable->initializer);
            } else if (auto *assign = dynamic_cast<AssignStmt *>(statement.get())) {
                visit(assign->target);
                visit(assign->value);
            } else if (auto *returned = dynamic_cast<ReturnStmt *>(statement.get()))
                visit(returned->value);
            else if (auto *expr = dynamic_cast<ExprStmt *>(statement.get()))
                visit(expr->value);
            else if (auto *branch = dynamic_cast<IfStmt *>(statement.get())) {
                visit(branch->condition);
                statements(branch->then_body, context);
                statements(branch->else_body, context);
            } else if (auto *compile_branch = dynamic_cast<CompIfStmt *>(statement.get())) {
                visit(compile_branch->condition);
                statements(compile_branch->then_body, context);
                statements(compile_branch->else_body, context);
            } else if (auto *loop = dynamic_cast<WhileStmt *>(statement.get())) {
                visit(loop->condition);
                statements(loop->body, context);
            } else if (auto *counted_loop = dynamic_cast<LoopStmt *>(statement.get()))
                statements(counted_loop->body, context);
            else if (auto *choice = dynamic_cast<SwitchStmt *>(statement.get())) {
                visit(choice->value);
                for (auto &item : choice->cases) {
                    visit(item.value);
                    statements(item.body, context);
                }
                statements(choice->default_body, context);
            } else if (auto *attempt = dynamic_cast<TryStmt *>(statement.get())) {
                statements(attempt->body, context);
                for (auto &clause : attempt->catches) {
                    if (clause.error_type)
                        type(*clause.error_type, context, clause.line, clause.column);
                    statements(clause.body, context);
                }
            } else if (auto *thrown = dynamic_cast<ThrowStmt *>(statement.get()))
                visit(thrown->value);
        }
    }

    void function(FunctionAst &function) const {
        Context context{function.origin, function.namespace_name,
                        active(function.origin, function.namespace_name, function.line, function.column)};
        if (!context.directives.empty()) {
            type(function.result, context, function.line, function.column);
            if (function.conversion_target)
                type(*function.conversion_target, context, function.line, function.column);
            for (auto &parameter : function.parameters)
                type(parameter.type, context, parameter.line, parameter.column);
        }
        for (const auto &directive : function.using_directives) {
            validate(directive, function.origin);
            context.directives.push_back(&directive);
        }
        if (!context.directives.empty())
            statements(function.body, context);
    }

  public:
    explicit UsingResolver(ModuleAst &module) : module_(module) {}

    void run() const {
        for (const auto &directive : module_.using_directives)
            validate(directive, directive.origin);
        for (auto &alias_value : module_.aliases) {
            std::string_view scope;
            for (const auto &[name, origin] : module_.namespaces)
                if (origin == alias_value.origin && name.size() > scope.size() &&
                    alias_value.name.starts_with(lower_namespace_name(name + "::")))
                    scope = name;
            const auto directives = active(alias_value.origin, scope, alias_value.line,
                                           alias_value.column);
            if (!directives.empty())
                type(alias_value.type, {alias_value.origin, scope, directives}, alias_value.line,
                     alias_value.column);
        }
        for (auto &global : module_.globals) {
            Context context{global.origin, global.namespace_name,
                            active(global.origin, global.namespace_name, global.line, global.column)};
            if (context.directives.empty())
                continue;
            type(global.type, context, global.line, global.column);
            if (global.initializer)
                expression(*global.initializer, context);
        }
        for (auto &function_value : module_.functions)
            function(function_value);
        for (auto *collection : {&module_.spaces, &module_.models})
            for (auto &space : *collection) {
                Context context{space.origin, space.namespace_name,
                                active(space.origin, space.namespace_name, space.line, space.column)};
                if (!context.directives.empty()) {
                    if (!space.base_name.empty()) {
                        auto base = Type::custom(space.base_name);
                        type(base, context, space.line, space.column);
                        space.base_name = base.name;
                    }
                    for (auto &member : space.members) {
                        type(member.type, context, member.line, member.column);
                        if (member.initializer)
                            expression(*member.initializer, context);
                    }
                }
                for (auto &method : space.methods)
                    function(method);
            }
    }
};

inline void resolve_using(ModuleAst &module) {
    if (!module.using_resolved) {
        UsingResolver(module).run();
        module.using_resolved = true;
    }
}

} // namespace axiom::language_detail
