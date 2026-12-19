/*
 * Module: Lowers checked AST nodes to bytecode, allocating slots and resolving
 * instruction positions and function references.
 */

#include "language_internal.hpp"

namespace axiom {
using namespace language_detail;

namespace {
bytecode::Instruction typed_array(bytecode::Program &program, const Type &element,
                                  std::uint32_t size) {
    const auto code = type_code(element);
    auto position = std::find(program.strings.begin(), program.strings.end(), code);
    if (position == program.strings.end()) {
        program.strings.push_back(code);
        position = program.strings.end() - 1;
    }
    return {bytecode::OpCode::make_array,
            0,
            bytecode::array_element_type_flag,
            size,
            static_cast<std::uint32_t>(position - program.strings.begin()),
            0};
}
} // namespace

/*
 * Assign local slots and instruction positions from the checked module.
 * Function and jump references must address the final program.
 */
bytecode::Program Compiler::compile(ModuleAst &module, bool executable) {
    bytecode::Program out;
    std::unordered_map<std::string, SpaceAst *> spaces;
    /*
     * Global and static fields share the program-wide slot allocation;
     * instance fields use their own layout.
     */
    std::unordered_map<std::string, std::uint32_t> static_slots;
    std::uint32_t next_static_slot{};
    for (auto &space : module.spaces) {
        spaces.emplace(space.name, &space);
        for (auto &member : space.members)
            if (member.visibility == Visibility::static_access)
                static_slots.emplace(space.name + "." + member.name, next_static_slot++);
    }
    for (auto &global : module.globals)
        global.slot = next_static_slot++;
    /*
     * Inherited fields occupy the prefix of an instance layout. Static fields
     * do not consume instance slots.
     */
    std::function<std::vector<SpaceMember *>(SpaceAst &)> physical_members = [&](SpaceAst &space) {
        std::vector<SpaceMember *> result;
        if (!space.base_name.empty())
            result = physical_members(*spaces.at(space.base_name));
        for (auto &member : space.members)
            if (member.visibility != Visibility::static_access)
                result.push_back(&member);
        return result;
    };
    std::unordered_set<std::string> called_symbols, called_names, called_origins;
    std::string dependency_origin;
    /*
     * Use both the canonical signature and origin when tracking dependencies
     * across source imports.
     */
    auto record_origin = [&](const std::string &symbol, const std::string &origin) {
        called_symbols.insert(symbol);
        called_origins.insert(symbol + '\x1f' + origin);
    };
    auto record_symbol = [&](const std::string &symbol) {
        called_symbols.insert(symbol);
        if (!module.restrict_imports || !symbol.starts_with("_F"))
            return;
        const auto imports = module.direct_imports.find(dependency_origin);
        for (const auto &candidate : module.functions) {
            if (candidate.generic_template || ast_function_symbol(candidate) != symbol)
                continue;
            if (candidate.origin.empty() || candidate.origin == dependency_origin ||
                (candidate.visibility == Visibility::public_access &&
                 imports != module.direct_imports.end() &&
                 imports->second.contains(candidate.origin)))
                called_origins.insert(symbol + '\x1f' + candidate.origin);
        }
    };
    /*
     * Traverse checked expressions to retain explicit and implicit function
     * references, including operator overloads and callable addresses.
     */
    std::function<void(const Expr *)> find_calls = [&](const Expr *expression) {
        if (!expression)
            return;
        if (auto *address = dynamic_cast<const NameExpr *>(expression);
            address && address->function_address) {
            record_origin(address->resolved_symbol, address->resolved_origin);
            return;
        }
        if (auto *null_value = dynamic_cast<const NullExpr *>(expression)) {
            if (!null_value->builtin_default && !null_value->resolved_symbol.empty())
                record_origin(null_value->resolved_symbol, null_value->resolved_origin);
        } else if (auto *read = dynamic_cast<const NullableReadExpr *>(expression)) {
            find_calls(read->value.get());
        } else if (auto *update = dynamic_cast<const UpdateExpr *>(expression)) {
            find_calls(update->target.get());
            find_calls(update->calculation.get());
        } else if (auto *cast_82 = dynamic_cast<const LiteralExpr *>(expression)) {
            if (cast_82->object_string)
                record_symbol(function_symbol("init", {Type::string}, Type::integer, "string"));
        } else if (auto *cast_83 = dynamic_cast<const CallExpr *>(expression)) {
            if (!cast_83->resolved_symbol.empty())
                record_origin(cast_83->resolved_symbol, cast_83->resolved_origin);
            else
                called_names.insert(cast_83->name);
            for (const auto &argument : cast_83->arguments)
                find_calls(argument.get());
        } else if (auto *cast_84 = dynamic_cast<const MethodCallExpr *>(expression)) {
            if (cast_84->resolved_symbol == "$str.init_int")
                record_symbol(function_symbol("$str_int_str", {Type::integer}, Type::string));
            else if (!cast_84->resolved_symbol.starts_with("$") ||
                     cast_84->resolved_symbol.starts_with("_F$str_"))
                record_symbol(cast_84->resolved_symbol);
            find_calls(cast_84->receiver.get());
            for (const auto &argument : cast_84->arguments)
                find_calls(argument.get());
        } else if (auto *cast_85 = dynamic_cast<const InitListExpr *>(expression)) {
            record_symbol(cast_85->resolved_symbol);
            for (const auto &argument : cast_85->arguments)
                find_calls(argument.get());
        } else if (auto *cast_86 = dynamic_cast<const BinaryExpr *>(expression)) {
            if (cast_86->overloaded)
                record_symbol(cast_86->resolved_symbol);
            find_calls(cast_86->left.get());
            find_calls(cast_86->right.get());
        } else if (auto *cast_87 = dynamic_cast<const HandleExpr *>(expression))
            find_calls(cast_87->value.get());
        else if (auto *cast_88 = dynamic_cast<const DerefExpr *>(expression))
            find_calls(cast_88->value.get());
        else if (auto *cast_89 = dynamic_cast<const ArrayLiteralExpr *>(expression))
            for (const auto &value : cast_89->values)
                find_calls(value.get());
        else if (auto *slice = dynamic_cast<const SliceExpr *>(expression)) {
            find_calls(slice->value.get());
            find_calls(slice->lower.get());
            find_calls(slice->upper.get());
        } else if (auto *cast_90 = dynamic_cast<const IndexExpr *>(expression)) {
            if (cast_90->overloaded)
                record_symbol(cast_90->resolved_symbol);
            find_calls(cast_90->value.get());
            find_calls(cast_90->index.get());
        } else if (auto *cast_91 = dynamic_cast<const SizeExpr *>(expression))
            find_calls(cast_91->value.get());
        else if (auto *cast_92 = dynamic_cast<const MemberExpr *>(expression))
            find_calls(cast_92->value.get());
    };
    std::function<void(const std::vector<StmtPtr> &)> find_statement_calls = [&](const auto &body) {
        for (const auto &statement : body) {
            if (auto *cast_93 = dynamic_cast<const VariableStmt *>(statement.get()))
                find_calls(cast_93->initializer.get());
            else if (auto *cast_94 = dynamic_cast<const AssignStmt *>(statement.get())) {
                find_calls(cast_94->target.get());
                find_calls(cast_94->value.get());
            } else if (auto *cast_95 = dynamic_cast<const ReturnStmt *>(statement.get()))
                find_calls(cast_95->value.get());
            else if (auto *cast_96 = dynamic_cast<const ThrowStmt *>(statement.get()))
                find_calls(cast_96->value.get());
            else if (auto *cast_97 = dynamic_cast<const ExprStmt *>(statement.get()))
                find_calls(cast_97->value.get());
            else if (auto *cast_98 = dynamic_cast<const IfStmt *>(statement.get())) {
                find_calls(cast_98->condition.get());
                find_statement_calls(cast_98->then_body);
                find_statement_calls(cast_98->else_body);
            } else if (auto *cast_99 = dynamic_cast<const WhileStmt *>(statement.get())) {
                find_calls(cast_99->condition.get());
                find_statement_calls(cast_99->body);
            } else if (auto *cast_100 = dynamic_cast<const LoopStmt *>(statement.get()))
                find_statement_calls(cast_100->body);
            else if (auto *cast_101 = dynamic_cast<const TryStmt *>(statement.get())) {
                find_statement_calls(cast_101->body);
                for (const auto &clause : cast_101->catches)
                    find_statement_calls(clause.body);
            } else if (auto *cast_102 = dynamic_cast<const SwitchStmt *>(statement.get())) {
                if (!cast_102->equality_symbol.empty())
                    record_symbol(cast_102->equality_symbol);
                find_calls(cast_102->value.get());
                for (const auto &item : cast_102->cases) {
                    find_calls(item.value.get());
                    find_statement_calls(item.body);
                }
                find_statement_calls(cast_102->default_body);
            }
        }
    };
    for (const auto &global : module.globals) {
        dependency_origin = global.origin;
        find_calls(global.initializer.get());
    }
    std::unordered_set<const FunctionAst *> needed;
    if (module.restrict_imports) {
        bool changed = true;
        while (changed) {
            changed = false;
            auto visit = [&](const FunctionAst &function) {
                if (function.generic_template)
                    return;
                const bool root = function.origin == "__root" && function.native_name.empty();
                const auto symbol = ast_function_symbol(function);
                if ((root || called_origins.contains(symbol + '\x1f' + function.origin) ||
                     (!function.owner.empty() && called_symbols.contains(symbol)) ||
                     called_names.contains(function.name)) &&
                    needed.insert(&function).second) {
                    dependency_origin = function.origin;
                    find_statement_calls(function.body);
                    changed = true;
                }
            };
            for (const auto &function : module.functions)
                visit(function);
            for (const auto &space : module.spaces) {
                dependency_origin = space.origin;
                for (const auto &member : space.members)
                    find_calls(member.initializer.get());
                for (const auto &method : space.methods)
                    visit(method);
            }
        }
    } else {
        for (const auto &function : module.functions)
            find_statement_calls(function.body);
        for (const auto &space : module.spaces) {
            for (const auto &member : space.members)
                find_calls(member.initializer.get());
            for (const auto &method : space.methods)
                find_statement_calls(method.body);
        }
    }
    /*
     * Decide which implementations survive the dependency scan before
     * assigning final function indices.
     */
    auto retained = [&](FunctionAst &function) {
        if (function.const_function)
            return false;
        if (function.native_name.empty())
            return !module.restrict_imports || needed.contains(&function);
        const auto symbol = ast_function_symbol(function);
        return called_symbols.contains(symbol) ||
               (function.owner.empty() && called_names.contains(function.name));
    };
    std::vector<FunctionAst *> units;
    for (auto &function : module.functions)
        if (!function.generic_template && retained(function))
            units.push_back(&function);
    for (auto &space : module.spaces)
        for (auto &method : space.methods)
            if (!method.generic_template && retained(method))
                units.push_back(&method);
    if (executable && module.restrict_imports) {
        const auto main = std::find_if(units.begin(), units.end(), [](const auto *function) {
            return function->name == "main" && function->origin == "__root";
        });
        if (main != units.end())
            std::rotate(units.begin(), main, main + 1);
    }
    if (units.empty()) {
        if (executable)
            throw SourceError("module contains no functions");
        out.functions.push_back({"$compile_time_library", "_F_compile_time_libraryv",
                                 static_cast<std::uint32_t>(Type::void_type), 0, 0, 0, 0, 1, 0});
        out.code.push_back({bytecode::OpCode::RET});
        auto retain = [&](const FunctionAst &function) {
            if (!std::any_of(function.annotations.begin(), function.annotations.end(),
                             [](const Annotation &a) {
                                 return a.name == "debug";
                             }))
                return;
            std::string tags;
            for (const auto &a : function.annotations)
                tags += "@" + a.name + (a.argument.empty() ? "" : "(" + a.argument + ")") + " ";
            auto symbol = function.generic_template
                              ? function.owner + "::" + function.name + "<template>"
                              : ast_function_symbol(function);
            out.debug_records.push_back(
                {function.source_path, symbol, tags, function.line, function.column, 0, 0});
        };
        for (const auto &function : module.functions)
            retain(function);
        for (const auto &space : module.spaces)
            for (const auto &method : space.methods)
                retain(method);
        return out;
    }
    for (const auto &item : module.imports) {
        if (!item.dynamic_path.empty()) {
            const auto dependency = detail::dynamic_import_dependency(item.name, item.dynamic_path);
            if (std::find(out.dependencies.begin(), out.dependencies.end(), dependency) ==
                out.dependencies.end())
                out.dependencies.push_back(dependency);
        }
    }
    for (const auto *unit : units) {
        if (!unit->external_library.empty() &&
            std::find(out.dependencies.begin(), out.dependencies.end(), unit->external_library) ==
                out.dependencies.end()) {
            out.dependencies.push_back(unit->external_library);
        }
    }
    auto function_key = [](const std::string &symbol, const std::string &origin) {
        return symbol + '\x1f' + origin;
    };
    std::unordered_map<std::string, std::uint32_t> fn_index;
    std::string emitting_origin;
    /*
     * Resolve each reference through the same function-index mapping used when
     * emitting calls.
     */
    auto lookup_function = [&](const std::string &key) {
        if (module.restrict_imports && key.starts_with("_F") &&
            key.find('\x1f') == std::string::npos) {
            if (const auto own = fn_index.find(function_key(key, emitting_origin));
                own != fn_index.end())
                return own->second;
            if (const auto builtin = fn_index.find(function_key(key, ""));
                builtin != fn_index.end())
                return builtin->second;
            const auto imports = module.direct_imports.find(emitting_origin);
            std::optional<std::uint32_t> selected;
            if (imports != module.direct_imports.end())
                for (const auto &origin : imports->second)
                    if (const auto imported = fn_index.find(function_key(key, origin));
                        imported != fn_index.end()) {
                        if (selected)
                            throw SourceError("ambiguous compiled function scope: " + key);
                        selected = imported->second;
                    }
            if (selected)
                return *selected;
        }
        const auto found = fn_index.find(key);
        if (found == fn_index.end()) {
            auto label = key;
            std::replace(label.begin(), label.end(), '\x1f', '@');
            throw SourceError("missing compiled function dependency: " + label);
        }
        return found->second;
    };
    std::function<void(const Type &)> retain_nullable_type = [&](const Type &type) {
        if (type.is_nullable())
            out.strings.push_back(type_code(type));
        if (type.is_nullable() || type.is_array() || type.is_handle())
            retain_nullable_type(type.element_type());
        if (type.is_fhandle())
            for (const auto &item : type.signature)
                retain_nullable_type(item);
    };
    for (const auto *unit : units) {
        retain_nullable_type(unit->result);
        for (const auto &parameter : unit->parameters)
            retain_nullable_type(parameter.type);
    }
    for (std::uint32_t index = 0; index < units.size(); ++index) {
        auto &function = *units[index];
        auto symbol = ast_function_symbol(function);
        if (!fn_index.emplace(function_key(symbol, function.origin), index).second) {
            throw SourceError("duplicate compiled symbol: " + symbol);
        }
        fn_index.emplace(symbol, index);
        if (function.owner.empty())
            fn_index.emplace(function.name, index);
    }
    std::vector<std::pair<std::size_t, bytecode::Program::DebugRecord>> local_debug;
    out.entry_function = executable ? lookup_function("main") : 0;
    for (auto *unit : units) {
        auto &f = *unit;
        emitting_origin = f.origin;
        auto start = static_cast<std::uint32_t>(out.code.size());
        std::unordered_map<std::string, std::uint32_t> locals;
        const auto receives_self = !f.owner.empty() && f.visibility != Visibility::static_access &&
                                   !f.non_type_owner && f.name != "null";
        if (receives_self)
            locals["self"] = static_cast<std::uint32_t>(locals.size());
        for (auto &p : f.parameters)
            locals[p.name] = static_cast<std::uint32_t>(locals.size());
        if (!f.external_library.empty()) {
            auto symbol = ast_function_symbol(f);
            auto dependency =
                std::find(out.dependencies.begin(), out.dependencies.end(), f.external_library);
            auto dependency_index =
                static_cast<std::uint32_t>(std::distance(out.dependencies.begin(), dependency));
            auto has_self = receives_self;
            out.strings.push_back(f.name);
            out.strings.push_back(symbol);
            out.functions.push_back(
                {f.name, std::move(symbol), static_cast<std::uint32_t>(f.result),
                 static_cast<std::uint32_t>(f.parameters.size() + (has_self ? 1 : 0)),
                 static_cast<std::uint32_t>(locals.size()), 0, start, 0,
                 (f.c_external ? c_external_flag : external_flag) | dependency_index});
            continue;
        }
        if (!f.native_name.empty()) {
            auto symbol = ast_function_symbol(f);
            auto has_self = receives_self;
            out.strings.push_back(f.name);
            out.strings.push_back(symbol);
            out.functions.push_back(
                {f.name, std::move(symbol), static_cast<std::uint32_t>(f.result),
                 static_cast<std::uint32_t>(f.parameters.size() + (has_self ? 1 : 0)),
                 static_cast<std::uint32_t>(locals.size()), 16, start, 0,
                 native_flag | native_id(f.native_name)});
            continue;
        }
        auto describe_local = [&](const std::string &name, const std::string &type,
                                  std::uint32_t line, std::uint32_t slot) {
            if (f.source_path.empty())
                return;
            std::ostringstream description;
            description << "@local " << std::quoted(name) << ' ' << std::quoted(type);
            local_debug.emplace_back(out.functions.size(), bytecode::Program::DebugRecord{
                f.source_path, ast_function_symbol(f), description.str(), line, slot, 0, 0});
        };
        if (receives_self)
            describe_local("self", f.owner, f.line, locals.at("self"));
        for (const auto &parameter : f.parameters)
            describe_local(parameter.name, parameter.type.display(), parameter.line,
                           locals.at(parameter.name));
        for (const auto &parameter : f.parameters) {
            if (!parameter.type.is_unsigned_numeric())
                continue;
            const auto slot = locals.at(parameter.name);
            out.code.push_back({bytecode::OpCode::LLCL, 0, 0, slot});
            out.code.push_back({bytecode::OpCode::checked_unsigned, 0, 0, 0,
                                parameter.type == Type::unsigned_floating ? 1u : 0u});
            out.code.push_back({bytecode::OpCode::SLCL, 0, 0, slot});
        }
        auto intern_string = [&](const std::string &value) {
            auto found = std::find(out.strings.begin(), out.strings.end(), value);
            if (found != out.strings.end())
                return static_cast<std::uint32_t>(std::distance(out.strings.begin(), found));
            out.strings.push_back(value);
            return static_cast<std::uint32_t>(out.strings.size() - 1);
        };
        auto emit_object = [&](const std::string &name, std::uint32_t member_count) {
            std::string ancestry;
            if (spaces.contains(name)) {
                for (auto *base = spaces.at(name); !base->base_name.empty();) {
                    base = spaces.at(base->base_name);
                    ancestry += base->name + '\n';
                }
            }
            out.code.push_back({bytecode::OpCode::new_object, 0,
                                ancestry.empty() ? std::uint8_t{0} : bytecode::object_ancestry_flag,
                                intern_string(name), member_count,
                                ancestry.empty() ? 0 : intern_string(ancestry)});
        };
        std::optional<std::uint32_t> caught_message_slot;
        auto temporary_slot = [&]() {
            const auto slot = static_cast<std::uint32_t>(locals.size());
            locals["$update" + std::to_string(slot)] = slot;
            return slot;
        };
        std::function<void(Expr &)> expr;
        std::function<void(Expr &, const Type &)> expr_for_target;
        std::function<void(std::vector<StmtPtr> &)> stmts;

        struct InlineReturn {
            Type result;
            std::uint32_t slot;
            std::vector<std::size_t> exits;
        };

        std::vector<InlineReturn> inline_returns;
        std::vector<FunctionAst *> inline_stack;
        std::size_t inline_expansions{};
        std::size_t active_tries{};
        std::size_t debug_depth{};
        auto inline_call = [&](FunctionAst &callee, std::vector<ExprPtr> &arguments,
                               Expr *receiver = nullptr) {
            if (std::find(inline_stack.begin(), inline_stack.end(), &callee) !=
                    inline_stack.end() ||
                inline_stack.size() >= 32 || ++inline_expansions > 4096)
                throw SourceError("recursive inline expansion or expansion limit exceeded: " +
                                      callee.name,
                                  callee.line, callee.column);
            std::optional<std::uint32_t> receiver_slot;
            if (receiver) {
                expr(*receiver);
                receiver_slot = temporary_slot();
                out.code.push_back({bytecode::OpCode::SLCL, 0, 0, *receiver_slot});
            }
            std::vector<std::uint32_t> argument_slots;
            for (std::size_t index = 0; index < arguments.size(); ++index) {
                expr_for_target(*arguments[index], callee.parameters[index].type);
                auto slot = temporary_slot();
                out.code.push_back({bytecode::OpCode::SLCL, 0, 0, slot});
                argument_slots.push_back(slot);
            }
            auto outer_locals = locals;
            auto outer_tries = active_tries;
            const auto result = temporary_slot();
            auto allocated = locals.size();
            locals.clear();
            for (std::uint32_t index = 0; index < allocated; ++index)
                locals["$inline" + std::to_string(index)] = index;
            if (receiver_slot) {
                locals.erase("$inline" + std::to_string(*receiver_slot));
                locals["self"] = *receiver_slot;
            }
            for (std::size_t index = 0; index < argument_slots.size(); ++index) {
                // Replace a placeholder, keeping locals.size() equal to the high-water slot count.
                locals.erase("$inline" + std::to_string(argument_slots[index]));
                locals[callee.parameters[index].name] = argument_slots[index];
            }
            active_tries = 0;
            inline_stack.push_back(&callee);
            inline_returns.push_back({callee.result, result, {}});
            const auto outer_origin = std::exchange(emitting_origin, callee.origin);
            stmts(callee.body);
            emitting_origin = outer_origin;
            const auto end = static_cast<std::uint32_t>(out.code.size());
            if (callee.result == Type::void_type) {
                out.constants.emplace_back(std::monostate{});
                out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                    static_cast<std::uint32_t>(out.constants.size() - 1)});
            } else
                out.code.push_back({bytecode::OpCode::LLCL, 0, 0, result});
            for (auto exit : inline_returns.back().exits)
                out.code[exit].a = end;
            inline_returns.pop_back();
            inline_stack.pop_back();
            allocated = locals.size();
            locals = std::move(outer_locals);
            while (locals.size() < allocated) {
                auto slot = static_cast<std::uint32_t>(locals.size());
                locals["$inlined" + std::to_string(slot)] = slot;
            }
            active_tries = outer_tries;
        };
        auto emit_call = [&](std::uint32_t target, std::uint32_t count) {
            auto &callee = *units.at(target);
            if (!callee.inline_function) {
                out.code.push_back({bytecode::OpCode::call, 0, 0, target, count});
                return;
            }
            const bool has_self = !callee.owner.empty() &&
                                  callee.visibility != Visibility::static_access &&
                                  !callee.non_type_owner && callee.name != "null";
            std::vector<ExprPtr> arguments(count);
            for (std::size_t index = count; index-- > 0;) {
                auto slot = temporary_slot();
                out.code.push_back({bytecode::OpCode::SLCL, 0, 0, slot});
                auto name = std::make_unique<NameExpr>();
                name->name = "$update" + std::to_string(slot);
                name->inferred = has_self && index == 0
                                     ? Type::custom(callee.owner)
                                     : callee.parameters[index - (has_self ? 1 : 0)].type;
                arguments[index] = std::move(name);
            }
            ExprPtr receiver;
            if (has_self) {
                receiver = std::move(arguments.front());
                arguments.erase(arguments.begin());
            }
            inline_call(callee, arguments, receiver.get());
        };
        const auto emit_unsigned_binary = [&](const BinaryExpr &binary) {
            using bytecode::OpCode;
            out.code.push_back({OpCode::checked_unsigned, 0, 0,
                                static_cast<std::uint32_t>(unsigned_opcode(binary.op)),
                                binary.left->inferred == Type::unsigned_integer
                                    ? (binary.op == "/" ? 2u : 0u)
                                    : binary.inferred == Type::unsigned_floating ? 1u : 0u});
        };
        expr = [&](Expr &e) {
            if (auto *read = dynamic_cast<NullableReadExpr *>(&e)) {
                expr(*read->value);
                out.code.push_back({bytecode::OpCode::load_member, 0, 0, read->presence ? 0u : 1u});
                return;
            }
            if (dynamic_cast<NoneExpr *>(&e))
                throw SourceError("None requires a nullable contextual type", e.line, e.column);
            struct ExpressionDebugScope {
                bytecode::Program &program;
                const FunctionAst &function;
                Expr &expression;
                std::uint32_t begin;
                bool enabled;
                ~ExpressionDebugScope() {
                    if (enabled && expression.line)
                        program.debug_records.push_back(
                            {function.source_path, ast_function_symbol(function), "",
                             expression.line, expression.column, begin,
                             static_cast<std::uint32_t>(program.code.size())});
                }
            } expression_debug{out, inline_stack.empty() ? f : *inline_stack.back(), e,
                               static_cast<std::uint32_t>(out.code.size()), debug_depth > 0};
            if (auto *update = dynamic_cast<UpdateExpr *>(&e)) {
                auto *name = dynamic_cast<NameExpr *>(update->target.get());
                auto *member = dynamic_cast<MemberExpr *>(update->target.get());
                auto *index = dynamic_cast<IndexExpr *>(update->target.get());
                auto *deref = dynamic_cast<DerefExpr *>(update->target.get());
                std::optional<std::uint32_t> receiver, subscript;
                if (member && !member->static_member) {
                    expr(*member->value);
                    receiver = temporary_slot();
                    out.code.push_back({bytecode::OpCode::SLCL, 0, 0, *receiver});
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, *receiver});
                    out.code.push_back({bytecode::OpCode::load_member, 0, 0, member->member_index});
                } else if (index || deref) {
                    expr(index ? *index->value : *deref->value);
                    receiver = temporary_slot();
                    out.code.push_back({bytecode::OpCode::SLCL, 0, 0, *receiver});
                    if (index) {
                        expr(*index->index);
                    } else {
                        out.constants.emplace_back(std::int64_t{0});
                        out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                            static_cast<std::uint32_t>(out.constants.size() - 1)});
                    }
                    subscript = temporary_slot();
                    out.code.push_back({bytecode::OpCode::SLCL, 0, 0, *subscript});
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, *receiver});
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, *subscript});
                    out.code.push_back({bytecode::OpCode::load_index, 0, 0, 0,
                                        deref ? bytecode::handle_access : 0});
                } else {
                    expr(*update->target);
                }
                const auto previous = temporary_slot();
                out.code.push_back({bytecode::OpCode::SLCL, 0, 0, previous});
                expr(*update->calculation->right);
                const auto operand = temporary_slot();
                out.code.push_back({bytecode::OpCode::SLCL, 0, 0, operand});
                const auto &calculation = *update->calculation;
                out.code.push_back({bytecode::OpCode::LLCL, 0, 0,
                                    calculation.receiver_right ? operand : previous});
                out.code.push_back({bytecode::OpCode::LLCL, 0, 0,
                                    calculation.receiver_right ? previous : operand});
                if (calculation.inferred.is_unsigned_numeric() && !calculation.overloaded) {
                    emit_unsigned_binary(calculation);
                } else if (calculation.overloaded) {
                    emit_call(lookup_function(calculation.resolved_symbol), 2);
                } else if (calculation.op == "-") {
                    out.code.push_back({bytecode::OpCode::subtract});
                } else {
                    static const std::unordered_map<std::string, bytecode::OpCode> operations{
                        {"+", bytecode::OpCode::ADD},
                        {"*", bytecode::OpCode::multiply},
                        {"/", bytecode::OpCode::divide},
                        {"//", bytecode::OpCode::floor_divide}};
                    out.code.push_back({operations.at(calculation.op)});
                }
                const auto result = temporary_slot();
                out.code.push_back({bytecode::OpCode::SLCL, 0, 0, result});
                if (name) {
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, result});
                    out.code.push_back({bytecode::OpCode::SLCL, 0, 0, locals.at(name->name)});
                } else if (member) {
                    if (!member->static_member) {
                        out.code.push_back({bytecode::OpCode::LLCL, 0, 0, *receiver});
                    }
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, result});
                    out.code.push_back({member->static_member ? bytecode::OpCode::store_static
                                                              : bytecode::OpCode::store_member,
                                        0, 0, member->member_index});
                    out.code.push_back({bytecode::OpCode::pop});
                } else {
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, *receiver});
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, *subscript});
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, result});
                    out.code.push_back({bytecode::OpCode::store_index, 0, 0, 0,
                                        deref ? bytecode::handle_access : 0});
                    out.code.push_back({bytecode::OpCode::pop});
                }
                out.code.push_back(
                    {bytecode::OpCode::LLCL, 0, 0, update->postfix ? previous : result});
                return;
            }
            if (auto *cast_103 = dynamic_cast<LiteralExpr *>(&e)) {
                if (cast_103->object_string) {
                    auto temporary = static_cast<std::uint32_t>(locals.size());
                    locals["$string" + std::to_string(temporary)] = temporary;
                    out.code.push_back(
                        {bytecode::OpCode::new_object, 0, 0, intern_string("string"), 0});
                    out.code.push_back({bytecode::OpCode::SLCL, 0, 0, temporary});
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, temporary});
                    out.constants.push_back(cast_103->value);
                    out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                        static_cast<std::uint32_t>(out.constants.size() - 1)});
                    auto symbol = function_symbol("init", {Type::string}, Type::integer, "string");
                    out.code.push_back({bytecode::OpCode::call, 0, 0, lookup_function(symbol), 2});
                    out.code.push_back({bytecode::OpCode::pop});
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, temporary});
                    return;
                }
                out.constants.push_back(cast_103->value);
                out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                    static_cast<std::uint32_t>(out.constants.size() - 1)});
                return;
            }
            if (auto *cast_104 = dynamic_cast<NameExpr *>(&e)) {
                if (cast_104->function_address) {
                    out.minor = 4;
                    out.code.push_back({bytecode::OpCode::function_ref, 0, 0,
                                        lookup_function(cast_104->resolved_symbol)});
                    return;
                }
                out.code.push_back(
                    {cast_104->global ? bytecode::OpCode::load_static : bytecode::OpCode::LLCL, 0,
                     0, cast_104->global ? cast_104->global_index : locals.at(cast_104->name)});
                return;
            }
            if (auto *null_value = dynamic_cast<NullExpr *>(&e)) {
                if (null_value->builtin_default) {
                    const auto &type = *null_value->explicit_type;
                    if (type.is_list()) {
                        out.code.push_back(typed_array(out, type.element_type(), 0));
                        return;
                    }
                    if (type.is_custom()) {
                        out.code.push_back(
                            {bytecode::OpCode::new_object, 0, 0, intern_string(type.name), 0});
                        return;
                    }
                    if (type == Type::floating) {
                        out.constants.emplace_back(0.0);
                    } else if (type == Type::boolean) {
                        out.constants.emplace_back(false);
                    } else if (type == Type::string) {
                        out.constants.emplace_back(std::string{});
                    } else {
                        out.constants.emplace_back(std::int64_t{0});
                    }
                    out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                        static_cast<std::uint32_t>(out.constants.size() - 1)});
                    return;
                }
                const auto key =
                    null_value->resolved_origin.empty()
                        ? null_value->resolved_symbol
                        : function_key(null_value->resolved_symbol, null_value->resolved_origin);
                emit_call(lookup_function(key), 0);
                return;
            }
            if (auto *list = dynamic_cast<ListExpr *>(&e)) {
                out.code.push_back(typed_array(out, list->element, 0));
                return;
            }
            if (auto *cast_106 = dynamic_cast<HandleExpr *>(&e)) {
                expr(*cast_106->value);
                out.code.push_back({bytecode::OpCode::make_array, 0, 0, 1});
                return;
            }
            if (auto *cast_107 = dynamic_cast<DerefExpr *>(&e)) {
                expr(*cast_107->value);
                out.constants.emplace_back(std::int64_t{0});
                out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                    static_cast<std::uint32_t>(out.constants.size() - 1)});
                out.code.push_back(
                    {bytecode::OpCode::load_index, 0, 0, 0, bytecode::handle_access});
                return;
            }
            if (auto *x = dynamic_cast<CallExpr *>(&e)) {
                if (x->name == "$unsigned_int" || x->name == "$unsigned_float") {
                    expr(*x->arguments.front());
                    out.code.push_back({bytecode::OpCode::checked_unsigned, 0, 0, 0,
                                        x->name == "$unsigned_float" ? 1u :
                                            x->arguments.front()->inferred == Type::unsigned_integer ? 0u : 3u});
                    return;
                }
                if (x->name == "$interpolate" && x->arguments.at(0)->inferred == Type::string) {
                    expr(*x->arguments.front());
                    return;
                }
                if (x->constructs_space) {
                    auto temporary = static_cast<std::uint32_t>(locals.size());
                    locals["$object" + std::to_string(temporary)] = temporary;
                    emit_object(x->name, x->member_count);
                    out.code.push_back({bytecode::OpCode::SLCL, 0, 0, temporary});
                    std::uint32_t member_index{};
                    for (auto *member : physical_members(*spaces.at(x->name))) {
                        if (member->initializer) {
                            out.code.push_back({bytecode::OpCode::LLCL, 0, 0, temporary});
                            expr_for_target(*member->initializer, member->type);
                            out.code.push_back(
                                {bytecode::OpCode::store_member, 0, 0, member_index});
                            out.code.push_back({bytecode::OpCode::pop});
                        }
                        ++member_index;
                    }
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, temporary});
                    auto function_index = lookup_function(x->resolved_symbol);
                    auto *target = units.at(function_index);
                    for (std::size_t n = 0; n < x->arguments.size(); ++n)
                        expr_for_target(*x->arguments[n], target->parameters[n].type);
                    emit_call(function_index, static_cast<std::uint32_t>(x->arguments.size() + 1));
                    out.code.push_back({bytecode::OpCode::pop});
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, temporary});
                    return;
                }
                auto symbol = x->resolved_symbol.empty() ? x->name : x->resolved_symbol;
                auto key =
                    x->resolved_origin.empty() ? symbol : function_key(symbol, x->resolved_origin);
                auto function_index = lookup_function(key);
                auto *target = units.at(function_index);
                if (target->inline_function) {
                    inline_call(*target, x->arguments);
                    return;
                }
                for (std::size_t n = 0; n < x->arguments.size(); ++n)
                    expr_for_target(*x->arguments[n], target->parameters[n].type);
                out.code.push_back({bytecode::OpCode::call, 0, 0, function_index,
                                    static_cast<std::uint32_t>(x->arguments.size())});
                return;
            }
            if (auto *cast_108 = dynamic_cast<InitListExpr *>(&e)) {
                auto temporary = static_cast<std::uint32_t>(locals.size());
                locals["$object" + std::to_string(temporary)] = temporary;
                emit_object(cast_108->space_name, cast_108->member_count);
                out.code.push_back({bytecode::OpCode::SLCL, 0, 0, temporary});
                std::uint32_t member_index{};
                for (auto *member : physical_members(*spaces.at(cast_108->space_name))) {
                    if (member->initializer) {
                        out.code.push_back({bytecode::OpCode::LLCL, 0, 0, temporary});
                        expr_for_target(*member->initializer, member->type);
                        out.code.push_back({bytecode::OpCode::store_member, 0, 0, member_index});
                        out.code.push_back({bytecode::OpCode::pop});
                    }
                    ++member_index;
                }
                out.code.push_back({bytecode::OpCode::LLCL, 0, 0, temporary});
                auto function_index = lookup_function(cast_108->resolved_symbol);
                auto *target = units.at(function_index);
                for (std::size_t n = 0; n < cast_108->arguments.size(); ++n)
                    expr_for_target(*cast_108->arguments[n], target->parameters[n].type);
                emit_call(function_index,
                          static_cast<std::uint32_t>(cast_108->arguments.size() + 1));
                out.code.push_back({bytecode::OpCode::pop});
                out.code.push_back({bytecode::OpCode::LLCL, 0, 0, temporary});
                return;
            }
            if (auto *cast_109 = dynamic_cast<MethodCallExpr *>(&e)) {
                if (cast_109->resolved_symbol == "$array.size") {
                    expr(*cast_109->receiver);
                    out.code.push_back({bytecode::OpCode::array_size});
                    return;
                }
                if (cast_109->resolved_symbol == "$list.extend") {
                    const auto destination = temporary_slot();
                    const auto source = temporary_slot();
                    const auto length = temporary_slot();
                    const auto index = temporary_slot();
                    auto save = [&](std::uint32_t slot) {
                        out.code.push_back({bytecode::OpCode::SLCL, 0, 0, slot});
                    };
                    auto load = [&](std::uint32_t slot) {
                        out.code.push_back({bytecode::OpCode::LLCL, 0, 0, slot});
                    };
                    auto integer = [&](std::int64_t value) {
                        out.constants.emplace_back(value);
                        out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                            static_cast<std::uint32_t>(out.constants.size() - 1)});
                    };
                    expr(*cast_109->receiver);
                    save(destination);
                    expr(*cast_109->arguments.front());
                    save(source);
                    load(source);
                    out.code.push_back({bytecode::OpCode::array_size});
                    save(length);
                    integer(0);
                    save(index);
                    const auto begin = static_cast<std::uint32_t>(out.code.size());
                    load(index);
                    load(length);
                    out.code.push_back({bytecode::OpCode::less});
                    const auto branch = out.code.size();
                    out.code.push_back({bytecode::OpCode::BR});
                    out.code[branch].a = static_cast<std::uint32_t>(out.code.size());
                    load(destination);
                    load(source);
                    load(index);
                    out.code.push_back({bytecode::OpCode::load_index});
                    out.code.push_back({bytecode::OpCode::list_new});
                    out.code.push_back({bytecode::OpCode::pop});
                    load(index);
                    integer(1);
                    out.code.push_back({bytecode::OpCode::ADD});
                    save(index);
                    out.code.push_back({bytecode::OpCode::jump, 0, 0, begin});
                    out.code[branch].b = static_cast<std::uint32_t>(out.code.size());
                    load(destination);
                    out.code.push_back({bytecode::OpCode::array_size});
                    return;
                }
                if (cast_109->resolved_symbol == "$list.new") {
                    expr(*cast_109->receiver);
                    expr_for_target(*cast_109->arguments.front(),
                                    cast_109->receiver->inferred.element_type());
                    out.code.push_back({bytecode::OpCode::list_new});
                    return;
                }
                if (cast_109->resolved_symbol == "$list.delete") {
                    expr(*cast_109->receiver);
                    expr(*cast_109->arguments.front());
                    out.code.push_back({bytecode::OpCode::list_delete});
                    return;
                }
                if (cast_109->resolved_symbol == "$handle.agree") {
                    out.constants.emplace_back(std::monostate{});
                    out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                        static_cast<std::uint32_t>(out.constants.size() - 1)});
                    return;
                }
                if (cast_109->resolved_symbol == "$handle.free" ||
                    cast_109->resolved_symbol == "$handle.point") {
                    expr(*cast_109->receiver);
                    out.constants.emplace_back(std::int64_t{0});
                    out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                        static_cast<std::uint32_t>(out.constants.size() - 1)});
                    if (cast_109->resolved_symbol == "$handle.point")
                        expr(*cast_109->arguments.front());
                    else {
                        out.constants.emplace_back(std::monostate{});
                        out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                            static_cast<std::uint32_t>(out.constants.size() - 1)});
                    }
                    out.code.push_back({bytecode::OpCode::store_index, 0, 0, 0,
                                        cast_109->resolved_symbol == "$handle.free"
                                            ? bytecode::handle_release
                                            : bytecode::handle_repoint});
                    return;
                }
                if (cast_109->resolved_symbol == "$fhandle.call") {
                    out.minor = 4;
                    expr(*cast_109->receiver);
                    const auto &signature = cast_109->receiver->inferred.signature;
                    std::string codes;
                    for (std::size_t n = 0; n < cast_109->arguments.size(); ++n) {
                        expr_for_target(*cast_109->arguments[n], signature[n + 1]);
                        codes += type_code(signature[n + 1]);
                    }
                    codes += type_code(signature.front());
                    out.code.push_back({bytecode::OpCode::call_indirect, 0, 0, intern_string(codes),
                                        static_cast<std::uint32_t>(cast_109->arguments.size()),
                                        static_cast<std::uint32_t>(signature.front())});
                    return;
                }
                if (cast_109->resolved_symbol == "$str.init" ||
                    cast_109->resolved_symbol == "$str.init_int") {
                    auto *local = dynamic_cast<NameExpr *>(cast_109->receiver.get());
                    auto *member = dynamic_cast<MemberExpr *>(cast_109->receiver.get());
                    auto *index = dynamic_cast<IndexExpr *>(cast_109->receiver.get());
                    auto *deref = dynamic_cast<DerefExpr *>(cast_109->receiver.get());
                    if (deref) {
                        expr(*deref->value);
                        out.constants.emplace_back(std::int64_t{0});
                        out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                            static_cast<std::uint32_t>(out.constants.size() - 1)});
                    } else if (member)
                        expr(*member->value);
                    else if (index) {
                        expr(*index->value);
                        expr(*index->index);
                    }
                    expr(*cast_109->arguments.front());
                    if (cast_109->resolved_symbol == "$str.init_int")
                        emit_call(lookup_function(function_symbol("$str_int_str", {Type::integer},
                                                                  Type::string)),
                                  1);
                    if (local)
                        out.code.push_back({bytecode::OpCode::SLCL, 0,
                                            bytecode::local_store_keep_flag,
                                            locals.at(local->name)});
                    else if (member)
                        out.code.push_back(
                            {bytecode::OpCode::store_member, 0, 0, member->member_index});
                    else
                        out.code.push_back({bytecode::OpCode::store_index, 0, 0, 0,
                                            deref ? bytecode::handle_access : 0});
                    out.code.push_back({bytecode::OpCode::pop});
                    out.constants.push_back(std::int64_t{0});
                    out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                        static_cast<std::uint32_t>(out.constants.size() - 1)});
                    return;
                }
                auto function_index = lookup_function(cast_109->resolved_symbol);
                auto *target = units.at(function_index);
                if (target->inline_function) {
                    inline_call(*target, cast_109->arguments,
                                cast_109->static_call ? nullptr : cast_109->receiver.get());
                    return;
                }
                if (!cast_109->static_call)
                    expr(*cast_109->receiver);
                for (std::size_t n = 0; n < cast_109->arguments.size(); ++n)
                    expr_for_target(
                        *cast_109->arguments[n],
                        target
                            ->parameters[n + (target->owner.empty() && !cast_109->static_call ? 1u
                                                                                              : 0u)]
                            .type);
                out.code.push_back({bytecode::OpCode::call, 0, 0, function_index,
                                    static_cast<std::uint32_t>(cast_109->arguments.size() +
                                                               (cast_109->static_call ? 0 : 1))});
                return;
            }
            if (auto *array = dynamic_cast<ArrayLiteralExpr *>(&e)) {
                for (auto &value : array->values) {
                    expr(*value);
                }
                out.code.push_back(typed_array(out, array->inferred.element_type(),
                                               static_cast<std::uint32_t>(array->values.size())));
                return;
            }
            if (auto *slice = dynamic_cast<SliceExpr *>(&e)) {
                using O = bytecode::OpCode;
                const auto source = temporary_slot();
                const auto lower = temporary_slot();
                const auto upper = temporary_slot();
                const auto result = temporary_slot();
                const auto cursor = temporary_slot();
                expr(*slice->value);
                out.code.push_back({O::SLCL, 0, 0, source});
                expr(*slice->lower);
                out.code.push_back({O::SLCL, 0, 0, lower});
                expr(*slice->upper);
                out.code.push_back({O::SLCL, 0, 0, upper});
                for (const auto bound : {lower, upper}) {
                    out.code.push_back({O::LLCL, 0, 0, source});
                    out.code.push_back({O::LLCL, 0, 0, bound});
                    out.code.push_back({O::load_index});
                    out.code.push_back({O::pop});
                }
                out.code.push_back({O::LLCL, 0, 0, lower});
                out.code.push_back({O::LLCL, 0, 0, upper});
                out.code.push_back({O::greater});
                const auto range = out.code.size();
                out.code.push_back({O::BR, 0, 0, static_cast<std::uint32_t>(range + 1)});
                out.code.push_back({O::LLCL, 0, 0, source});
                out.constants.emplace_back(std::int64_t{-1});
                out.code.push_back(
                    {O::constant, 0, 0, static_cast<std::uint32_t>(out.constants.size() - 1)});
                out.code.push_back({O::load_index});
                out.code.push_back({O::pop});
                out.code[range].b = static_cast<std::uint32_t>(out.code.size());
                out.code.push_back(typed_array(out, e.inferred.element_type(), 0));
                out.code.push_back({O::SLCL, 0, 0, result});
                out.code.push_back({O::LLCL, 0, 0, lower});
                out.code.push_back({O::SLCL, 0, 0, cursor});
                const auto loop = static_cast<std::uint32_t>(out.code.size());
                out.code.push_back({O::LLCL, 0, 0, cursor});
                out.code.push_back({O::LLCL, 0, 0, upper});
                out.code.push_back({O::less_equal});
                const auto branch = out.code.size();
                out.code.push_back({O::BR, 0, 0, static_cast<std::uint32_t>(branch + 1)});
                out.code.push_back({O::LLCL, 0, 0, result});
                out.code.push_back({O::LLCL, 0, 0, source});
                out.code.push_back({O::LLCL, 0, 0, cursor});
                out.code.push_back({O::load_index});
                out.code.push_back({O::list_new});
                out.code.push_back({O::pop});
                out.code.push_back({O::LLCL, 0, 0, cursor});
                out.constants.emplace_back(std::int64_t{1});
                out.code.push_back(
                    {O::constant, 0, 0, static_cast<std::uint32_t>(out.constants.size() - 1)});
                out.code.push_back({O::ADD});
                out.code.push_back({O::SLCL, 0, 0, cursor});
                out.code.push_back({O::jump, 0, 0, loop});
                out.code[branch].b = static_cast<std::uint32_t>(out.code.size());
                out.code.push_back({O::LLCL, 0, 0, result});
                return;
            }
            if (auto *cast_111 = dynamic_cast<IndexExpr *>(&e)) {
                expr(*cast_111->value);
                expr(*cast_111->index);
                if (cast_111->overloaded)
                    emit_call(lookup_function(cast_111->resolved_symbol), 2);
                else
                    out.code.push_back({bytecode::OpCode::load_index});
                return;
            }
            if (auto *cast_112 = dynamic_cast<SizeExpr *>(&e)) {
                expr(*cast_112->value);
                out.code.push_back({bytecode::OpCode::array_size});
                return;
            }
            if (auto *member = dynamic_cast<MemberExpr *>(&e); member && member->caught_message) {
                out.code.push_back({bytecode::OpCode::LLCL, 0, 0, caught_message_slot.value()});
                return;
            }
            if (auto *cast_113 = dynamic_cast<MemberExpr *>(&e)) {
                if (cast_113->container_type) {
                    expr(*cast_113->value);
                    out.code.push_back({bytecode::OpCode::container_type});
                } else if (cast_113->static_member)
                    out.code.push_back(
                        {bytecode::OpCode::load_static, 0, 0, cast_113->member_index});
                else {
                    expr(*cast_113->value);
                    out.code.push_back(
                        {bytecode::OpCode::load_member, 0, 0, cast_113->member_index});
                }
                return;
            }
            auto *cast_114 = dynamic_cast<BinaryExpr *>(&e);
            if (cast_114->none_test) {
                auto &value = dynamic_cast<NoneExpr *>(cast_114->left.get()) ? cast_114->right
                                                                             : cast_114->left;
                expr(*value);
                out.code.push_back({bytecode::OpCode::load_member, 0, 0, 0});
                out.constants.emplace_back(cast_114->op == "!=");
                out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                    static_cast<std::uint32_t>(out.constants.size() - 1)});
                out.code.push_back({bytecode::OpCode::equal});
                return;
            }
            if (cast_114->nullable_equality) {
                // Evaluate each operand once, before testing either presence bit.
                std::array<std::uint32_t, 2> slots{};
                std::array<ExprPtr *, 2> operands{&cast_114->left, &cast_114->right};
                std::vector<std::pair<ExprPtr *, ExprPtr>> saved;
                for (std::size_t index = 0; index < 2; ++index) {
                    auto *read = dynamic_cast<NullableReadExpr *>(operands[index]->get());
                    auto &value = read ? read->value : *operands[index];
                    const auto type = read ? value->inferred : Type::nullable(value->inferred);
                    expr_for_target(*value, type);
                    slots[index] = temporary_slot();
                    out.code.push_back({bytecode::OpCode::SLCL, 0, 0, slots[index]});
                    auto name = std::make_unique<NameExpr>();
                    name->name = "$update" + std::to_string(slots[index]);
                    name->inferred = type;
                    saved.emplace_back(&value, std::move(value));
                    if (read)
                        value = std::move(name);
                    else {
                        auto checked = std::make_unique<NullableReadExpr>();
                        checked->inferred = type.element_type();
                        checked->value = std::move(name);
                        value = std::move(checked);
                    }
                }
                auto presence = [&](std::size_t index) {
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, slots[index]});
                    out.code.push_back({bytecode::OpCode::load_member, 0, 0, 0});
                };
                presence(0);
                presence(1);
                out.code.push_back({bytecode::OpCode::equal});
                const auto same = out.code.size();
                out.code.push_back({bytecode::OpCode::BR});
                out.code[same].a = static_cast<std::uint32_t>(out.code.size());
                presence(0);
                const auto present = out.code.size();
                out.code.push_back({bytecode::OpCode::BR});
                out.code[present].a = static_cast<std::uint32_t>(out.code.size());
                cast_114->nullable_equality = false;
                expr(e);
                cast_114->nullable_equality = true;
                const auto end_value = out.code.size();
                out.code.push_back({bytecode::OpCode::jump});
                out.code[present].b = static_cast<std::uint32_t>(out.code.size());
                out.constants.emplace_back(cast_114->op == "==");
                out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                    static_cast<std::uint32_t>(out.constants.size() - 1)});
                const auto end_empty = out.code.size();
                out.code.push_back({bytecode::OpCode::jump});
                out.code[same].b = static_cast<std::uint32_t>(out.code.size());
                out.constants.emplace_back(cast_114->op == "!=");
                out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                    static_cast<std::uint32_t>(out.constants.size() - 1)});
                const auto end = static_cast<std::uint32_t>(out.code.size());
                out.code.push_back({bytecode::OpCode::nop});
                out.code[end_value].a = end;
                out.code[end_empty].a = end;
                for (auto &entry : saved)
                    *entry.first = std::move(entry.second);
                return;
            }
            if (cast_114->overloaded) {
                if (is_unary_expression(cast_114->op)) {
                    expr(*cast_114->left);
                    emit_call(lookup_function(cast_114->resolved_symbol), 1);
                    return;
                }
                if (cast_114->receiver_right &&
                    (cast_114->op == "and" || cast_114->op == "or" ||
                     detail::is_bitwise(cast_114->op) || is_shift(cast_114->op))) {
                    expr(*cast_114->left);
                    const auto left_slot = temporary_slot();
                    out.code.push_back({bytecode::OpCode::SLCL, 0, 0, left_slot});
                    expr(*cast_114->right);
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, left_slot});
                } else {
                    expr(cast_114->receiver_right ? *cast_114->right : *cast_114->left);
                    expr(cast_114->receiver_right ? *cast_114->left : *cast_114->right);
                }
                emit_call(lookup_function(cast_114->resolved_symbol), 2);
                return;
            }
            if (cast_114->op == "()") {
                expr(*cast_114->left);
                return;
            }
            if (cast_114->op == "u+" || cast_114->op == "u-") {
                expr(*cast_114->left);
                if (cast_114->op == "u-")
                    out.code.push_back({bytecode::OpCode::negate});
                return;
            }
            if (is_shift(cast_114->op)) {
                expr(*cast_114->left);
                expr(*cast_114->right);
                out.code.push_back(
                    {cast_114->op == "<<" ? bytecode::OpCode::SHL : bytecode::OpCode::SHR, 0,
                     shift_kind(cast_114->left->inferred)});
                return;
            }
            if (cast_114->op == "!") {
                expr(*cast_114->left);
                const auto flags = cast_114->left->inferred == Type::byte
                                       ? bytecode::bitnot_byte_flag
                                       : std::uint8_t{0};
                out.code.push_back({bytecode::OpCode::BITNOT, 0, flags});
                return;
            }
            if (cast_114->op == "not") {
                expr(*cast_114->left);
                out.constants.emplace_back(false);
                out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                    static_cast<std::uint32_t>(out.constants.size() - 1)});
                out.code.push_back({bytecode::OpCode::equal});
                return;
            }
            if (cast_114->op == "and") {
                expr(*cast_114->left);
                auto branch = out.code.size();
                out.code.push_back(
                    {bytecode::OpCode::BR, 0, 0, static_cast<std::uint32_t>(branch + 1)});
                expr(*cast_114->right);
                auto end_jump = out.code.size();
                out.code.push_back({bytecode::OpCode::jump});
                out.code[branch].b = static_cast<std::uint32_t>(out.code.size());
                out.constants.emplace_back(false);
                out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                    static_cast<std::uint32_t>(out.constants.size() - 1)});
                out.code.push_back({bytecode::OpCode::nop});
                out.code[end_jump].a = static_cast<std::uint32_t>(out.code.size() - 1);
                return;
            }
            if (cast_114->op == "or") {
                expr(*cast_114->left);
                auto branch = out.code.size();
                out.code.push_back(
                    {bytecode::OpCode::BR, 0, 0, static_cast<std::uint32_t>(branch + 1)});
                out.constants.emplace_back(true);
                out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                    static_cast<std::uint32_t>(out.constants.size() - 1)});
                auto end_jump = out.code.size();
                out.code.push_back({bytecode::OpCode::jump});
                out.code[branch].b = static_cast<std::uint32_t>(out.code.size());
                expr(*cast_114->right);
                out.code.push_back({bytecode::OpCode::nop});
                out.code[end_jump].a = static_cast<std::uint32_t>(out.code.size() - 1);
                return;
            }
            expr(*cast_114->left);
            expr(*cast_114->right);
            if (e.inferred.is_unsigned_numeric() ||
                (cast_114->left->inferred == Type::unsigned_integer &&
                 cast_114->right->inferred == Type::unsigned_integer)) {
                emit_unsigned_binary(*cast_114);
                return;
            }
            if (cast_114->op == "-") {
                out.code.push_back({bytecode::OpCode::subtract});
                return;
            }
            static const std::unordered_map<std::string, bytecode::OpCode> ops{
                {"+", bytecode::OpCode::ADD},           {"*", bytecode::OpCode::multiply},
                {"/", bytecode::OpCode::divide},        {"%", bytecode::OpCode::modulo},
                {"<<", bytecode::OpCode::SHL},          {">>", bytecode::OpCode::SHR},
                {"&", bytecode::OpCode::BITAND},        {"|", bytecode::OpCode::BITOR},
                {"^", bytecode::OpCode::BITXOR},        {"==", bytecode::OpCode::equal},
                {"!=", bytecode::OpCode::not_equal},    {"<", bytecode::OpCode::less},
                {">", bytecode::OpCode::greater},       {"<=", bytecode::OpCode::less_equal},
                {"=<", bytecode::OpCode::less_equal},   {">=", bytecode::OpCode::greater_equal},
                {"=>", bytecode::OpCode::greater_equal}};
            out.code.push_back({ops.at(cast_114->op)});
        };
        expr_for_target = [&](Expr &e, const Type &target) {
            if (target.is_nullable() && !e.inferred.is_nullable()) {
                const bool none = dynamic_cast<NoneExpr *>(&e) != nullptr;
                const auto payload = temporary_slot();
                if (!none) {
                    expr(e);
                    out.code.push_back({bytecode::OpCode::SLCL, 0, 0, payload});
                }
                const auto box = temporary_slot();
                out.code.push_back(
                    {bytecode::OpCode::new_object, 0, 0, intern_string(type_code(target)), 2});
                out.code.push_back({bytecode::OpCode::SLCL, 0, 0, box});
                out.code.push_back({bytecode::OpCode::LLCL, 0, 0, box});
                out.constants.emplace_back(!none);
                out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                    static_cast<std::uint32_t>(out.constants.size() - 1)});
                out.code.push_back({bytecode::OpCode::store_member, 0, 0, 0});
                out.code.push_back({bytecode::OpCode::pop});
                out.code.push_back({bytecode::OpCode::LLCL, 0, 0, box});
                if (!none)
                    out.code.push_back({bytecode::OpCode::LLCL, 0, 0, payload});
                else {
                    // A typed placeholder keeps native member inference independent of None.
                    auto base = target.element_type();
                    if (base.is_custom() || base.is_container())
                        out.code.push_back(
                            {bytecode::OpCode::new_object, 0, 0, intern_string(base.name), 0});
                    else if (base.is_fhandle())
                        out.code.push_back({bytecode::OpCode::function_ref, 0, 0, 0});
                    else if (base.is_array())
                        out.code.push_back(typed_array(out, base.element_type(), 0));
                    else {
                        if (base.kind == TypeKind::floating)
                            out.constants.emplace_back(0.0);
                        else if (base == Type::boolean)
                            out.constants.emplace_back(false);
                        else if (base == Type::string)
                            out.constants.emplace_back(std::string{});
                        else
                            out.constants.emplace_back(std::int64_t{0});
                        out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                            static_cast<std::uint32_t>(out.constants.size() - 1)});
                    }
                }
                out.code.push_back({bytecode::OpCode::store_member, 0, 0, 1});
                out.code.push_back({bytecode::OpCode::pop});
                out.code.push_back({bytecode::OpCode::LLCL, 0, 0, box});
                return;
            }
            expr(e);
            if (target.is_container() && !e.inferred.is_container())
                out.code.push_back(
                    {bytecode::OpCode::make_container, 0, 0, intern_string(e.inferred.display())});
        };
        std::function<void(Expr &, std::uint32_t, const Type &)> expr_to_local =
            [&](Expr &e, std::uint32_t target, const Type &target_type) {
                if ((target_type.is_nullable() && !e.inferred.is_nullable()) ||
                    (target_type.is_container() && !e.inferred.is_container())) {
                    expr_for_target(e, target_type);
                    out.code.push_back({bytecode::OpCode::SLCL, 0, 0, target});
                    return;
                }
                if (target < 16 && !e.inferred.is_unsigned_numeric()) {
                    if (auto *null_value = dynamic_cast<NullExpr *>(&e);
                        null_value && !null_value->builtin_default) {
                        auto key = null_value->resolved_origin.empty()
                                       ? null_value->resolved_symbol
                                       : function_key(null_value->resolved_symbol,
                                                      null_value->resolved_origin);
                        if (units.at(lookup_function(key))->inline_function) {
                            expr(e);
                            out.code.push_back({bytecode::OpCode::SLCL, 0, 0, target});
                        } else {
                            out.code.push_back(
                                {bytecode::OpCode::LCALL, 0, 0, lookup_function(key), 0, target});
                        }
                        return;
                    }
                    if (auto *cast_116 = dynamic_cast<CallExpr *>(&e);
                        cast_116 && !cast_116->constructs_space) {
                        auto symbol = cast_116->resolved_symbol.empty() ? cast_116->name
                                                                        : cast_116->resolved_symbol;
                        auto key = cast_116->resolved_origin.empty()
                                       ? symbol
                                       : function_key(symbol, cast_116->resolved_origin);
                        auto function_index = lookup_function(key);
                        auto *callee = units.at(function_index);
                        if (!callee->inline_function &&
                            std::none_of(callee->parameters.begin(), callee->parameters.end(),
                                         [](const Parameter &p) {
                                             return p.type.is_container() || p.type.is_nullable();
                                         })) {
                            for (auto &argument : cast_116->arguments)
                                expr(*argument);
                            out.code.push_back(
                                {bytecode::OpCode::LCALL, 0, 0, function_index,
                                 static_cast<std::uint32_t>(cast_116->arguments.size()), target});
                            return;
                        }
                    }
                    if (auto *cast_117 = dynamic_cast<MethodCallExpr *>(&e);
                        cast_117 && !cast_117->resolved_symbol.starts_with("$")) {
                        auto function_index = lookup_function(cast_117->resolved_symbol);
                        auto *callee = units.at(function_index);
                        if (!callee->inline_function &&
                            std::none_of(callee->parameters.begin(), callee->parameters.end(),
                                         [](const Parameter &p) {
                                             return p.type.is_container() || p.type.is_nullable();
                                         })) {
                            if (!cast_117->static_call)
                                expr(*cast_117->receiver);
                            for (auto &argument : cast_117->arguments)
                                expr(*argument);
                            out.code.push_back(
                                {bytecode::OpCode::LCALL, 0, 0, function_index,
                                 static_cast<std::uint32_t>(cast_117->arguments.size() +
                                                            (cast_117->static_call ? 0 : 1)),
                                 target});
                            return;
                        }
                    }
                    if (auto *x = dynamic_cast<BinaryExpr *>(&e)) {
                        if (x->overloaded) {
                            if (units.at(lookup_function(x->resolved_symbol))->inline_function ||
                                is_unary_expression(x->op) || x->op == "and" || x->op == "or" ||
                                detail::is_bitwise(x->op) || is_shift(x->op)) {
                                expr(e);
                                out.code.push_back({bytecode::OpCode::SLCL, 0, 0, target});
                                return;
                            }
                            expr(x->receiver_right ? *x->right : *x->left);
                            expr(x->receiver_right ? *x->left : *x->right);
                            out.code.push_back({bytecode::OpCode::LCALL, 0, 0,
                                                lookup_function(x->resolved_symbol), 2, target});
                            return;
                        }
                        if (x->left->inferred.is_unsigned_numeric() ||
                            x->right->inferred.is_unsigned_numeric()) {
                            expr(e);
                            out.code.push_back({bytecode::OpCode::SLCL, 0, 0, target});
                            return;
                        }
                        auto *left = dynamic_cast<NameExpr *>(x->left.get());
                        auto *right = dynamic_cast<NameExpr *>(x->right.get());
                        if (x->op == "u-" && left && !left->global && locals.at(left->name) < 16) {
                            out.code.push_back(
                                {bytecode::OpCode::LNEG, 0, 0, locals.at(left->name), 0, target});
                            return;
                        }
                        if (x->op == "!" && left && !left->global && locals.at(left->name) < 16) {
                            const auto flags = x->left->inferred == Type::byte
                                                   ? bytecode::bitnot_byte_flag
                                                   : std::uint8_t{0};
                            out.code.push_back({bytecode::OpCode::LBITNOT, 0, flags,
                                                locals.at(left->name), 0, target});
                            return;
                        }
                        if (left && right && !left->global && !right->global &&
                            locals.at(left->name) < 16 && locals.at(right->name) < 16) {
                            static const std::unordered_map<std::string, bytecode::OpCode> ops{
                                {"+", bytecode::OpCode::LADD},   {"-", bytecode::OpCode::LSUB},
                                {"*", bytecode::OpCode::LMUL},   {"/", bytecode::OpCode::LDIV},
                                {"%", bytecode::OpCode::LMOD},   {"<<", bytecode::OpCode::LSHL},
                                {">>", bytecode::OpCode::LSHR},  {"&", bytecode::OpCode::LBITAND},
                                {"|", bytecode::OpCode::LBITOR}, {"^", bytecode::OpCode::LBITXOR},
                                {"==", bytecode::OpCode::LEQ},   {"!=", bytecode::OpCode::LNE},
                                {"<", bytecode::OpCode::LLT},    {"<=", bytecode::OpCode::LLE},
                                {"=<", bytecode::OpCode::LLE},   {">", bytecode::OpCode::LGT},
                                {">=", bytecode::OpCode::LGE},   {"=>", bytecode::OpCode::LGE},
                                {"and", bytecode::OpCode::LAND}, {"or", bytecode::OpCode::LOR}};
                            if (auto found = ops.find(x->op); found != ops.end()) {
                                out.code.push_back({found->second, 0,
                                                    is_shift(x->op) ? shift_kind(x->left->inferred)
                                                                    : std::uint8_t{0},
                                                    locals.at(left->name), locals.at(right->name),
                                                    target});
                                return;
                            }
                        }
                        if (x->op == "-") {
                            auto *zero = dynamic_cast<LiteralExpr *>(x->left.get());
                            if (zero && std::holds_alternative<std::int64_t>(zero->value) &&
                                std::get<std::int64_t>(zero->value) == 0 && right &&
                                !right->global && locals.at(right->name) < 16) {
                                out.code.push_back({bytecode::OpCode::LNEG, 0, 0,
                                                    locals.at(right->name), 0, target});
                                return;
                            }
                        }
                    }
                }
                expr(e);
                out.code.push_back({bytecode::OpCode::SLCL, 0, 0, target});
            };

        struct Control {
            std::vector<std::size_t> breaks;
            std::optional<std::uint32_t> continue_target;
        };

        std::vector<Control> controls;
        auto patch_breaks = [&](Control &control, std::uint32_t target) {
            for (auto position : control.breaks)
                out.code[position].a = target;
        };
        const auto terminates = [](bytecode::OpCode opcode) {
            return opcode == bytecode::OpCode::RET || opcode == bytecode::OpCode::throw_value ||
                   opcode == bytecode::OpCode::jump;
        };
        stmts = [&](std::vector<StmtPtr> &body) {
            for (auto &s : body) {
                struct DebugScope {
                    bytecode::Program &program;
                    const FunctionAst &function;
                    const Statement &statement;
                    std::uint32_t begin;
                    std::size_t &depth;
                    bool enabled;
                    DebugScope(bytecode::Program &p, const FunctionAst &fn, const Statement &st,
                               std::uint32_t pc, std::size_t &d)
                        : program(p), function(fn), statement(st), begin(pc), depth(d),
                          enabled(d > 0 ||
                                  std::any_of(fn.annotations.begin(), fn.annotations.end(),
                                              [](const Annotation &a) {
                                                  return a.name == "debug";
                                              }) ||
                                  std::any_of(st.annotations.begin(), st.annotations.end(),
                                              [](const Annotation &a) {
                                                  return a.name == "debug";
                                              })) {
                        if (enabled)
                            ++depth;
                    }
                    ~DebugScope() {
                        if (enabled)
                            --depth;
                        std::string tags;
                        for (const auto &a : statement.annotations) {
                            tags += "@" + a.name +
                                    (a.argument.empty() ? "" : "(" + a.argument + ")") + " ";
                            program.strings.push_back("@axiom.block|" +
                                                      ast_function_symbol(function) + "|" + a.name +
                                                      "|" + std::to_string(statement.line));
                        }
                        if (enabled)
                            program.debug_records.push_back(
                                {function.source_path, ast_function_symbol(function), tags,
                                 statement.line, statement.column, begin,
                                 static_cast<std::uint32_t>(program.code.size())});
                    }
                } debug_scope{out, inline_stack.empty() ? f : *inline_stack.back(), *s,
                              static_cast<std::uint32_t>(out.code.size()), debug_depth};
                if (auto *variable = dynamic_cast<VariableStmt *>(s.get())) {
                    if (variable->managed)
                        out.flags |= bytecode::managed_heap_flag;
                    const auto found = locals.find(variable->name);
                    const auto slot = found == locals.end()
                                          ? static_cast<std::uint32_t>(locals.size())
                                          : found->second;
                    locals[variable->name] = slot;
                    if (inline_stack.empty())
                        describe_local(variable->name, variable->type.display(), variable->line, slot);
                    if (variable->initializer) {
                        expr_to_local(*variable->initializer, slot, variable->type);
                    } else if (variable->type.is_list()) {
                        out.code.push_back(typed_array(out, variable->type.element_type(), 0));
                        out.code.push_back({bytecode::OpCode::SLCL, 0, 0, slot});
                    } else if (variable->type.kind == TypeKind::array && variable->type.length) {
                        out.constants.emplace_back(std::monostate{});
                        const auto empty = static_cast<std::uint32_t>(out.constants.size() - 1);
                        for (std::uint32_t index = 0; index < *variable->type.length; ++index) {
                            out.code.push_back({bytecode::OpCode::constant, 0, 0, empty});
                        }
                        out.code.push_back(typed_array(out, variable->type.element_type(),
                                                       *variable->type.length));
                        out.code.push_back({bytecode::OpCode::SLCL, 0, 0, slot});
                    }
                } else if (auto *assembly = dynamic_cast<AsmStmt *>(s.get())) {
                    std::map<std::string, bytecode::AssemblyLocal> bindings;
                    // Semantic checking has already rejected const writes and non-scalar access.
                    // Obtain final slots here: inline expansion and temporaries can change them.
                    for (const auto &name : assembly->referenced_locals) {
                        const auto slot = locals.at(name);
                        bindings.emplace(name, bytecode::AssemblyLocal{slot, false, true, true});
                    }
                    // Preserve each binding's declared int/bool type from semantic analysis.
                    for (auto &[name, binding] : bindings)
                        binding.boolean = std::find(assembly->boolean_locals.begin(),
                                                    assembly->boolean_locals.end(),
                                                    name) != assembly->boolean_locals.end();
                    bytecode::AssemblyBlock block;
                    try {
                        block = bytecode::assemble_block(assembly->source, bindings);
                    } catch (const bytecode::FormatError &error) {
                        throw SourceError(error.what(), s->line, s->column);
                    }
                    const auto offset = static_cast<std::uint32_t>(out.code.size());
                    const auto constant_offset = static_cast<std::uint32_t>(out.constants.size());
                    out.constants.insert(out.constants.end(), block.constants.begin(),
                                         block.constants.end());
                    for (auto instruction : block.code) {
                        if (instruction.opcode == bytecode::OpCode::constant)
                            instruction.a += constant_offset;
                        else if (instruction.opcode == bytecode::OpCode::jump)
                            instruction.a += offset;
                        else if (instruction.opcode == bytecode::OpCode::BR) {
                            instruction.a += offset;
                            instruction.b += offset;
                        } else if (instruction.opcode == bytecode::OpCode::LIFJUMP) {
                            instruction.b += offset;
                            instruction.c += offset;
                        }
                        out.code.push_back(instruction);
                    }
                } else if (auto *cast_119 = dynamic_cast<FreeStmt *>(s.get()))
                    out.code.push_back(
                        {bytecode::OpCode::free_local, 0, 0, locals.at(cast_119->name)});
                else if (auto *x = dynamic_cast<AssignStmt *>(s.get())) {
                    if (auto *name = dynamic_cast<NameExpr *>(x->target.get()))
                        expr_to_local(*x->value, locals.at(name->name), name->inferred);
                    else if (auto *deref = dynamic_cast<DerefExpr *>(x->target.get())) {
                        expr(*deref->value);
                        out.constants.emplace_back(std::int64_t{0});
                        out.code.push_back({bytecode::OpCode::constant, 0, 0,
                                            static_cast<std::uint32_t>(out.constants.size() - 1)});
                        expr(*x->value);
                        out.code.push_back(
                            {bytecode::OpCode::store_index, 0, 0, 0, bytecode::handle_access});
                        out.code.push_back({bytecode::OpCode::pop});
                    } else if (auto *member = dynamic_cast<MemberExpr *>(x->target.get())) {
                        if (member->static_member) {
                            expr_for_target(*x->value, member->inferred);
                            out.code.push_back(
                                {bytecode::OpCode::store_static, 0, 0, member->member_index});
                        } else {
                            expr(*member->value);
                            expr_for_target(*x->value, member->inferred);
                            out.code.push_back(
                                {bytecode::OpCode::store_member, 0, 0, member->member_index});
                        }
                        out.code.push_back({bytecode::OpCode::pop});
                    } else if (auto *index = dynamic_cast<IndexExpr *>(x->target.get())) {
                        expr(*index->value);
                        expr(*index->index);
                        expr_for_target(*x->value, index->inferred);
                        out.code.push_back({bytecode::OpCode::store_index});
                        out.code.push_back({bytecode::OpCode::pop});
                    }
                } else if (auto *cast_120 = dynamic_cast<ReturnStmt *>(s.get())) {
                    if (!inline_returns.empty()) {
                        const auto result = inline_returns.back().result;
                        const auto slot = inline_returns.back().slot;
                        if (cast_120->value)
                            expr_for_target(*cast_120->value, result);
                        else {
                            out.constants.emplace_back(std::monostate{});
                            out.code.push_back(
                                {bytecode::OpCode::constant, 0, 0,
                                 static_cast<std::uint32_t>(out.constants.size() - 1)});
                        }
                        if (result != Type::void_type)
                            out.code.push_back({bytecode::OpCode::SLCL, 0, 0, slot});
                        else
                            out.code.push_back({bytecode::OpCode::pop});
                        for (std::size_t index = 0; index < active_tries; ++index)
                            out.code.push_back({bytecode::OpCode::try_end});
                        inline_returns.back().exits.push_back(out.code.size());
                        out.code.push_back({bytecode::OpCode::jump});
                    } else if (cast_120->value) {
                        expr_for_target(*cast_120->value, f.result);
                        out.code.push_back({bytecode::OpCode::RET, 0, 0, 1});
                    } else
                        out.code.push_back({bytecode::OpCode::RET});
                } else if (auto *cast_121 = dynamic_cast<ThrowStmt *>(s.get())) {
                    expr(*cast_121->value);
                    out.code.push_back({bytecode::OpCode::throw_value});
                } else if (auto *attempt = dynamic_cast<TryStmt *>(s.get())) {
                    std::vector<std::size_t> handlers, exits;
                    for (const auto &clause : attempt->catches) {
                        const auto slot = static_cast<std::uint32_t>(locals.size());
                        locals["$catch" + std::to_string(slot)] = slot;
                        const auto filter =
                            clause.error_type ? intern_string(clause.error_type->name) : UINT32_MAX;
                        const auto flags = static_cast<std::uint8_t>(
                            bytecode::typed_catch_flag |
                            (handlers.empty() ? bytecode::catch_group_first_flag : 0));
                        handlers.push_back(out.code.size());
                        out.code.push_back(
                            {bytecode::OpCode::try_begin, 0, flags, 0, filter, slot});
                    }
                    ++active_tries;
                    stmts(attempt->body);
                    --active_tries;
                    out.code.push_back({bytecode::OpCode::try_end});
                    exits.push_back(out.code.size());
                    out.code.push_back({bytecode::OpCode::jump});
                    const auto outer_message_slot = caught_message_slot;
                    for (std::size_t index = 0; index < attempt->catches.size(); ++index) {
                        out.code[handlers[index]].a = static_cast<std::uint32_t>(out.code.size());
                        caught_message_slot = out.code[handlers[index]].c;
                        stmts(attempt->catches[index].body);
                        exits.push_back(out.code.size());
                        out.code.push_back({bytecode::OpCode::jump});
                    }
                    caught_message_slot = outer_message_slot;
                    const auto end = static_cast<std::uint32_t>(out.code.size());
                    out.code.push_back({bytecode::OpCode::nop});
                    for (const auto position : exits) {
                        out.code[position].a = end;
                    }
                } else if (auto *cast_123 = dynamic_cast<ExprStmt *>(s.get())) {
                    expr(*cast_123->value);
                    out.code.push_back({bytecode::OpCode::pop});
                } else if (auto *conditional = dynamic_cast<IfStmt *>(s.get());
                           conditional && std::any_of(s->annotations.begin(), s->annotations.end(),
                                                      [](const Annotation &a) {
                                                          return a.name == "unlike";
                                                      })) {
                    expr(*conditional->condition);
                    auto branch = out.code.size();
                    out.code.push_back(
                        {bytecode::OpCode::BR, 0, 0, 0, static_cast<std::uint32_t>(branch + 1)});
                    stmts(conditional->else_body);
                    std::optional<std::size_t> exit;
                    if (out.code.empty() || !terminates(out.code.back().opcode)) {
                        exit = out.code.size();
                        out.code.push_back({bytecode::OpCode::jump});
                    }
                    out.code[branch].a = static_cast<std::uint32_t>(out.code.size());
                    stmts(conditional->then_body);
                    out.code.push_back({bytecode::OpCode::nop});
                    if (exit)
                        out.code[*exit].a = static_cast<std::uint32_t>(out.code.size() - 1);
                } else if (auto *cast_124 = dynamic_cast<IfStmt *>(s.get())) {
                    auto *condition = dynamic_cast<NameExpr *>(cast_124->condition.get());
                    auto branch = out.code.size();
                    if (condition && !condition->global && locals.at(condition->name) < 16)
                        out.code.push_back({bytecode::OpCode::LIFJUMP, 0, 0,
                                            locals.at(condition->name),
                                            static_cast<std::uint32_t>(branch + 1)});
                    else {
                        expr(*cast_124->condition);
                        branch = out.code.size();
                        out.code.push_back(
                            {bytecode::OpCode::BR, 0, 0, static_cast<std::uint32_t>(branch + 1)});
                    }
                    stmts(cast_124->then_body);
                    std::optional<std::size_t> je;
                    if (out.code.empty() || !terminates(out.code.back().opcode)) {
                        je = out.code.size();
                        out.code.push_back({bytecode::OpCode::jump});
                    }
                    if (out.code[branch].opcode == bytecode::OpCode::LIFJUMP)
                        out.code[branch].c = static_cast<std::uint32_t>(out.code.size());
                    else
                        out.code[branch].b = static_cast<std::uint32_t>(out.code.size());
                    stmts(cast_124->else_body);
                    out.code.push_back({bytecode::OpCode::nop});
                    if (je)
                        out.code[*je].a = static_cast<std::uint32_t>(out.code.size() - 1);
                } else if (auto *cast_125 = dynamic_cast<WhileStmt *>(s.get())) {
                    auto begin = static_cast<std::uint32_t>(out.code.size());
                    auto *condition = dynamic_cast<NameExpr *>(cast_125->condition.get());
                    auto branch = out.code.size();
                    if (condition && !condition->global && locals.at(condition->name) < 16)
                        out.code.push_back({bytecode::OpCode::LIFJUMP, 0, 0,
                                            locals.at(condition->name),
                                            static_cast<std::uint32_t>(branch + 1)});
                    else {
                        expr(*cast_125->condition);
                        branch = out.code.size();
                        out.code.push_back(
                            {bytecode::OpCode::BR, 0, 0, static_cast<std::uint32_t>(branch + 1)});
                    }
                    controls.push_back({{}, begin});
                    stmts(cast_125->body);
                    if (out.code.empty() || !terminates(out.code.back().opcode))
                        out.code.push_back({bytecode::OpCode::jump, 0, 0, begin});
                    out.code.push_back({bytecode::OpCode::nop});
                    auto target = static_cast<std::uint32_t>(out.code.size() - 1);
                    if (out.code[branch].opcode == bytecode::OpCode::LIFJUMP)
                        out.code[branch].c = target;
                    else
                        out.code[branch].b = target;
                    patch_breaks(controls.back(), target);
                    controls.pop_back();
                } else if (auto *cast_126 = dynamic_cast<LoopStmt *>(s.get())) {
                    auto begin = static_cast<std::uint32_t>(out.code.size());
                    controls.push_back({{}, begin});
                    stmts(cast_126->body);
                    if (out.code.empty() || !terminates(out.code.back().opcode))
                        out.code.push_back({bytecode::OpCode::jump, 0, 0, begin});
                    out.code.push_back({bytecode::OpCode::nop});
                    auto target = static_cast<std::uint32_t>(out.code.size() - 1);
                    patch_breaks(controls.back(), target);
                    controls.pop_back();
                } else if (dynamic_cast<BreakStmt *>(s.get())) {
                    auto position = out.code.size();
                    out.code.push_back({bytecode::OpCode::jump});
                    controls.back().breaks.push_back(position);
                } else if (dynamic_cast<ContinueStmt *>(s.get())) {
                    auto it =
                        std::find_if(controls.rbegin(), controls.rend(), [](const Control &c) {
                            return c.continue_target.has_value();
                        });
                    out.code.push_back({bytecode::OpCode::jump, 0, 0, it->continue_target.value()});
                } else if (auto *cast_127 = dynamic_cast<SwitchStmt *>(s.get())) {
                    auto slot = static_cast<std::uint32_t>(locals.size());
                    locals["$switch" + std::to_string(slot)] = slot;
                    expr(*cast_127->value);
                    out.code.push_back({bytecode::OpCode::SLCL, 0, 0, slot});
                    controls.push_back({{}, std::nullopt});
                    std::vector<std::size_t> end_jumps;
                    for (auto &item : cast_127->cases) {
                        out.code.push_back({bytecode::OpCode::LLCL, 0, 0, slot});
                        expr(*item.value);
                        if (!cast_127->equality_symbol.empty())
                            emit_call(lookup_function(cast_127->equality_symbol), 2);
                        else
                            out.code.push_back({bytecode::OpCode::equal});
                        auto branch = out.code.size();
                        out.code.push_back(
                            {bytecode::OpCode::BR, 0, 0, static_cast<std::uint32_t>(branch + 1)});
                        stmts(item.body);
                        if (out.code.empty() || !terminates(out.code.back().opcode)) {
                            end_jumps.push_back(out.code.size());
                            out.code.push_back({bytecode::OpCode::jump});
                        }
                        out.code[branch].b = static_cast<std::uint32_t>(out.code.size());
                    }
                    stmts(cast_127->default_body);
                    out.code.push_back({bytecode::OpCode::nop});
                    auto target = static_cast<std::uint32_t>(out.code.size() - 1);
                    for (auto position : end_jumps)
                        out.code[position].a = target;
                    patch_breaks(controls.back(), target);
                    controls.pop_back();
                }
            }
        };
        for (auto &global : module.globals) {
            expr_for_target(*global.initializer, global.type);
            out.code.push_back({bytecode::OpCode::store_static, 0, 0, global.slot});
            out.code.push_back({bytecode::OpCode::pop});
        }
        if (f.name == "main" && f.owner.empty())
            for (auto &space : module.spaces)
                for (auto &member : space.members)
                    if (member.visibility == Visibility::static_access && member.initializer) {
                        expr_for_target(*member.initializer, member.type);
                        out.code.push_back({bytecode::OpCode::store_static, 0, 0,
                                            static_slots.at(space.name + "." + member.name)});
                        out.code.push_back({bytecode::OpCode::pop});
                    }
        stmts(f.body);
        if (f.result == Type::void_type &&
            (out.code.size() == start || out.code.back().opcode != bytecode::OpCode::RET))
            out.code.push_back({bytecode::OpCode::RET});
        auto symbol = ast_function_symbol(f);
        out.strings.push_back(f.name);
        out.strings.push_back(symbol);
        auto has_self = receives_self;
        out.functions.push_back(
            {f.name, std::move(symbol), static_cast<std::uint32_t>(f.result),
             static_cast<std::uint32_t>(f.parameters.size() + (has_self ? 1 : 0)),
             static_cast<std::uint32_t>(locals.size()), 64, start,
             static_cast<std::uint32_t>(out.code.size() - start), has_self ? 1u : 0u});
    }
    for (const auto &instruction : out.code) {
        if (instruction.opcode == bytecode::OpCode::push_local ||
            instruction.opcode == bytecode::OpCode::pop_local) {
            out.minor = std::max<std::uint16_t>(out.minor, 8);
        }
        if (instruction.opcode >= bytecode::OpCode::SHL &&
            instruction.opcode <= bytecode::OpCode::LSHR) {
            out.minor = std::max<std::uint16_t>(out.minor, 7);
        }
        if (instruction.opcode == bytecode::OpCode::BITNOT ||
            instruction.opcode == bytecode::OpCode::LBITNOT) {
            out.minor = std::max<std::uint16_t>(out.minor, 6);
        }
        if (instruction.opcode >= bytecode::OpCode::BITAND &&
            instruction.opcode <= bytecode::OpCode::LBITXOR) {
            out.minor = std::max<std::uint16_t>(out.minor, 5);
        }
    }
    if (std::any_of(out.strings.begin(), out.strings.end(), [](const auto &name) {
            return name.starts_with("__axiom_nullable_");
        }))
        out.minor = 9;
    if (out.flags & bytecode::managed_heap_flag)
        out.minor = 10;
    if (std::any_of(out.code.begin(), out.code.end(),
                    [](const auto &instruction) {
                        return instruction.opcode == bytecode::OpCode::checked_unsigned ||
                               instruction.opcode == bytecode::OpCode::subtract;
                    }) ||
        std::any_of(out.constants.begin(), out.constants.end(),
                    [](const auto &constant) {
                        if (const auto *integer = std::get_if<std::int64_t>(&constant))
                            return *integer < -4294967296LL || *integer > 4294967296LL;
                        return std::holds_alternative<std::uint64_t>(constant);
                    }) ||
        std::any_of(out.functions.begin(), out.functions.end(), [](const auto &function) {
            return function.symbol.find("__axiom_unsigned_") != std::string::npos;
        }))
        out.minor = 13;
    const bool debug_requested =
        !out.debug_records.empty() ||
        std::any_of(units.begin(), units.end(), [](const FunctionAst *fn) {
            return std::any_of(fn->annotations.begin(), fn->annotations.end(),
                               [](const Annotation &a) {
                                   return a.name == "debug";
                               });
        });
    for (const auto *unit : units) {
        if (unit->annotations.empty())
            continue;
        std::string tags;
        for (const auto &a : unit->annotations) {
            tags += "@" + a.name + (a.argument.empty() ? "" : "(" + a.argument + ")") + " ";
            out.strings.push_back("@axiom.hint|" + ast_function_symbol(*unit) + "|" + a.name);
        }
        for (const auto &function : out.functions)
            if (debug_requested && function.symbol == ast_function_symbol(*unit))
                out.debug_records.push_back({unit->source_path, function.symbol, tags, unit->line,
                                             unit->column, function.code_offset,
                                             function.code_offset + function.code_count});
    }
    /*
     * Retain declaration metadata for the debugger even when the emitted
     * program has fewer callable implementations.
     */
    auto retain_debug_declaration = [&](const FunctionAst &function) {
        if (!std::any_of(function.annotations.begin(), function.annotations.end(),
                         [](const Annotation &a) {
                             return a.name == "debug";
                         }))
            return;
        auto symbol = function.generic_template
                          ? function.owner + "::" + function.name + "<template>"
                          : ast_function_symbol(function);
        if (std::any_of(out.debug_records.begin(), out.debug_records.end(), [&](const auto &r) {
                return r.symbol == symbol;
            }))
            return;
        std::string tags;
        for (const auto &a : function.annotations)
            tags += "@" + a.name + (a.argument.empty() ? "" : "(" + a.argument + ")") + " ";
        out.debug_records.push_back(
            {function.source_path, symbol, tags, function.line, function.column, 0, 0});
    };
    for (const auto &function : module.functions)
        retain_debug_declaration(function);
    for (const auto &space : module.spaces)
        for (const auto &method : space.methods)
            retain_debug_declaration(method);
    // Debug ranges refer to the final instruction stream; do not invalidate them by peephole rewrites.
    if (out.debug_records.empty())
        (void)bytecode::optimize(out);
    for (auto &[index, record] : local_debug) {
        const auto &function = out.functions.at(index);
        record.begin = function.code_offset;
        record.end = function.code_offset + function.code_count;
        out.debug_records.push_back(std::move(record));
    }
    for (auto &space : module.spaces) {
        if (space.source_path.empty())
            continue;
        auto record_type = [&](std::string text, std::uint32_t slot = 0) {
            out.debug_records.push_back({space.source_path, space.name, std::move(text),
                                         space.line, slot, 0, 0});
        };
        record_type("@type " + space.base_name);
        std::uint32_t slot = 0;
        for (const auto *member : physical_members(space)) {
            std::ostringstream field;
            field << "@field " << std::quoted(member->name) << ' '
                  << std::quoted(member->type.display());
            record_type(field.str(), slot++);
        }
        for (const auto &method : space.methods) {
            std::string signature = "@method " + method.name + "(";
            for (std::size_t n = 0; n < method.parameters.size(); ++n) {
                if (n)
                    signature += ", ";
                signature += method.parameters[n].type.display();
            }
            record_type(signature + ") -> " + method.result.display());
        }
    }
    return out;
}

} // namespace axiom
