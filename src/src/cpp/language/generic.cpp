/*
 * Module: Clones syntax trees and substitutes concrete generic bindings before
 * semantic checking and code generation.
 */

#include "language_internal.hpp"

namespace axiom::language_detail {

/*
 * Recursively replace the specified template parameter, including inside
 * compound types.
 */
Type substitute_generic(const Type &type, const Type &concrete, std::string_view parameter) {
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

/*
 * Check the allowed type set before a candidate can participate in generic
 * overload resolution.
 */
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

/*
 * Unify a pattern with a concrete argument without allowing an existing
 * binding to change incompatibly.
 */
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

/*
 * Deep-copy syntax ownership and apply substitutions so separate instances can
 * be checked independently.
 */
ExprPtr clone_expression(const Expr *source, const Type *concrete,
                         std::string_view generic_name) {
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
        node->list_literal = array->list_literal;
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
    result->using_hint = source->using_hint;
    result->line = source->line;
    result->column = source->column;
    return result;
}

/*
 * Copy nested expressions and bodies while retaining the source location for
 * diagnostics.
 */
StmtPtr clone_statement(const Statement &source, const Type *concrete,
                        std::string_view generic_name);

std::vector<StmtPtr> clone_statements(const std::vector<StmtPtr> &source, const Type *concrete,
                                      std::string_view generic_name) {
    std::vector<StmtPtr> result;
    for (const auto &statement : source)
        result.push_back(clone_statement(*statement, concrete, generic_name));
    return result;
}

StmtPtr clone_statement(const Statement &source, const Type *concrete,
                        std::string_view generic_name) {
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

/*
 * Construct a concrete function instance using its resolved type bindings and
 * a separately owned body.
 */
FunctionAst specialize_function(const FunctionAst &source, const GenericBindings &bindings,
                                std::string_view class_parameter) {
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

} // namespace axiom::language_detail
