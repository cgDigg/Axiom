// Applied before type checking: declarations keep their target identity, bodies move once.
namespace {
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

void apply_declaration_moves(ModuleAst &module) {
    std::vector<SpaceAst *> classes;
    for (auto &space : module.spaces)
        classes.push_back(&space);
    for (auto &space : module.models)
        classes.push_back(&space);
    std::unordered_set<const void *> removed, written;
    auto validate = [](const auto &declaration) {
        if (data_annotation(declaration.annotations, "database") &&
            data_annotation(declaration.annotations, "datamove"))
            throw SourceError("a declaration cannot be both @database and @datamove",
                              declaration.line, declaration.column);
    };
    for (const auto *space : classes)
        validate(*space);
    for (const auto &function : module.functions)
        validate(function);
    for (const auto *space : classes)
        for (const auto &method : space->methods)
            validate(method);
    for (auto *source : classes) {
        const auto *move = data_annotation(source->annotations, "datamove");
        if (!move)
            continue;
        std::vector<SpaceAst *> matches;
        for (auto *candidate : classes)
            if (candidate->name == move->argument &&
                data_annotation(candidate->annotations, "database"))
                matches.push_back(candidate);
        if (matches.size() != 1)
            throw SourceError("@datamove requires one matching @database class: " + move->argument,
                              move->line, move->column);
        auto &target = *matches.front();
        if (&target == source || source->visibility != target.visibility ||
            source->model_parameter != target.model_parameter ||
            source->unsigned_class != target.unsigned_class)
            throw SourceError("@datamove class attributes must match the target", move->line,
                              move->column);
        if (!written.insert(&target).second)
            throw SourceError("multiple @datamove sources for one target", move->line,
                              move->column);
        auto short_name = source->name;
        const auto prefix = source->namespace_name.empty()
                                ? std::string{}
                                : lower_namespace_name(source->namespace_name + "::");
        if (!prefix.empty() && short_name.starts_with(prefix))
            short_name.erase(0, prefix.size());
        MovedBodyNames names{source->name, target.name, short_name, true};
        target.members = std::move(source->members);
        target.methods = std::move(source->methods);
        target.friends = std::move(source->friends);
        for (auto &friend_item : target.friends)
            names.name(friend_item.target);
        target.base_name = source->base_name;
        target.model_base = std::move(source->model_base);
        if (target.model_base)
            names.type(*target.model_base);
        target.non_type = source->non_type;
        for (auto &member : target.members) {
            names.type(member.type);
            if (member.initializer)
                names.expression(*member.initializer);
        }
        for (auto &method : target.methods) {
            method.owner = target.name;
            method.namespace_name = target.namespace_name;
            method.origin = target.origin;
            names.type(method.result);
            for (auto &parameter : method.parameters)
                names.type(parameter.type);
            names.statements(method.body);
        }
        removed.insert(source);
    }
    auto erase_classes = [&](auto &spaces) {
        std::erase_if(spaces, [&](const auto &space) {
            return removed.contains(&space);
        });
    };
    // Addresses are valid until all moves have been planned/applied.
    erase_classes(module.spaces);
    erase_classes(module.models);
    removed.clear();
    written.clear();
    std::vector<FunctionAst *> functions;
    for (auto &function : module.functions)
        functions.push_back(&function);
    for (auto &space : module.spaces)
        for (auto &method : space.methods)
            functions.push_back(&method);
    for (auto &space : module.models)
        for (auto &method : space.methods)
            functions.push_back(&method);
    for (auto *source : functions) {
        const auto *move = data_annotation(source->annotations, "datamove");
        if (!move)
            continue;
        auto full_name = [](const FunctionAst &function) {
            if (function.owner.empty())
                return function.name;
            if (function.namespace_name.empty())
                return lower_namespace_name(function.owner + "::" + function.name);
            const auto prefix = lower_namespace_name(function.namespace_name + "::");
            const auto owner = function.owner.starts_with(prefix)
                                   ? function.owner.substr(prefix.size())
                                   : function.owner;
            return lower_namespace_name(function.namespace_name + "::" + owner +
                                        "::" + function.name);
        };
        std::vector<FunctionAst *> matches;
        for (auto *candidate : functions) {
            if (full_name(*candidate) != move->argument &&
                lower_namespace_name(full_name(*candidate)) != move->argument)
                continue;
            if (!data_annotation(candidate->annotations, "database") ||
                candidate->visibility != source->visibility ||
                candidate->result != source->result ||
                candidate->parameters.size() != source->parameters.size() ||
                candidate->owner.empty() != source->owner.empty() ||
                candidate->non_type_owner != source->non_type_owner ||
                candidate->model_parameter != source->model_parameter ||
                candidate->self_parameter_index != source->self_parameter_index ||
                candidate->operator_result != source->operator_result)
                continue;
            bool same = true;
            for (std::size_t n = 0; n < source->parameters.size(); ++n)
                same = same && source->parameters[n].type == candidate->parameters[n].type;
            if (same)
                matches.push_back(candidate);
        }
        if (matches.size() != 1)
            throw SourceError(
                "@datamove requires one @database function with identical signature and attributes: " +
                    move->argument,
                move->line, move->column);
        auto &target = *matches.front();
        if (&target == source || !written.insert(&target).second)
            throw SourceError("invalid or duplicate @datamove target", move->line, move->column);
        if (!source->native_name.empty() || !source->external_library.empty() ||
            !target.native_name.empty() || !target.external_library.empty())
            throw SourceError("@datamove requires source-defined function bodies", move->line,
                              move->column);
        auto short_name = source->name;
        const auto prefix = source->namespace_name.empty()
                                ? std::string{}
                                : lower_namespace_name(source->namespace_name + "::");
        if (!prefix.empty() && short_name.starts_with(prefix))
            short_name.erase(0, prefix.size());
        MovedBodyNames names{source->name, target.name, short_name, false};
        names.source_owner = source->owner;
        names.source_owner_short = source->owner;
        if (!prefix.empty() && names.source_owner_short.starts_with(prefix))
            names.source_owner_short.erase(0, prefix.size());
        names.source_key = full_name(*source);
        names.target_owner = target.owner;
        names.target_address =
            target.owner.empty() ? target.name : target.owner + "::" + target.name;
        target.body = std::move(source->body);
        for (std::size_t n = 0; n < target.parameters.size(); ++n)
            target.parameters[n].name = source->parameters[n].name;
        target.source_path = source->source_path;
        target.line = source->line;
        target.column = source->column;
        names.statements(target.body);
        removed.insert(source);
    }
    std::erase_if(module.functions, [&](const auto &function) {
        return removed.contains(&function);
    });
    for (auto &space : module.spaces)
        std::erase_if(space.methods, [&](const auto &method) {
            return removed.contains(&method);
        });
    for (auto &space : module.models)
        std::erase_if(space.methods, [&](const auto &method) {
            return removed.contains(&method);
        });
}
} // namespace
