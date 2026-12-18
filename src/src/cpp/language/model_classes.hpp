/*
 * Module: Instantiates class templates on demand and tracks concrete
 * declarations for semantic analysis.
 */

#pragma once
#include "compile_time.hpp"
// Included after compile_time.inc to reuse AST traversal and generic substitution.
namespace axiom::language_detail {
/*
 * Tracks pending concrete model instances and avoids duplicate instantiation.
 */
class ModelClasses {
  public:
    explicit ModelClasses(ModuleAst &module) : module_(module) {
        for (const auto &model : module.models)
            if (!models_.emplace(model.name, &model).second)
                throw SourceError("duplicate model class: " + model.name, model.line, model.column);
    }

    /*
     * Resolve a concrete model reference and discover its nested type
     * dependencies.
     */
    void type(Type &value) {
        if (!value.model_name.empty()) {
            if (!models_.contains(value.model_name))
                throw SourceError("unknown model class: " + value.model_name);
            type(value.signature.at(0));
            if (!contains_generic(value))
                instantiate(value);
        } else if (value.is_custom() && models_.contains(value.name)) {
            throw SourceError("model class requires an explicit type argument: " + value.name);
        } else if (value.is_array() || value.is_handle() || value.is_nullable()) {
            auto element = value.element_type();
            type(element);
        }
    }

    /*
     * Walk expression-owned types that may require a concrete class instance.
     */
    void expression(Expr &value) {
        if (value.model_type) {
            auto &model = *value.model_type;
            if (models_.contains(model.model_name) && !contains_generic(model)) {
                type(model);
                if (auto *call = dynamic_cast<CallExpr *>(&value))
                    call->name = model.name;
                if (auto *name = dynamic_cast<NameExpr *>(&value))
                    name->name = model.name;
            }
        } else if (const auto *call = dynamic_cast<CallExpr *>(&value);
                   call && models_.contains(lower_namespace_name(call->name)))
            throw SourceError("model class requires an explicit type argument: " + call->name,
                              value.line, value.column);
        if (auto *list = dynamic_cast<ListExpr *>(&value))
            type(list->element);
        if (auto *handle = dynamic_cast<HandleExpr *>(&value))
            type(handle->element);
        if (auto *null_value = dynamic_cast<NullExpr *>(&value); null_value && null_value->explicit_type)
            type(*null_value->explicit_type);
        CompileTimeEngine::children(value, [&](ExprPtr &child) {
            if (child)
                expression(*child);
        });
    }

    /*
     * Discover model references recursively throughout nested statement
     * bodies.
     */
    void statements(std::vector<StmtPtr> &body) {
        for (auto &statement : body) {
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
            } else if (auto *expr = dynamic_cast<ExprStmt *>(statement.get()))
                expression(*expr->value);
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

    /*
     * Process the signature and owned body of a function for model
     * dependencies.
     */
    void function(FunctionAst &function) {
        type(function.result);
        for (auto &parameter : function.parameters)
            type(parameter.type);
        statements(function.body);
    }

    /*
     * Visit the currently known declarations to discover the concrete model
     * instances they request.
     */
    void scan() {
        for (auto &alias : module_.aliases)
            type(alias.type);
        for (auto &global : module_.globals) {
            type(global.type);
            if (global.initializer)
                expression(*global.initializer);
        }
        for (auto &function : module_.functions)
            this->function(function);
        for (std::size_t index = 0; index < module_.spaces.size(); ++index) {
            auto &space = module_.spaces[index];
            if (models_.contains(space.name))
                throw SourceError("class and model have the same name: " + space.name);
            for (auto &member : space.members) {
                type(member.type);
                if (member.initializer)
                    expression(*member.initializer);
            }
            for (auto &method : space.methods)
                function(method);
        }
    }

  private:
    ModuleAst &module_;
    std::unordered_map<std::string, const SpaceAst *> models_;

    /*
     * Create a concrete class declaration using the bound argument; recursive
     * references are handled through the instance tracking state.
     */
    void instantiate(const Type &value) {
        if (std::any_of(module_.spaces.begin(), module_.spaces.end(), [&](const auto &space) {
                return space.name == value.name;
            }))
            return;
        const auto found = models_.find(value.model_name);
        if (found == models_.end())
            throw SourceError("unknown model class: " + value.model_name);
        const auto &source = *found->second;
        const auto &argument = value.signature.at(0);
        module_.spaces.emplace_back();
        auto &result = module_.spaces.back();
        result.name = value.name;
        result.annotations = source.annotations;
        result.namespace_name = source.namespace_name;
        result.origin = source.origin;
        result.source_path = source.source_path;
        result.visibility = source.visibility;
        result.non_type = source.non_type;
        result.unsigned_class = source.unsigned_class;
        result.line = source.line;
        result.column = source.column;
        result.friends = source.friends;
        result.base_name = source.base_name;
        if (source.model_base) {
            result.model_base = substitute_generic(*source.model_base, argument, source.model_parameter);
            type(*result.model_base);
            result.base_name = result.model_base->name;
        }
        for (const auto &member : source.members) {
            SpaceMember copy;
            copy.name = member.name;
            copy.type = substitute_generic(member.type, argument, source.model_parameter);
            copy.visibility = member.visibility;
            copy.constant = member.constant;
            copy.line = member.line;
            copy.column = member.column;
            copy.initializer = clone_expression(member.initializer.get(), &argument, source.model_parameter);
            type(copy.type);
            if (copy.initializer)
                expression(*copy.initializer);
            result.members.push_back(std::move(copy));
        }
        for (const auto &method : source.methods) {
            auto copy = specialize_function(method, uniform_bindings(method, argument),
                                            source.model_parameter);
            copy.owner = result.name;
            function(copy);
            result.methods.push_back(std::move(copy));
        }
    }
};
} // namespace
