/*
 * Module: Parses class and enumeration declarations and applies validated
 * compile-time implementation copying.
 */

#include "language_internal.hpp"
#include "compile_time.hpp"

namespace axiom {
using namespace language_detail;

/*
 * Parse the class contract, retaining field and method visibility for later
 * access checks.
 */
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
            const bool prefix_const = accept("const");
            if (!prefix_const)
                expect("value");
            const auto names = declaration_names();
            expect(":");
            auto member_access = Visibility::private_access;
            if (tokens_[current_].text == "public" || tokens_[current_].text == "private" ||
                tokens_[current_].text == "static" || tokens_[current_].text == "override") {
                member_access = visibility();
            }
            const bool constant = prefix_const || accept("const");
            const auto declared = type();
            auto values = declaration_initializers(names.size());
            for (std::size_t index = 0; index < names.size(); ++index) {
                SpaceMember member;
                member.line = names[index].line;
                member.column = names[index].column;
                member.name = names[index].text;
                member.visibility = member_access;
                member.constant = constant;
                member.type = declared;
                member.initializer = std::move(values[index]);
                result.members.push_back(std::move(member));
            }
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

/*
 * Record enumerator names and values in their declared order.
 */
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
            const auto magnitude = tokens_[current_++].integer_value;
            const auto limit = static_cast<std::uint64_t>(axiom_int_max) + (negative ? 1u : 0u);
            if (magnitude > limit)
                error("enum value is out of range");
            value = magnitude == (std::uint64_t{1} << 63) ? axiom_int_min
                         : negative ? -static_cast<std::int64_t>(magnitude)
                                    : static_cast<std::int64_t>(magnitude);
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


// Copy an implementation before type checking so every recipient is checked independently.
namespace language_detail {
const Annotation *data_annotation(const std::vector<Annotation> &attributes,
                                  std::string_view name) {
    const Annotation *result = nullptr;
    for (const auto &attribute : attributes)
        if (attribute.name == name) {
            if (result)
                throw SourceError("duplicate data annotation", attribute.line, attribute.column);
            result = &attribute;
        }
    return result;
}

struct MovedBodyNames {
    std::string source, target, source_short;
    bool class_body{};
    std::string source_owner{}, source_owner_short{}, source_key{}, target_owner{},
        target_address{};

    void name(std::string &value) const {
        if (!class_body && !source_owner.empty() &&
            (lower_namespace_name(value) == source_key ||
             value == source_owner_short + "::" + source_short)) {
            value = target_address;
            return;
        }
        if (value == source || value == source_short || lower_namespace_name(value) == source)
            value = target;
        else if (value.starts_with(source + "::"))
            value.replace(0, source.size(), target);
        else if (value.starts_with(source_short + "::"))
            value.replace(0, source_short.size(), target);
    }

    void type(Type &value) const {
        for (auto &argument : value.signature)
            type(argument);
        if (class_body) {
            if (value.is_custom())
                name(value.name);
            if (!value.model_name.empty()) {
                name(value.model_name);
                value = Type::model(value.model_name, value.signature.at(0));
            }
            if ((value.is_array() || value.is_handle() || value.is_nullable()) &&
                !value.signature.empty())
                value.name = value.signature.front().display();
            for (auto &allowed : value.allowed_types)
                name(allowed);
        }
    }

    void expression(Expr &value) const {
        if (value.model_type)
            type(*value.model_type);
        if (auto *call = dynamic_cast<CallExpr *>(&value))
            name(call->name);
        if (auto *address = dynamic_cast<NameExpr *>(&value); address && address->function_address)
            name(address->name);
        if (auto *call = dynamic_cast<MethodCallExpr *>(&value)) {
            if (auto *owner = dynamic_cast<NameExpr *>(call->receiver.get())) {
                if (class_body && call->scope_access)
                    name(owner->name);
                else if (!class_body && call->name == source_short && !source_owner.empty() &&
                         (owner->name == "self" ||
                          (call->scope_access &&
                           (owner->name == source_owner_short ||
                            lower_namespace_name(owner->name) == source_owner)))) {
                    call->name = target;
                    if (owner->name != "self")
                        owner->name = target_owner;
                }
            }
        }
        if (auto *member = dynamic_cast<MemberExpr *>(&value); member && member->scope_access)
            if (auto *owner = dynamic_cast<NameExpr *>(member->value.get()))
                name(owner->name);
        if (auto *list = dynamic_cast<ListExpr *>(&value))
            type(list->element);
        if (auto *handle = dynamic_cast<HandleExpr *>(&value))
            type(handle->element);
        if (auto *null_value = dynamic_cast<NullExpr *>(&value);
            null_value && null_value->explicit_type)
            type(*null_value->explicit_type);
        if (auto *binary = dynamic_cast<BinaryExpr *>(&value); binary && binary->cast_target)
            type(*binary->cast_target);
        CompileTimeEngine::children(value, [&](ExprPtr &child) {
            if (child)
                expression(*child);
        });
    }

    void statements(std::vector<StmtPtr> &body) const {
        for (auto &statement : body) {
            for (auto &attribute : statement->annotations)
                if (attribute.name == "agree")
                    name(attribute.argument);
            if (auto *variable = dynamic_cast<VariableStmt *>(statement.get())) {
                type(variable->type);
                if (variable->initializer)
                    expression(*variable->initializer);
            } else if (auto *assign = dynamic_cast<AssignStmt *>(statement.get())) {
                expression(*assign->target);
                expression(*assign->value);
            } else if (auto *returned = dynamic_cast<ReturnStmt *>(statement.get())) {
                if (returned->value)
                    expression(*returned->value);
            } else if (auto *item = dynamic_cast<ExprStmt *>(statement.get()))
                expression(*item->value);
            else if (auto *branch = dynamic_cast<IfStmt *>(statement.get())) {
                expression(*branch->condition);
                statements(branch->then_body);
                statements(branch->else_body);
            } else if (auto *compile_branch = dynamic_cast<CompIfStmt *>(statement.get())) {
                expression(*compile_branch->condition);
                statements(compile_branch->then_body);
                statements(compile_branch->else_body);
            } else if (auto *loop = dynamic_cast<WhileStmt *>(statement.get())) {
                expression(*loop->condition);
                statements(loop->body);
            } else if (auto *counted_loop = dynamic_cast<LoopStmt *>(statement.get()))
                statements(counted_loop->body);
            else if (auto *choice = dynamic_cast<SwitchStmt *>(statement.get())) {
                expression(*choice->value);
                for (auto &case_item : choice->cases) {
                    expression(*case_item.value);
                    statements(case_item.body);
                }
                statements(choice->default_body);
            } else if (auto *attempt = dynamic_cast<TryStmt *>(statement.get())) {
                statements(attempt->body);
                for (auto &clause : attempt->catches) {
                    if (clause.error_type)
                        type(*clause.error_type);
                    statements(clause.body);
                }
            } else if (auto *thrown = dynamic_cast<ThrowStmt *>(statement.get()))
                expression(*thrown->value);
        }
    }
};

void consume_datamove(std::vector<Annotation> &annotations) {
    std::erase_if(annotations, [](const Annotation &annotation) {
        return annotation.name == "datamove";
    });
}

std::string move_short_name(const std::string &name, const std::string &namespace_name) {
    if (namespace_name.empty())
        return name;
    const auto prefix = lower_namespace_name(namespace_name + "::");
    return name.starts_with(prefix) ? name.substr(prefix.size()) : name;
}

std::string move_full_name(const FunctionAst &function) {
    if (function.owner.empty())
        return function.name;
    if (function.namespace_name.empty())
        return lower_namespace_name(function.owner + "::" + function.name);
    return lower_namespace_name(function.namespace_name + "::" +
                                move_short_name(function.owner, function.namespace_name) + "::" +
                                function.name);
}

FunctionAst clone_unchecked_method(const FunctionAst &source) {
    FunctionAst copy;
    copy.annotations = source.annotations;
    copy.name = source.name;
    copy.result = source.result;
    copy.parameters = source.parameters;
    copy.body = clone_statements(source.body);
    copy.native_name = source.native_name;
    copy.external_library = source.external_library;
    copy.external_symbol = source.external_symbol;
    copy.source_path = source.source_path;
    copy.self_parameter_index = source.self_parameter_index;
    copy.non_type_owner = source.non_type_owner;
    copy.c_external = source.c_external;
    copy.generic_template = source.generic_template;
    copy.operator_result = source.operator_result;
    copy.inline_function = source.inline_function;
    copy.const_function = source.const_function;
    copy.model_parameter = source.model_parameter;
    copy.visibility = source.visibility;
    copy.line = source.line;
    copy.column = source.column;
    return copy;
}

/*
 * Validate copies against their base declarations before rebinding references
 * and installing bodies.
 */
void apply_declaration_moves(ModuleAst &module) {
    std::vector<SpaceAst *> classes;
    for (auto &space : module.spaces)
        classes.push_back(&space);
    for (auto &space : module.models)
        classes.push_back(&space);
    auto validate = [](const auto &declaration) {
        if (data_annotation(declaration.annotations, "database") &&
            data_annotation(declaration.annotations, "datamove"))
            throw SourceError("a declaration cannot be both @database and @datamove",
                              declaration.line, declaration.column);
    };
    for (const auto *space : classes)
        validate(*space);
    for (auto *destination : classes) {
        const auto *move = data_annotation(destination->annotations, "datamove");
        if (!move)
            continue;
        if (!destination->members.empty() || !destination->methods.empty() ||
            !destination->friends.empty() || !destination->base_name.empty() ||
            destination->model_base)
            throw SourceError("@datamove class must have no implementation", move->line,
                              move->column);
        std::vector<const SpaceAst *> matches;
        for (const auto *candidate : classes)
            if (candidate->name == move->argument &&
                data_annotation(candidate->annotations, "database"))
                matches.push_back(candidate);
        if (matches.size() != 1)
            throw SourceError("@datamove requires one matching @database class: " + move->argument,
                              move->line, move->column);
        const auto &base = *matches.front();
        if (base.visibility != destination->visibility ||
            base.model_parameter != destination->model_parameter ||
            base.unsigned_class != destination->unsigned_class)
            throw SourceError("@datamove class attributes must match the base", move->line,
                              move->column);
        MovedBodyNames names{base.name, destination->name,
                             move_short_name(base.name, base.namespace_name), true};
        destination->non_type = base.non_type;
        destination->friends = base.friends;
        for (auto &friend_item : destination->friends)
            names.name(friend_item.target);
        destination->base_name = base.base_name;
        destination->model_base = base.model_base;
        if (destination->model_base)
            names.type(*destination->model_base);
        for (const auto &member : base.members) {
            SpaceMember copy{member.name, member.type, member.visibility, member.constant,
                             clone_expression(member.initializer.get()), member.line, member.column};
            names.type(copy.type);
            if (copy.initializer)
                names.expression(*copy.initializer);
            destination->members.push_back(std::move(copy));
        }
        for (const auto &method : base.methods) {
            auto copy = clone_unchecked_method(method);
            copy.owner = destination->name;
            copy.namespace_name = destination->namespace_name;
            copy.origin = destination->origin;
            names.type(copy.result);
            for (auto &parameter : copy.parameters)
                names.type(parameter.type);
            names.statements(copy.body);
            destination->methods.push_back(std::move(copy));
        }
        consume_datamove(destination->annotations);
    }

    std::vector<FunctionAst *> functions;
    for (auto &function : module.functions)
        functions.push_back(&function);
    for (auto *space : classes)
        for (auto &method : space->methods)
            functions.push_back(&method);
    for (const auto *function : functions)
        validate(*function);
    for (auto *destination : functions) {
        const auto *move = data_annotation(destination->annotations, "datamove");
        if (!move)
            continue;
        if (!destination->body.empty())
            throw SourceError("@datamove function must have no implementation", move->line,
                              move->column);
        std::vector<const FunctionAst *> matches;
        for (const auto *candidate : functions) {
            if (move_full_name(*candidate) != move->argument ||
                !data_annotation(candidate->annotations, "database") ||
                candidate->visibility != destination->visibility ||
                candidate->result != destination->result ||
                candidate->owner.empty() != destination->owner.empty() ||
                candidate->non_type_owner != destination->non_type_owner ||
                candidate->model_parameter != destination->model_parameter ||
                candidate->self_parameter_index != destination->self_parameter_index ||
                candidate->operator_result != destination->operator_result)
                continue;
            if (std::equal(candidate->parameters.begin(), candidate->parameters.end(),
                           destination->parameters.begin(), destination->parameters.end(),
                           [](const Parameter &left, const Parameter &right) {
                               return left.type == right.type;
                           }))
                matches.push_back(candidate);
        }
        if (matches.size() != 1)
            throw SourceError(
                "@datamove requires one @database function with identical signature and attributes: " +
                    move->argument,
                move->line, move->column);
        const auto &base = *matches.front();
        if (!base.native_name.empty() || !base.external_library.empty() ||
            !destination->native_name.empty() || !destination->external_library.empty())
            throw SourceError("@datamove requires source-defined function bodies", move->line,
                              move->column);
        MovedBodyNames names{base.name, destination->name,
                             move_short_name(base.name, base.namespace_name), false};
        names.source_owner = base.owner;
        names.source_owner_short = move_short_name(base.owner, base.namespace_name);
        names.source_key = move_full_name(base);
        names.target_owner = destination->owner;
        names.target_address = destination->owner.empty()
                                   ? destination->name
                                   : destination->owner + "::" + destination->name;
        destination->body = clone_statements(base.body);
        for (std::size_t n = 0; n < destination->parameters.size(); ++n)
            destination->parameters[n].name = base.parameters[n].name;
        destination->source_path = base.source_path;
        destination->line = base.line;
        destination->column = base.column;
        names.statements(destination->body);
        consume_datamove(destination->annotations);
    }
}
} // namespace

} // namespace axiom
