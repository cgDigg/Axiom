/*
 * Module: Evaluates source-level constants and const functions within the
 * compiler, maintaining isolated evaluation environments.
 */

#pragma once
#include "language_internal.hpp"
// Private compile-time engine shares the language's
// checked arithmetic and symbol resolution, without executing native resources.
namespace axiom::language_detail {
/*
 * Tracks compile-time evaluation state and enforces the expression/function
 * restrictions of const evaluation.
 */
class CompileTimeEngine {
public:
    using Environment = std::unordered_map<std::string, Value>;

    explicit CompileTimeEngine(ModuleAst& module) : module_(module) {}
    void additional_functions(std::vector<FunctionAst>& functions) { additional_ = &functions; }
    static bytecode::Constant constant(const Value& value) { return scalar(value); }

    /*
     * Evaluate an expression against the supplied environment, yielding a
     * compiler-owned runtime-style value.
     */
    Value evaluate(Expr& expression, Environment& environment) {
        steps_ = 0;
        depth_ = 0;
        return eval(expression, environment, nullptr, false);
    }

    ExprPtr literal(const Value& value, const Type& type, const Expr& location) {
        ExprPtr result;
        if (const auto* array = std::get_if<std::shared_ptr<ArrayValue>>(&value)) {
            auto items = std::make_unique<ArrayLiteralExpr>();
            items->list_literal = type.is_list();
            for (const auto& item : (*array)->elements) {
                items->values.push_back(literal(item, type.element_type(), location));
            }
            result = std::move(items);
        } else {
            auto item = std::make_unique<LiteralExpr>();
            item->value = scalar(value);
            result = std::move(item);
        }
        result->inferred = type;
        result->line = location.line;
        result->column = location.column;
        return result;
    }

    static void children(Expr& expression, const std::function<void(ExprPtr&)>& visit) {
        if (auto* read = dynamic_cast<NullableReadExpr*>(&expression)) {
            visit(read->value);
        } else if (auto* binary_expr = dynamic_cast<BinaryExpr*>(&expression)) {
            visit(binary_expr->left);
            visit(binary_expr->right);
        } else if (auto* update_expr = dynamic_cast<UpdateExpr*>(&expression)) {
            visit(update_expr->target);
            visit(update_expr->calculation->right);
        } else if (auto* call_expr = dynamic_cast<CallExpr*>(&expression)) {
            for (auto& argument : call_expr->arguments) visit(argument);
        } else if (auto* method_call_expr = dynamic_cast<MethodCallExpr*>(&expression)) {
            if (!method_call_expr->static_call) visit(method_call_expr->receiver);
            for (auto& argument : method_call_expr->arguments) visit(argument);
        } else if (auto* init_list_expr = dynamic_cast<InitListExpr*>(&expression)) {
            for (auto& argument : init_list_expr->arguments) visit(argument);
        } else if (auto* array_literal_expr = dynamic_cast<ArrayLiteralExpr*>(&expression)) {
            for (auto& value : array_literal_expr->values) visit(value);
        } else if (auto* member_expr = dynamic_cast<MemberExpr*>(&expression)) {
            visit(member_expr->value);
        } else if (auto* index_expr = dynamic_cast<IndexExpr*>(&expression)) {
            visit(index_expr->value);
            visit(index_expr->index);
        } else if (auto* slice = dynamic_cast<SliceExpr*>(&expression)) {
            visit(slice->value);
            visit(slice->lower);
            visit(slice->upper);
        } else if (auto* size_expr = dynamic_cast<SizeExpr*>(&expression)) {
            visit(size_expr->value);
        } else if (auto* handle_expr = dynamic_cast<HandleExpr*>(&expression)) {
            visit(handle_expr->value);
        } else if (auto* deref_expr = dynamic_cast<DerefExpr*>(&expression)) {
            visit(deref_expr->value);
        }
    }

    FunctionAst* target(Expr& expression) {
        std::string symbol, origin;
        if (auto* call_expr = dynamic_cast<CallExpr*>(&expression)) {
            symbol = call_expr->resolved_symbol;
            origin = call_expr->resolved_origin;
            if (symbol.empty()) {
                FunctionAst* candidate = nullptr;
                for (auto& function : module_.functions) {
                    if (function.name != lower_namespace_name(call_expr->name) ||
                        function.parameters.size() != call_expr->arguments.size()) continue;
                    bool matching = true;
                    for (std::size_t index = 0; index < function.parameters.size(); ++index) {
                        auto actual = raw_type(*call_expr->arguments[index]);
                        if (actual != Type::void_type && !function.parameters[index].type.is_generic() &&
                            actual != function.parameters[index].type) matching = false;
                    }
                    if (!matching) continue;
                    if (candidate) return nullptr;
                    candidate = &function;
                }
                return candidate;
            }
        } else if (auto* method_call_expr = dynamic_cast<MethodCallExpr*>(&expression)) {
            symbol = method_call_expr->resolved_symbol;
        } else if (auto* binary_expr = dynamic_cast<BinaryExpr*>(&expression); binary_expr && binary_expr->overloaded) {
            symbol = binary_expr->resolved_symbol;
        } else if (auto* index_expr = dynamic_cast<IndexExpr*>(&expression); index_expr && index_expr->overloaded) {
            symbol = index_expr->resolved_symbol;
        } else if (auto* null_expr = dynamic_cast<NullExpr*>(&expression); null_expr && !null_expr->builtin_default) {
            symbol = null_expr->resolved_symbol;
            origin = null_expr->resolved_origin;
        }
        if (symbol.empty()) return nullptr;
        auto matches = [&](FunctionAst& function) {
            return !function.generic_template && ast_function_symbol(function) == symbol &&
                (origin.empty() || function.origin == origin);
        };
        for (auto& function : module_.functions) if (matches(function)) return &function;
        for (auto& space : module_.spaces)
            for (auto& function : space.methods) if (matches(function)) return &function;
        if (additional_) for (auto& function : *additional_) if (matches(function)) return &function;
        return nullptr;
    }

    /*
     * Detect whether an expression contains a const call requiring compile-
     * time evaluation.
     */
    bool contains_const_call(Expr& expression) {
        if (auto* function = target(expression); function && function->const_function) return true;
        bool found = false;
        children(expression, [&](ExprPtr& child) {
            if (child && contains_const_call(*child)) found = true;
        });
        return found;
    }

    /*
     * Check the declared const-function bodies and their expression
     * restrictions before evaluation.
     */
    void validate() {
        auto check = [&](FunctionAst& function) {
            if (!function.const_function || function.generic_template) return;
            if (!function.native_name.empty() || !function.external_library.empty()) {
                fail("const function requires a source body", function.line, function.column);
            }
            validate_body(function.body, function);
        };
        for (auto& function : module_.functions) check(function);
        for (auto& space : module_.spaces) for (auto& function : space.methods) check(function);
    }

    /*
     * Replace expressions that require constant evaluation with compile-time
     * results in the AST.
     */
    void lower() {
        validate();
        for (auto& function : module_.functions) {
            if (!function.const_function && !function.generic_template) {
                Environment environment;
                lower_body(function.body, environment, function);
            }
        }
        for (auto& space : module_.spaces) {
            for (auto& member : space.members) {
                Environment environment;
                if (member.initializer) lower_expression(member.initializer, environment, nullptr);
            }
            for (auto& function : space.methods) {
                if (!function.const_function && !function.generic_template) {
                    Environment environment;
                    lower_body(function.body, environment, function);
                }
            }
        }
    }

private:
    ModuleAst& module_;
    std::vector<FunctionAst>* additional_{};
    std::size_t steps_{}, depth_{};
    std::unordered_set<const GlobalAst*> evaluating_globals_;
    enum class Flow { next, returned, stopped, continued };
    struct Result {
        Flow flow{Flow::next};
        Value value;
    };

    /*
     * Determine the type of an expression for compile-time overload selection.
     */
    Type raw_type(Expr& expression) {
        if (expression.inferred != Type::void_type) return expression.inferred;
        if (auto* literal_expr = dynamic_cast<LiteralExpr*>(&expression)) {
            if (std::holds_alternative<std::int64_t>(literal_expr->value)) return Type::integer;
            if (std::holds_alternative<std::uint64_t>(literal_expr->value)) return Type::unsigned_integer;
            if (std::holds_alternative<double>(literal_expr->value)) return Type::floating;
            if (std::holds_alternative<bool>(literal_expr->value)) return Type::boolean;
            if (std::holds_alternative<std::string>(literal_expr->value)) return literal_expr->object_string ? Type::custom("string") : Type::string;
        }
        if (auto* name_expr = dynamic_cast<NameExpr*>(&expression)) {
            for (auto& global : module_.globals) if (global.name == name_expr->name) return global.type;
        }
        if (auto* binary_expr = dynamic_cast<BinaryExpr*>(&expression)) {
            if (binary_expr->cast_target) return *binary_expr->cast_target;
            if (binary_expr->op == "/") return Type::floating;
            if (binary_expr->op == "==" || binary_expr->op == "!=" || binary_expr->op == "<" || binary_expr->op == ">" ||
                binary_expr->op == "<=" || binary_expr->op == ">=" || binary_expr->op == "and" || binary_expr->op == "or") return Type::boolean;
            return raw_type(*binary_expr->left);
        }
        if (auto* function = target(expression)) return function->result;
        return Type::void_type;
    }

    [[noreturn]] static void fail(const std::string& message, std::uint32_t line, std::uint32_t column) {
        throw SourceError(message, line, column);
    }

    /*
     * Charge evaluation work against the bounded compile-time execution
     * budget.
     */
    void tick() {
        if (++steps_ > 100000) throw SourceError("const evaluation exceeded 100000 steps");
    }

    static Value value(const bytecode::Constant& constant) {
        return std::visit([](const auto& item) -> Value { return item; }, constant);
    }

    static bytecode::Constant scalar(const Value& input) {
        return std::visit([](const auto& item) -> bytecode::Constant {
            using T = std::decay_t<decltype(item)>;
            if constexpr (std::is_same_v<T, std::shared_ptr<ArrayValue>> ||
                std::is_same_v<T, std::shared_ptr<ObjectValue>> || std::is_same_v<T, FunctionValue>) {
                throw SourceError("const result cannot be materialized as a scalar constant");
            } else return item;
        }, input);
    }

    static bool boolean(const Value& input) {
        if (const auto* result = std::get_if<bool>(&input)) return *result;
        throw SourceError("const condition must be bool");
    }

    static Value binary(const std::string& op, const Value& left, const Value& right) {
        if(is_shift(op)){
            const auto* count=std::get_if<std::int64_t>(&right);
            if(!count)throw SourceError("shift count must be int or byte");
            const auto kind=std::holds_alternative<double>(left)?bytecode::ShiftKind::floating:
                std::holds_alternative<bool>(left)?bytecode::ShiftKind::boolean:
                std::holds_alternative<std::string>(left)?bytecode::ShiftKind::string:bytecode::ShiftKind::integer;
            return value(shift_scalar(scalar(left),*count,op=="<<",static_cast<std::uint8_t>(kind)));
        }
        if (op == "//") {
            const auto* l = std::get_if<std::int64_t>(&left);
            const auto* r = std::get_if<std::int64_t>(&right);
            if (!l || !r || *r == 0) throw SourceError("invalid const floor division");
            if (*l == INT64_MIN && *r == -1) throw SourceError("int value out of range");
            return *l / *r - (*l % *r != 0 && ((*l < 0) != (*r < 0)) ? 1 : 0);
        }
        auto l = scalar(left), r = scalar(right);
        if ((op == "==" || op == "!=") && l.index() != r.index()) return op == "!=";
        const auto result = fold_binary(op, l, r);
        if (!result) throw SourceError("invalid const arithmetic (overflow, division by zero or operand types)");

        if (const auto* text = std::get_if<std::string>(&*result); text && text->size() > axiom_str_max)
            throw SourceError("const str exceeds 512 bytes");
        if (const auto* floating = std::get_if<double>(&*result); floating && !std::isfinite(*floating))
            throw SourceError("const float is not finite");
        return value(*result);
    }

    SpaceAst& space(const std::string& name) {
        for (auto& item : module_.spaces) if (item.name == name) return item;
        throw SourceError("unknown compile-time class: " + name);
    }

    /*
     * Collect inherited instance fields in the same layout order used during
     * runtime object construction.
     */
    std::vector<SpaceMember*> members(SpaceAst& owner) {
        auto result = owner.base_name.empty() ? std::vector<SpaceMember*>{} : members(space(owner.base_name));
        for (auto& member : owner.members)
            if (member.visibility != Visibility::static_access) result.push_back(&member);
        return result;
    }

    /*
     * Reject writes through expressions that would modify state forbidden in
     * const evaluation.
     */
    void readonly(Expr& expression) {
        if (!dynamic_cast<NameExpr*>(&expression) || static_cast<NameExpr&>(expression).global)
            throw SourceError("const function cannot modify members, globals or referenced values");
    }

    /*
     * Recursively enforce the compile-time resource and call restrictions.
     */
    void validate_expression(Expr& expression, FunctionAst& function) {
        try {
            if (auto* update = dynamic_cast<UpdateExpr*>(&expression)) readonly(*update->target);
            if (auto* member = dynamic_cast<MemberExpr*>(&expression); member && member->static_member) {
                if (!constant_member(*member)) throw SourceError("const function cannot read mutable static members");
            }
            const bool calls = dynamic_cast<CallExpr*>(&expression) || dynamic_cast<MethodCallExpr*>(&expression) ||
                dynamic_cast<InitListExpr*>(&expression) ||
                (dynamic_cast<BinaryExpr*>(&expression) && static_cast<BinaryExpr&>(expression).overloaded) ||
                (dynamic_cast<IndexExpr*>(&expression) && static_cast<IndexExpr&>(expression).overloaded) ||
                (dynamic_cast<NullExpr*>(&expression) && !static_cast<NullExpr&>(expression).builtin_default);
            if (calls) {
                auto* callee = target(expression);
                const auto* interpolation = dynamic_cast<CallExpr*>(&expression);
                const bool builtin = interpolation && (interpolation->name == "$interpolate" ||
                    interpolation->name == "$unsigned_int" || interpolation->name == "$unsigned_float" ||
                    interpolation->name == "$implicit_byte");
                if (!builtin &&
                    (!callee || !callee->const_function || !callee->native_name.empty() || !callee->external_library.empty()))
                    throw SourceError("const function may only call const functions; external resources are forbidden");
            }
            if (dynamic_cast<HandleExpr*>(&expression) || dynamic_cast<DerefExpr*>(&expression))
                throw SourceError("handle is not available in const functions");
            children(expression, [&](ExprPtr& child) { if (child) validate_expression(*child, function); });
        } catch (const SourceError& error) {
            if (error.has_location()) throw;
            fail("in const function " + function.name + ": " + error.message(), expression.line, expression.column);
        }
    }

    /*
     * Validate nested statements and expressions inside a const function
     * before it can execute.
     */
    void validate_body(std::vector<StmtPtr>& body, FunctionAst& function) {
        for (auto& statement : body) {
            try {
                if (auto* variable_stmt = dynamic_cast<VariableStmt*>(statement.get())) {
                    if (variable_stmt->initializer) validate_expression(*variable_stmt->initializer, function);
                } else if (auto* assign_stmt = dynamic_cast<AssignStmt*>(statement.get())) {
                    readonly(*assign_stmt->target);
                    validate_expression(*assign_stmt->value, function);
                } else if (auto* return_stmt = dynamic_cast<ReturnStmt*>(statement.get())) {
                    if (return_stmt->value) validate_expression(*return_stmt->value, function);
                } else if (auto* expr_stmt = dynamic_cast<ExprStmt*>(statement.get())) {
                    validate_expression(*expr_stmt->value, function);
                } else if (auto* if_stmt = dynamic_cast<IfStmt*>(statement.get())) {
                    validate_expression(*if_stmt->condition, function);
                    validate_body(if_stmt->then_body, function);
                    validate_body(if_stmt->else_body, function);
                } else if (auto* comp_if_stmt = dynamic_cast<CompIfStmt*>(statement.get())) {
                    validate_body(comp_if_stmt->selected ? comp_if_stmt->then_body : comp_if_stmt->else_body, function);
                } else if (auto* while_stmt = dynamic_cast<WhileStmt*>(statement.get())) {
                    validate_expression(*while_stmt->condition, function);
                    validate_body(while_stmt->body, function);
                } else if (auto* loop_stmt = dynamic_cast<LoopStmt*>(statement.get())) {
                    validate_body(loop_stmt->body, function);
                } else if (auto* switch_stmt = dynamic_cast<SwitchStmt*>(statement.get())) {
                    validate_expression(*switch_stmt->value, function);
                    for (auto& choice : switch_stmt->cases) validate_body(choice.body, function);
                    validate_body(switch_stmt->default_body, function);
                } else if (!dynamic_cast<PassStmt*>(statement.get()) && !dynamic_cast<BreakStmt*>(statement.get()) && !dynamic_cast<ContinueStmt*>(statement.get())) {
                    throw SourceError("const function cannot use free, throw or try");
                }
            } catch (const SourceError& error) {
                if (error.has_location()) throw;
                fail("in const function " + function.name + ": " + error.message(), statement->line, statement->column);
            }
        }
    }

    SpaceMember* constant_member(MemberExpr& member) {
        auto* name = dynamic_cast<NameExpr*>(member.value.get());
        if (!name) return nullptr;
        for (auto& switch_stmt : space(lower_namespace_name(name->name)).members)
            if (switch_stmt.name == member.name && switch_stmt.constant) return &switch_stmt;
        return nullptr;
    }

    Value invoke(FunctionAst& function, const std::vector<Value>& arguments,
        const std::optional<Value>& receiver = std::nullopt, bool constructing = false) {
        if (++depth_ > 32) throw SourceError("const evaluation exceeded recursion depth 32");
        struct DepthGuard {
            std::size_t& depth;
            ~DepthGuard() { --depth; }
        } guard{depth_};
        if ((!function.const_function && !constructing) || !function.native_name.empty() || !function.external_library.empty())
            throw SourceError("const evaluation cannot call non-const functions or external resources: " + function.name);
        if (function.parameters.size() != arguments.size()) throw SourceError("const argument count mismatch");
        Environment environment;
        if (receiver) environment.emplace("self", *receiver);
        for (std::size_t index = 0; index < arguments.size(); ++index) {
            const auto& parameter = function.parameters[index];
            auto argument = arguments[index];
            if (parameter.type.is_unsigned_numeric())
                argument = evaluate_unsigned(bytecode::OpCode::nop,
                                             parameter.type == Type::unsigned_floating, {}, argument);
            environment.emplace(parameter.name, std::move(argument));
        }
        try {
            auto result = execute(function.body, environment, &function, constructing);
            if (result.flow != Flow::returned && function.result != Type::void_type)
                throw SourceError("const function did not return a value");
            if (function.result.is_unsigned_numeric())
                return evaluate_unsigned(bytecode::OpCode::nop,
                                         function.result == Type::unsigned_floating, {}, result.value);
            return result.value;
        } catch (const SourceError& error) {
            std::string signature = function.name + "(";
            for (std::size_t index = 0; index < function.parameters.size(); ++index) {
                if (index) signature += ", ";
                signature += function.parameters[index].type.display();
            }
            signature += ") -> " + function.result.display();
            throw SourceError(error.message() + "\n  const evaluation: " + signature +
                (function.generic_binding ? " [auto=" + function.generic_binding->display() + "]" : ""),
                error.line(), error.column());
        }
    }

    Value construct(const std::string& name, const std::string& symbol, std::vector<ExprPtr>& arguments,
        Environment& environment, FunctionAst* caller) {
        auto object = std::make_shared<ObjectValue>();
        object->type_name = name;
        for (auto* member : members(space(name))) {
            object->members.push_back(member->initializer ? eval(*member->initializer, environment, caller, false) : Value{});
        }
        std::vector<Value> values;
        for (auto& argument : arguments) values.push_back(eval(*argument, environment, caller, false));
        FunctionAst* initializer = nullptr;
        for (auto& method : space(name).methods) {
            if (method.name == "init" && (symbol.empty() ? method.parameters.size() == values.size() : ast_function_symbol(method) == symbol)) {
                if (initializer) throw SourceError("ambiguous compile-time constructor");
                initializer = &method;
            }
        }
        if (!initializer) throw SourceError("compile-time constructor is unavailable");
        invoke(*initializer, values, Value{object}, true);
        return object;
    }

    /*
     * Interpret an expression with its caller context and construction
     * permissions, retaining normal checked arithmetic semantics.
     */
    Value eval(Expr& expression, Environment& environment, FunctionAst* caller, bool constructing) {
        tick();
        if (auto* literal_expr = dynamic_cast<LiteralExpr*>(&expression)) {
            if (literal_expr->object_string) throw SourceError("native string construction is not compile-time computable");
            return value(literal_expr->value);
        }
        if (auto* name_expr = dynamic_cast<NameExpr*>(&expression)) {
            if (auto found = environment.find(name_expr->name); found != environment.end() && !name_expr->global) return found->second;
            for (auto& global : module_.globals) {
                if (global.name == name_expr->name && (name_expr->resolved_origin.empty() || global.origin == name_expr->resolved_origin)) {
                    if (!evaluating_globals_.insert(&global).second) throw SourceError("cyclic compile-time global initializer: " + global.name);
                    struct GlobalGuard {
                        std::unordered_set<const GlobalAst*>& active;
                        const GlobalAst* global;
                        ~GlobalGuard() { active.erase(global); }
                    } guard{evaluating_globals_, &global};
                    return eval(*global.initializer, environment, caller, constructing);
                }
            }
            throw SourceError("value is not known at compile time: " + name_expr->name);
        }
        if (auto* binary_expr = dynamic_cast<BinaryExpr*>(&expression)) {
            auto left = eval(*binary_expr->left, environment, caller, constructing);
            if (is_unary_expression(binary_expr->op)) {
                if (!binary_expr->overloaded) {
                    if (binary_expr->op == "()") return left;
                    if (binary_expr->op == "u+" && expression.inferred.is_unsigned_numeric())
                        return left;
                    if (binary_expr->op == "u+" || binary_expr->op == "u-")
                        return binary(binary_expr->op, left, std::int64_t{0});
                    if (binary_expr->op == "not") return !boolean(left);
                    const auto* integer=std::get_if<std::int64_t>(&left);
                    if(!integer)throw SourceError("! operand must be int or byte");
                    return detail::bitnot_value(*integer,binary_expr->left->inferred==Type::byte);
                }
                auto* callee = target(expression);
                if (!callee) throw SourceError("const "+binary_expr->op+" operator body is unavailable");
                return callee->owner.empty() ? invoke(*callee, {left}) : invoke(*callee, {}, left);
            }
            if (!binary_expr->overloaded && binary_expr->op == "and" && !boolean(left)) return false;
            if (!binary_expr->overloaded && binary_expr->op == "or" && boolean(left)) return true;
            auto right = eval(*binary_expr->right, environment, caller, constructing);
            if(!binary_expr->overloaded&&is_shift(binary_expr->op)&&raw_type(*binary_expr->left)==Type::byte){
                const auto* count=std::get_if<std::int64_t>(&right);
                if(!count)throw SourceError("shift count must be int or byte");
                return value(shift_scalar(scalar(left),*count,binary_expr->op=="<<",static_cast<std::uint8_t>(bytecode::ShiftKind::byte)));
            }
            if (binary_expr->overloaded) {
                auto* callee = target(expression);
                if (!callee) throw SourceError("const operator body is unavailable");
                if (!callee->owner.empty()) return invoke(*callee, {binary_expr->receiver_right ? left : right}, binary_expr->receiver_right ? right : left);
                return invoke(*callee, {left, right});
            }
            if (expression.inferred.is_unsigned_numeric() ||
                (binary_expr->left->inferred == Type::unsigned_integer &&
                 binary_expr->right->inferred == Type::unsigned_integer) ||
                (expression.inferred == Type::void_type &&
                 (std::holds_alternative<std::uint64_t>(left) ||
                  std::holds_alternative<std::uint64_t>(right))))
                return evaluate_unsigned(unsigned_opcode(binary_expr->op),
                                         expression.inferred == Type::unsigned_floating ||
                                         binary_expr->op == "/", left, right);
            return binary(binary_expr->op, left, right);
        }
        if (auto* update_expr = dynamic_cast<UpdateExpr*>(&expression)) {
            auto previous = eval(*update_expr->target, environment, caller, constructing);
            auto right = eval(*update_expr->calculation->right, environment, caller, constructing);
            auto result = expression.inferred.is_unsigned_numeric()
                ? evaluate_unsigned(unsigned_opcode(update_expr->calculation->op),
                                    expression.inferred == Type::unsigned_floating, previous, right)
                : binary(update_expr->calculation->op, previous, right);
            assign(*update_expr->target, result, environment, caller, constructing);
            return update_expr->postfix ? previous : result;
        }
        if (auto* call_expr = dynamic_cast<CallExpr*>(&expression)) {
            if (call_expr->name == "$implicit_byte") {
                auto input = eval(*call_expr->arguments.at(0), environment, caller, constructing);
                const auto* integer = std::get_if<std::int64_t>(&input);
                if (!integer || *integer < 0 || *integer > 255)
                    throw SourceError("byte value outside 0..255");
                return *integer;
            }
            if (call_expr->name == "$unsigned_int" || call_expr->name == "$unsigned_float")
                return evaluate_unsigned(bytecode::OpCode::nop, call_expr->name == "$unsigned_float",
                                         {}, eval(*call_expr->arguments.front(), environment, caller, constructing));
            if (call_expr->name == "$interpolate")
                return interpolation_text(eval(*call_expr->arguments.at(0), environment, caller, constructing));
            if (call_expr->constructs_space || (call_expr->resolved_symbol.empty() && std::any_of(module_.spaces.begin(), module_.spaces.end(), [&](const SpaceAst& s) { return s.name == call_expr->name; }))) {
                if (caller && caller->const_function) throw SourceError("const function may only call const functions");
                return construct(call_expr->name, call_expr->resolved_symbol, call_expr->arguments, environment, caller);
            }
            auto* callee = target(expression);
            if (!callee) throw SourceError("const function body is unavailable: " + call_expr->name);
            std::vector<Value> arguments;
            for (auto& argument : call_expr->arguments) arguments.push_back(eval(*argument, environment, caller, constructing));
            return invoke(*callee, arguments);
        }
        if (auto* init_list_expr = dynamic_cast<InitListExpr*>(&expression)) {
            if (caller && caller->const_function) throw SourceError("const function may only call const functions");
            return construct(init_list_expr->space_name, init_list_expr->resolved_symbol, init_list_expr->arguments, environment, caller);
        }
        if (auto* method_call_expr = dynamic_cast<MethodCallExpr*>(&expression)) {
            auto* callee = target(expression);
            if (!callee) throw SourceError("const method body is unavailable: " + method_call_expr->name);
            std::optional<Value> receiver;
            if (!method_call_expr->static_call) receiver = eval(*method_call_expr->receiver, environment, caller, constructing);
            std::vector<Value> arguments;
            for (auto& argument : method_call_expr->arguments) arguments.push_back(eval(*argument, environment, caller, constructing));
            return invoke(*callee, arguments, receiver);
        }
        if (auto* member_expr = dynamic_cast<MemberExpr*>(&expression)) {
            if (member_expr->static_member) {
                auto* member = constant_member(*member_expr);
                if (!member || !member->initializer) throw SourceError("const function cannot read mutable static members");
                return eval(*member->initializer, environment, caller, constructing);
            }
            auto receiver = eval(*member_expr->value, environment, caller, constructing);
            auto object = std::get_if<std::shared_ptr<ObjectValue>>(&receiver);
            if (!object) throw SourceError("const member receiver is not a known instance");
            auto layout = members(space((*object)->type_name));
            if (member_expr->inferred != Type::void_type) {
                auto result = (*object)->members.at(member_expr->member_index);
                if (std::holds_alternative<std::monostate>(result))
                    throw SourceError("instance member is not known at compile time: " + member_expr->name);
                return result;
            }
            for (std::size_t index = 0; index < layout.size(); ++index)
                if (layout[index]->name == member_expr->name) {
                    if (std::holds_alternative<std::monostate>((*object)->members.at(index)))
                        throw SourceError("instance member is not known at compile time: " + member_expr->name);
                    return (*object)->members.at(index);
                }
            throw SourceError("unknown compile-time member: " + member_expr->name);
        }
        if (auto* array_literal_expr = dynamic_cast<ArrayLiteralExpr*>(&expression)) {
            auto array = std::make_shared<ArrayValue>();
            for (auto& child : array_literal_expr->values) array->elements.push_back(eval(*child, environment, caller, constructing));
            return array;
        }
        if (dynamic_cast<ListExpr*>(&expression)) return std::make_shared<ArrayValue>();
        if (auto* slice = dynamic_cast<SliceExpr*>(&expression)) {
            auto source = eval(*slice->value, environment, caller, constructing);
            const auto lower = std::get<std::int64_t>(eval(*slice->lower, environment, caller, constructing));
            const auto upper = std::get<std::int64_t>(eval(*slice->upper, environment, caller, constructing));
            const auto array = std::get<std::shared_ptr<ArrayValue>>(source);
            if (lower < 0 || upper < lower || static_cast<std::uint64_t>(upper) >= array->elements.size())
                throw SourceError("const slice bounds are out of range");
            auto result = std::make_shared<ArrayValue>();
            result->elements.assign(array->elements.begin() + lower, array->elements.begin() + upper + 1);
            return result;
        }
        if (auto* index_expr = dynamic_cast<IndexExpr*>(&expression)) {
            auto receiver = eval(*index_expr->value, environment, caller, constructing);
            auto index = eval(*index_expr->index, environment, caller, constructing);
            if (index_expr->overloaded) {
                auto* callee = target(expression);
                if (!callee) throw SourceError("const index body is unavailable");
                return invoke(*callee, {index}, receiver);
            }
            auto array = std::get_if<std::shared_ptr<ArrayValue>>(&receiver);
            auto offset = std::get_if<std::int64_t>(&index);
            if (!array || !offset || *offset < 0 || static_cast<std::size_t>(*offset) >= (*array)->elements.size())
                throw SourceError("const array index is out of bounds");
            return (*array)->elements[static_cast<std::size_t>(*offset)];
        }
        if (auto* size_expr = dynamic_cast<SizeExpr*>(&expression)) {
            auto receiver = eval(*size_expr->value, environment, caller, constructing);
            if (auto array = std::get_if<std::shared_ptr<ArrayValue>>(&receiver)) return static_cast<std::int64_t>((*array)->elements.size());
        }
        if (auto* null_expr = dynamic_cast<NullExpr*>(&expression)) {
            if (!null_expr->builtin_default) {
                auto* callee = target(expression);
                if (!callee) throw SourceError("const null body is unavailable");
                return invoke(*callee, {});
            }
            if (null_expr->inferred == Type::string) return std::string{};
            if (null_expr->inferred == Type::boolean) return false;
            if (null_expr->inferred == Type::floating) return 0.;
            if (null_expr->inferred == Type::integer || null_expr->inferred == Type::byte) return std::int64_t{0};
        }
        throw SourceError("expression is not compile-time computable");
    }

    /*
     * Apply a checked assignment to the compile-time evaluation environment.
     */
    void assign(Expr& target_expression, const Value& input, Environment& environment, FunctionAst* caller, bool constructing) {
        if (auto* name = dynamic_cast<NameExpr*>(&target_expression); name && !name->global) {
            environment[name->name] = input;
            return;
        }
        if (constructing) {
            auto* member = dynamic_cast<MemberExpr*>(&target_expression);
            auto* self = member ? dynamic_cast<NameExpr*>(member->value.get()) : nullptr;
            if (self && self->name == "self" && !member->static_member) {
                auto object = std::get<std::shared_ptr<ObjectValue>>(environment.at("self"));
                if (member->inferred != Type::void_type) {
                    object->members.at(member->member_index) = input;
                    return;
                }
                auto layout = members(space(object->type_name));
                for (std::size_t index = 0; index < layout.size(); ++index) if (layout[index]->name == member->name) {
                    object->members[index] = input;
                    return;
                }
            }
        }
        (void)caller;
        throw SourceError("const function cannot modify members, globals or referenced values");
    }

    Result execute(std::vector<StmtPtr>& body, Environment& environment, FunctionAst* caller, bool constructing) {
        for (auto& statement : body) {
            if (dynamic_cast<PassStmt*>(statement.get())) continue;
            tick();
            if (auto* variable_stmt = dynamic_cast<VariableStmt*>(statement.get())) {
                if (variable_stmt->initializer) environment[variable_stmt->name] = eval(*variable_stmt->initializer, environment, caller, constructing);
                else environment.erase(variable_stmt->name);
            } else if (auto* assign_stmt = dynamic_cast<AssignStmt*>(statement.get())) {
                assign(*assign_stmt->target, eval(*assign_stmt->value, environment, caller, constructing), environment, caller, constructing);
            } else if (auto* return_stmt = dynamic_cast<ReturnStmt*>(statement.get())) {
                return {Flow::returned, return_stmt->value ? eval(*return_stmt->value, environment, caller, constructing) : Value{}};
            } else if (auto* expr_stmt = dynamic_cast<ExprStmt*>(statement.get())) {
                eval(*expr_stmt->value, environment, caller, constructing);
            } else if (auto* if_stmt = dynamic_cast<IfStmt*>(statement.get())) {
                auto result = execute(boolean(eval(*if_stmt->condition, environment, caller, constructing)) ? if_stmt->then_body : if_stmt->else_body, environment, caller, constructing);
                if (result.flow != Flow::next) return result;
            } else if (auto* comp_if_stmt = dynamic_cast<CompIfStmt*>(statement.get())) {
                const bool selected = comp_if_stmt->resolved ? comp_if_stmt->selected : boolean(eval(*comp_if_stmt->condition, environment, caller, constructing));
                auto result = execute(selected ? comp_if_stmt->then_body : comp_if_stmt->else_body, environment, caller, constructing);
                if (result.flow != Flow::next) return result;
            } else if (auto* while_stmt = dynamic_cast<WhileStmt*>(statement.get())) {
                while (boolean(eval(*while_stmt->condition, environment, caller, constructing))) {
                    auto result = execute(while_stmt->body, environment, caller, constructing);
                    if (result.flow == Flow::returned) return result;
                    if (result.flow == Flow::stopped) break;
                }
            } else if (auto* loop_stmt = dynamic_cast<LoopStmt*>(statement.get())) {
                for (;;) {
                    tick();
                    auto result = execute(loop_stmt->body, environment, caller, constructing);
                    if (result.flow == Flow::returned) return result;
                    if (result.flow == Flow::stopped) break;
                }
            } else if (auto* switch_stmt = dynamic_cast<SwitchStmt*>(statement.get())) {
                auto choice = eval(*switch_stmt->value, environment, caller, constructing);
                auto* selected = &switch_stmt->default_body;
                for (auto& branch : switch_stmt->cases) if (boolean(binary("==", choice, eval(*branch.value, environment, caller, constructing)))) {
                    selected = &branch.body;
                    break;
                }
                auto result = execute(*selected, environment, caller, constructing);
                if (result.flow == Flow::returned || result.flow == Flow::continued) return result;
            } else if (dynamic_cast<BreakStmt*>(statement.get())) return {Flow::stopped, {}};
            else if (dynamic_cast<ContinueStmt*>(statement.get())) return {Flow::continued, {}};
            else throw SourceError("statement is not compile-time computable");
        }
        return {};
    }

    static void forget_references(Environment& environment) {
        std::erase_if(environment, [](const auto& switch_stmt) {
            return std::holds_alternative<std::shared_ptr<ObjectValue>>(switch_stmt.second) ||
                std::holds_alternative<std::shared_ptr<ArrayValue>>(switch_stmt.second);
        });
    }

    /*
     * Walk the expression tree and materialize results where compile-time
     * calls must be evaluated.
     */
    void lower_expression(ExprPtr& expression, Environment& environment, FunctionAst* caller) {
        if (!expression) return;
        // Evaluation order matters: arguments are evaluated once, left to right.
        children(*expression, [&](ExprPtr& child) { lower_expression(child, environment, caller); });
        auto* callee = target(*expression);
        if (callee && callee->const_function) {
            try {
                auto result = evaluate(*expression, environment);
                expression = literal(result, expression->inferred, *expression);
            } catch (const SourceError& error) {
                fail("const call must be computable at compile time: " + callee->name +
                    "\n" + error.message() + (caller ? "\n  processing function: " + caller->name : ""),
                    expression->line, expression->column);
            }
        } else if (dynamic_cast<CallExpr*>(expression.get()) || dynamic_cast<MethodCallExpr*>(expression.get()) ||
            dynamic_cast<UpdateExpr*>(expression.get()) ||
            (dynamic_cast<BinaryExpr*>(expression.get()) && static_cast<BinaryExpr&>(*expression).overloaded)) {
            // Constructors cannot mutate an existing receiver. Ordinary calls can.
            const auto* call_expr = dynamic_cast<CallExpr*>(expression.get());
            if (!call_expr || !call_expr->constructs_space) forget_references(environment);
            if (const auto* update = dynamic_cast<UpdateExpr*>(expression.get())) {
                if (const auto* name = dynamic_cast<NameExpr*>(update->target.get())) environment.erase(name->name);
            }
        }
    }

    /*
     * Process nested statements while maintaining the available compile-time
     * environment.
     */
    void lower_body(std::vector<StmtPtr>& body, Environment& environment, FunctionAst& function) {
        for (auto& statement : body) {
            if (auto* variable_stmt = dynamic_cast<VariableStmt*>(statement.get())) {
                lower_expression(variable_stmt->initializer, environment, &function);
                environment.erase(variable_stmt->name);
                if (variable_stmt->initializer) {
                    try { environment[variable_stmt->name] = evaluate(*variable_stmt->initializer, environment); }
                    catch (const SourceError&) { /* Unknown runtime value is not a constant. */ }
                }
            } else if (auto* assign_stmt = dynamic_cast<AssignStmt*>(statement.get())) {
                // Do not fold the lvalue itself.
                children(*assign_stmt->target, [&](ExprPtr& child) { lower_expression(child, environment, &function); });
                lower_expression(assign_stmt->value, environment, &function);
                if (auto* name = dynamic_cast<NameExpr*>(assign_stmt->target.get())) {
                    std::optional<Value> known;
                    try { known = evaluate(*assign_stmt->value, environment); } catch (const SourceError&) {}
                    environment.erase(name->name);
                    if (known) environment[name->name] = *known;
                } else forget_references(environment);
            } else if (auto* return_stmt = dynamic_cast<ReturnStmt*>(statement.get())) {
                lower_expression(return_stmt->value, environment, &function);
            } else if (auto* expr_stmt = dynamic_cast<ExprStmt*>(statement.get())) {
                lower_expression(expr_stmt->value, environment, &function);
            } else if (auto* comp_if_stmt = dynamic_cast<CompIfStmt*>(statement.get())) {
                lower_body(comp_if_stmt->selected ? comp_if_stmt->then_body : comp_if_stmt->else_body, environment, function);
            } else if (auto* if_stmt = dynamic_cast<IfStmt*>(statement.get())) {
                lower_expression(if_stmt->condition, environment, &function);
                auto left = environment, right = environment;
                lower_body(if_stmt->then_body, left, function);
                lower_body(if_stmt->else_body, right, function);
                environment.clear();
            } else if (auto* while_stmt = dynamic_cast<WhileStmt*>(statement.get())) {
                environment.clear();
                lower_expression(while_stmt->condition, environment, &function);
                Environment inner;
                lower_body(while_stmt->body, inner, function);
            } else if (auto* loop_stmt = dynamic_cast<LoopStmt*>(statement.get())) {
                environment.clear();
                Environment inner;
                lower_body(loop_stmt->body, inner, function);
            } else if (auto* switch_stmt = dynamic_cast<SwitchStmt*>(statement.get())) {
                lower_expression(switch_stmt->value, environment, &function);
                for (auto& choice : switch_stmt->cases) {
                    auto inner = environment;
                    lower_body(choice.body, inner, function);
                }
                auto inner = environment;
                lower_body(switch_stmt->default_body, inner, function);
                environment.clear();
            } else if (auto* try_stmt = dynamic_cast<TryStmt*>(statement.get())) {
                environment.clear();
                Environment inner;
                lower_body(try_stmt->body, inner, function);
                for (auto& clause : try_stmt->catches) {
                    inner.clear();
                    lower_body(clause.body, inner, function);
                }
            } else if (auto* throw_stmt = dynamic_cast<ThrowStmt*>(statement.get())) {
                lower_expression(throw_stmt->value, environment, &function);
            } else if (dynamic_cast<FreeStmt*>(statement.get()) ||
                       dynamic_cast<AsmStmt*>(statement.get())) environment.clear();
        }
    }
};

inline void prepare_compile_time_globals(ModuleAst& module) {
    CompileTimeEngine engine(module);
    for (auto& global : module.globals) {
        if (!global.initializer || !engine.contains_const_call(*global.initializer)) continue;
        CompileTimeEngine::Environment environment;
        try {
            auto original = clone_expression(global.initializer.get());
            auto result = engine.evaluate(*global.initializer, environment);
            global.initializer = engine.literal(result, global.type, *global.initializer);
            // Keep the original expression for ordinary overload/type/privacy
            // checking, even though the global initializer is now a literal.
            FunctionAst checker;
            checker.name = "$global_initializer_" + global.name;
            checker.result = std::holds_alternative<std::uint64_t>(result) ? Type::unsigned_integer :
                std::holds_alternative<std::int64_t>(result) ? Type::integer :
                std::holds_alternative<double>(result) ? Type::floating :
                std::holds_alternative<bool>(result) ? Type::boolean : Type::string;
            checker.origin = global.origin;
            checker.namespace_name = global.namespace_name;
            checker.visibility = Visibility::private_access;
            checker.line = global.line;
            checker.column = global.column;
            auto returned = std::make_unique<ReturnStmt>();
            returned->value = std::move(original);
            returned->line = global.line;
            returned->column = global.column;
            checker.body.push_back(std::move(returned));
            module.functions.push_back(std::move(checker));
        } catch (const SourceError& error) {
            throw SourceError("global const initializer: " + error.message(), global.line, global.column);
        }
    }
}
}
