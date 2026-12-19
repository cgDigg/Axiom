/*
 * Module: Executes verified bytecode frames, maintains operand and protection
 * stacks, dispatches calls and handles exceptions.
 */

#include "../language/language_internal.hpp"
#include "vm_internal.hpp"

namespace axiom {
using namespace language_detail;

/*
 * Create a VM frame and dispatch instructions until return, exception transfer
 * or termination.
 */
Value VirtualMachine::execute(std::uint32_t fi, const std::vector<Value> &args) {
    // Include calls crossing dynamically loaded VM instances in the depth limit.
    static thread_local std::size_t thread_depth{};
    if (++thread_depth > axiom_call_depth_max) {
        --thread_depth;
        throw SourceError("maximum function call depth exceeded");
    }

    /*
     * Restore thread-wide depth accounting even when execution throws or
     * returns early.
     */
    struct DepthGuard {
        std::size_t &depth;

        ~DepthGuard() {
            --depth;
        }
    } depth_guard{thread_depth};

    const auto &f = program_.functions.at(fi);
    if (args.size() != f.parameter_count)
        throw SourceError("argument count mismatch");
    if (dynamic_functions_.contains(fi))
        return execute_dynamic(fi, args);
    if ((f.flags & c_external_flag) != 0)
        return execute_c(f, args);
    if ((f.flags & external_flag) != 0)
        throw SourceError("unlinked external function: " + f.symbol);
    if ((f.flags & native_flag) != 0)
        return execute_native(f.flags & ~native_flag, args);
    /*
     * The parameter prefix of the local-slot array receives the arguments.
     * Remaining slots begin with default values.
     */
    std::vector<Value> locals(f.local_count);
    std::copy(args.begin(), args.end(), locals.begin());
    std::vector<Value> stack;
    /*
     * The protection stack is separate from the operand stack and is private
     * to this invocation.
     */
    std::vector<Value> protection;
    stack.reserve(f.max_stack);
    if (hooks_.frame)
        hooks_.frame(fi, true);
    if (hooks_.debug_frame)
        hooks_.debug_frame(program_, fi, true);

    /*
     * Balance execution and debugger frame notifications on every exit path.
     */
    struct ExecutionFrameGuard {
        ExecutionHooks &hooks;
        const bytecode::Program &program;
        std::uint32_t function;

        ~ExecutionFrameGuard() {
            if (hooks.debug_frame)
                hooks.debug_frame(program, function, false);
            if (hooks.frame)
                hooks.frame(function, false);
        }
    } execution_frame_guard{hooks_, program_, fi};

    /*
     * All operand consumers use this checked removal to detect invalid stack
     * access.
     */
    const auto signed_binary = [](bytecode::OpCode op, std::int64_t left,
                                  std::int64_t right) -> Value {
        using O = bytecode::OpCode;
        switch (op) {
        case O::ADD: case O::LADD:
            if ((right > 0 && left > INT64_MAX - right) ||
                (right < 0 && left < INT64_MIN - right))
                break;
            return left + right;
        case O::subtract: case O::LSUB:
            if ((right < 0 && left > INT64_MAX + right) ||
                (right > 0 && left < INT64_MIN + right))
                break;
            return left - right;
        case O::multiply: case O::LMUL:
            if (left == 0 || right == 0)
                return std::int64_t{};
            if ((left == -1 && right == INT64_MIN) || (right == -1 && left == INT64_MIN) ||
                (left > 0 ? (right > 0 ? left > INT64_MAX / right : right < INT64_MIN / left)
                          : (right > 0 ? left < INT64_MIN / right : right < INT64_MAX / left)))
                break;
            return left * right;
        case O::equal: case O::LEQ: return left == right;
        case O::not_equal: case O::LNE: return left != right;
        case O::less: case O::LLT: return left < right;
        case O::less_equal: case O::LLE: return left <= right;
        case O::greater: case O::LGT: return left > right;
        case O::greater_equal: case O::LGE: return left >= right;
        case O::divide: case O::LDIV:
            if (right == 0)
                throw SourceError("division by zero");
            return static_cast<double>(left) / static_cast<double>(right);
        case O::modulo: case O::LMOD: case O::floor_divide:
            if (right == 0)
                throw SourceError("division by zero");
            if (left == INT64_MIN && right == -1)
                throw SourceError("int value out of range");
            if (op != O::floor_divide)
                return left % right;
            return left / right - (left % right != 0 && ((left < 0) != (right < 0)) ? 1 : 0);
        default:
            throw SourceError("unsupported integer operation");
        }
        throw SourceError("int value out of range");
    };
    auto pop = [&]() {
        if (stack.empty())
            throw SourceError("stack underflow");
        auto value = std::move(stack.back());
        stack.pop_back();
        return value;
    };
    auto constant = [&](std::uint32_t index) -> Value {
        return std::visit(
            [](const auto &value) -> Value {
                return value;
            },
            program_.constants.at(index));
    };
    auto array_of = [](const Value &value) {
        auto pointer = std::get_if<std::shared_ptr<ArrayValue>>(&value);
        if (!pointer || !*pointer)
            throw SourceError("array value required");
        return *pointer;
    };
    auto object_of = [](const Value &value) {
        auto pointer = std::get_if<std::shared_ptr<ObjectValue>>(&value);
        if (!pointer || !*pointer)
            throw SourceError("object value required");
        return *pointer;
    };
    auto index_of = [](const Value &value) {
        auto pointer = std::get_if<std::int64_t>(&value);
        if (!pointer || *pointer < 0)
            throw SourceError("array index must be a non-negative int");
        return static_cast<std::size_t>(*pointer);
    };
    std::uint32_t pc = f.code_offset;
    const auto code_end = f.code_offset + f.code_count;

    /*
     * A protected region stores ordered catch clauses and the protection-stack
     * state captured on entry.
     */
    struct HandlerGroup {
        std::uint32_t begin{}, end{};
        std::vector<bytecode::Instruction> clauses;
        std::vector<Value> protection;
    };

    std::vector<HandlerGroup> exception_handlers;
    exception_handlers.reserve(4);
    /*
     * Search outward through active handlers. The first matching filter
     * receives the exception message, an empty operand stack and its saved
     * protection stack.
     */
    auto handle_error = [&](const SourceError &error) {
        const auto &object = error.object();
        while (!exception_handlers.empty()) {
            auto group = std::move(exception_handlers.back());
            exception_handlers.pop_back();
            for (const auto &clause : group.clauses) {
                const bool typed = (clause.flags & bytecode::typed_catch_flag) != 0;
                bool matches = !typed || clause.b == UINT32_MAX;
                if (!matches) {
                    const auto &filter = program_.strings.at(clause.b);
                    matches =
                        filter == "Error" ||
                        (object && (object->type_name == filter ||
                                    std::find(object->base_types.begin(), object->base_types.end(),
                                              filter) != object->base_types.end()));
                }
                if (!matches) {
                    continue;
                }
                if (typed) {
                    locals.at(clause.c) = object ? std::get<std::string>(object->members.front())
                                                 : error.original_message();
                }
                pc = clause.a;
                stack.clear();
                protection = std::move(group.protection);
                return true;
            }
        }
        return false;
    };
    while (pc < code_end) {
        // A break/continue can leave a protected region without executing try_end.
        while (!exception_handlers.empty() &&
               (pc <= exception_handlers.back().begin || pc >= exception_handlers.back().end)) {
            exception_handlers.pop_back();
        }
        if (hooks_.region)
            hooks_.region(fi, pc, locals, stack);
        // Native regions may finish beyond the end of a protected VM range.
        while (!exception_handlers.empty() &&
               (pc <= exception_handlers.back().begin || pc >= exception_handlers.back().end)) {
            exception_handlers.pop_back();
        }
        if (pc >= code_end)
            break;
        const auto manual =
            hooks_.instruction ? hooks_.instruction(program_, fi, pc, locals, stack) : std::nullopt;
        const auto &i = manual ? *manual : program_.code[pc++];
        std::vector<Value> saved_stack, saved_locals;
        if (manual) {
            saved_stack = stack;
            saved_locals = locals;
        }
        auto report_instruction = [&](const Value *returned, const std::exception *error) {
            if (hooks_.instruction_result)
                hooks_.instruction_result(i, pc, locals, stack, returned, error);
        };
        auto restore_manual = [&] {
            stack = std::move(saved_stack);
            locals = std::move(saved_locals);
        };
        try {
            switch (i.opcode) {
            case bytecode::OpCode::nop:
                break;
            case bytecode::OpCode::constant:
                stack.push_back(constant(i.a));
                break;
            case bytecode::OpCode::function_ref:
                stack.push_back(FunctionValue{i.a});
                break;
            /*
             * The function value selects the actual target at runtime, with
             * the argument sequence still supplied by the operand stack.
             */
            case bytecode::OpCode::call_indirect: {
                std::vector<Value> values(i.b);
                for (std::size_t n = i.b; n-- > 0;)
                    values[n] = pop();
                auto pointer = pop();
                auto *function = std::get_if<FunctionValue>(&pointer);
                if (!function || function->index >= program_.functions.size())
                    throw SourceError("invalid fhandle value");
                const auto &target = program_.functions[function->index];
                const auto marker = target.symbol.rfind("_F" + target.name);
                if (target.parameter_count != i.b || target.return_type != i.c ||
                    marker == std::string::npos ||
                    target.symbol.substr(marker + 2 + target.name.size()) != program_.strings[i.a])
                    throw SourceError("fhandle runtime signature mismatch");
                stack.push_back(execute(function->index, values));
                break;
            }
            case bytecode::OpCode::LLCL:
                if (std::holds_alternative<std::monostate>(locals.at(i.a)))
                    throw SourceError("use of uninitialized local variable");
                stack.push_back(locals.at(i.a));
                break;
            /*
             * Preserve the current local value in the frame-local protection
             * stack.
             */
            case bytecode::OpCode::push_local:
                if (std::holds_alternative<std::monostate>(locals.at(i.a)))
                    throw SourceError("use of uninitialized local variable");
                if (protection.size() == bytecode::protection_stack_limit)
                    throw SourceError("protection stack exceeds 256 values");
                protection.push_back(locals.at(i.a));
                break;
            case bytecode::OpCode::pop_local:
                if (protection.empty())
                    throw SourceError("protection stack underflow");
                locals.at(i.a) = std::move(protection.back());
                protection.pop_back();
                break;
            /*
             * Store the operand-stack top in a local slot. Flags control
             * whether to keep the stack value and apply checks.
             */
            case bytecode::OpCode::SLCL:
                if ((i.flags & bytecode::local_store_keep_flag) != 0) {
                    if (stack.empty()) {
                        throw SourceError("stack underflow");
                    }
                    locals.at(i.a) = stack.back();
                    if (std::holds_alternative<std::monostate>(locals.at(i.a))) {
                        throw SourceError("use of uninitialized local variable");
                    }
                } else {
                    locals.at(i.a) = pop();
                }
                break;
            case bytecode::OpCode::free_local:
                locals.at(i.a) = std::monostate{};
                break;
            case bytecode::OpCode::pop:
                (void)pop();
                break;
            /*
             * Create sequence storage and restore initializer order after
             * consuming stack operands.
             */
            case bytecode::OpCode::make_array: {
                auto result = allocate_value<ArrayValue>();
                result->elements.resize(i.a);
                for (std::size_t n = i.a; n-- > 0;)
                    result->elements[n] = pop();
                stack.push_back(result);
                break;
            }
            /*
             * Read by checked index, using distinct representations for
             * sequences and text.
             */
            case bytecode::OpCode::load_index: {
                auto index = index_of(pop());
                auto value = pop();
                if (auto *object = std::get_if<std::shared_ptr<ObjectValue>>(&value);
                    object && *object && (*object)->type_name == "string") {
                    if (index >= (*object)->native_state.size())
                        throw SourceError("string index out of bounds");
                    auto result = allocate_value<ObjectValue>();
                    result->type_name = "string";
                    result->native_state = std::string(1, (*object)->native_state[index]);
                    stack.push_back(std::move(result));
                    break;
                }
                auto array = array_of(value);
                if (index >= array->elements.size())
                    throw SourceError("array index out of bounds");
                if (std::holds_alternative<std::monostate>(array->elements[index])) {
                    if (i.b == bytecode::handle_access) {
                        auto error = allocate_value<ObjectValue>();
                        error->type_name = "NullReferenceException";
                        error->base_types.push_back("Error");
                        error->members.emplace_back(
                            std::string("cannot dereference a None handle"));
                        throw SourceError(
                            "NullReferenceException: cannot dereference a None handle", 0, 0,
                            std::move(error));
                    }
                    throw SourceError("use of uninitialized array element");
                }
                stack.push_back(array->elements[index]);
                break;
            }
            /*
             * Apply indexed assignment to shared sequence storage after range
             * validation.
             */
            case bytecode::OpCode::store_index: {
                auto value = pop();
                auto index = index_of(pop());
                auto array = array_of(pop());
                if (index >= array->elements.size())
                    throw SourceError("array index out of bounds");
                if (i.b == bytecode::handle_access &&
                    std::holds_alternative<std::monostate>(array->elements[index])) {
                    auto error = allocate_value<ObjectValue>();
                    error->type_name = "NullReferenceException";
                    error->base_types.push_back("Error");
                    error->members.emplace_back(std::string("cannot dereference a None handle"));
                    throw SourceError("NullReferenceException: cannot dereference a None handle", 0,
                                      0, std::move(error));
                }
                array->elements[index] = value;
                stack.push_back(std::move(value));
                break;
            }
            case bytecode::OpCode::array_size: {
                auto array = array_of(pop());
                stack.push_back(static_cast<std::int64_t>(array->elements.size()));
                break;
            }
            case bytecode::OpCode::list_new: {
                auto value = pop();
                auto array = array_of(pop());
                array->elements.push_back(std::move(value));
                stack.push_back(static_cast<std::int64_t>(array->elements.size()));
                break;
            }
            case bytecode::OpCode::list_delete: {
                auto index = index_of(pop());
                auto array = array_of(pop());
                if (index >= array->elements.size())
                    throw SourceError("List.delete index out of bounds");
                array->elements.erase(array->elements.begin() + static_cast<std::ptrdiff_t>(index));
                stack.push_back(static_cast<std::int64_t>(array->elements.size()));
                break;
            }
            /*
             * Allocate an object with the recorded member count and attach its
             * type information.
             */
            case bytecode::OpCode::new_object: {
                auto object = allocate_value<ObjectValue>();
                object->type_name = program_.strings.at(i.a);
                object->members.resize(i.b);
                if ((i.flags & bytecode::object_ancestry_flag) != 0) {
                    std::istringstream ancestry(program_.strings.at(i.c));
                    std::string base;
                    while (std::getline(ancestry, base)) {
                        object->base_types.push_back(std::move(base));
                    }
                }
                stack.push_back(object);
                break;
            }
            case bytecode::OpCode::make_container: {
                auto object = allocate_value<ObjectValue>();
                object->type_name = "container";
                object->native_state = program_.strings.at(i.a);
                object->members.push_back(pop());
                stack.push_back(object);
                break;
            }
            case bytecode::OpCode::container_type: {
                auto object = object_of(pop());
                if (object->type_name != "container")
                    throw SourceError("container value required");
                stack.push_back(object->native_state);
                break;
            }
            /*
             * Access the member by its compiled index in the physical object
             * layout.
             */
            case bytecode::OpCode::load_member: {
                auto object = object_of(pop());
                if (i.a == 1 && object->type_name.starts_with("__axiom_nullable_") &&
                    object->members.size() == 2 && !std::get<bool>(object->members.front())) {
                    auto error = allocate_value<ObjectValue>();
                    error->type_name = "NullReferenceException";
                    error->base_types.push_back("Error");
                    error->members.emplace_back(std::string("cannot use None as a value"));
                    throw SourceError("NullReferenceException: cannot use None as a value", 0, 0,
                                      std::move(error));
                }
                if (i.a >= object->members.size())
                    throw SourceError("object member index out of bounds");
                if (std::holds_alternative<std::monostate>(object->members[i.a]))
                    throw SourceError("use of uninitialized object member");
                stack.push_back(object->members[i.a]);
                break;
            }
            case bytecode::OpCode::store_member: {
                auto value = pop();
                auto object = object_of(pop());
                if (i.a >= object->members.size())
                    throw SourceError("object member index out of bounds");
                object->members[i.a] = value;
                stack.push_back(std::move(value));
                break;
            }
            case bytecode::OpCode::load_static:
                if (i.a >= statics_.size() || std::holds_alternative<std::monostate>(statics_[i.a]))
                    throw SourceError("static member is not initialized");
                stack.push_back(statics_[i.a]);
                break;
            case bytecode::OpCode::store_static: {
                auto value = pop();
                if (i.a >= statics_.size())
                    statics_.resize(static_cast<std::size_t>(i.a) + 1);
                statics_[i.a] = value;
                stack.push_back(std::move(value));
                break;
            }
            case bytecode::OpCode::call: {
                std::vector<Value> values(i.b);
                for (std::size_t n = i.b; n-- > 0;)
                    values[n] = pop();
                stack.push_back(execute(i.a, values));
                break;
            }
            /*
             * Store the returned value directly in the destination local slot
             * rather than leaving it on the operand stack.
             */
            case bytecode::OpCode::LCALL: {
                std::vector<Value> values(i.b);
                for (std::size_t n = i.b; n-- > 0;)
                    values[n] = pop();
                locals.at(i.c) = execute(i.a, values);
                break;
            }
            /*
             * Register a group of catch clauses together with the current
             * protection stack for exception restoration.
             */
            case bytecode::OpCode::try_begin: {
                const bool typed = (i.flags & bytecode::typed_catch_flag) != 0;
                if (!typed || (i.flags & bytecode::catch_group_first_flag) != 0) {
                    exception_handlers.push_back({pc - 1, i.a, {}, protection});
                }
                if (exception_handlers.empty()) {
                    throw SourceError("invalid catch handler group");
                }
                exception_handlers.back().clauses.push_back(i);
                break;
            }
            case bytecode::OpCode::floor_divide: {
                const auto right = pop();
                const auto left = pop();
                const auto *divisor = std::get_if<std::int64_t>(&right);
                const auto *dividend = std::get_if<std::int64_t>(&left);
                if (!dividend || !divisor) {
                    throw SourceError("floor division requires int operands");
                }
                if (*divisor == 0) {
                    throw SourceError("division by zero");
                }
                stack.push_back(signed_binary(bytecode::OpCode::floor_divide, *dividend, *divisor));
                break;
            }
            case bytecode::OpCode::try_end:
                if (exception_handlers.empty())
                    throw SourceError("invalid try handler stack");
                exception_handlers.pop_back();
                break;
            /*
             * Translate an Axiom Error value into the exception carried by the
             * VM call chain.
             */
            case bytecode::OpCode::throw_value: {
                auto error = object_of(pop());
                if (error->members.empty())
                    throw SourceError("invalid Error object");
                auto message = std::get_if<std::string>(&error->members.front());
                if (!message)
                    throw SourceError("invalid Error message");
                throw SourceError(*message, 0, 0, error);
            }
            case bytecode::OpCode::jump:
                pc = i.a;
                break;
            /*
             * Consume a conditional operand and select one of the two encoded
             * control-flow destinations.
             */
            case bytecode::OpCode::BR: {
                auto value = pop();
                const bool taken = std::get<bool>(value);
                if (hooks_.branch)
                    hooks_.branch(fi, pc - 1, taken);
                pc = taken ? i.a : i.b;
                break;
            }
            /*
             * Read the branch condition directly from a local slot.
             */
            case bytecode::OpCode::LIFJUMP: {
                const auto &value = locals.at(i.a);
                if (std::holds_alternative<std::monostate>(value))
                    throw SourceError("use of uninitialized local variable");
                const bool taken = std::get<bool>(value);
                if (hooks_.branch)
                    hooks_.branch(fi, pc - 1, taken);
                pc = taken ? i.b : i.c;
                break;
            }
            case bytecode::OpCode::RET: {
                auto returned = i.a == 1 ? pop() : Value{std::monostate{}};
                report_instruction(&returned, nullptr);
                return returned;
            }
            case bytecode::OpCode::negate: {
                auto value = pop();
                if (auto *integer = std::get_if<std::int64_t>(&value)) {
                    if (*integer == INT64_MIN)
                        throw SourceError("int value out of range");
                    stack.push_back(-*integer);
                }
                else if (auto *floating = std::get_if<double>(&value))
                    stack.push_back(-*floating);
                else
                    throw SourceError("numeric value required");
                break;
            }
            case bytecode::OpCode::LNEG: {
                const auto &value = locals.at(i.a);
                if (std::holds_alternative<std::monostate>(value))
                    throw SourceError("use of uninitialized local variable");
                if (auto *integer = std::get_if<std::int64_t>(&value)) {
                    if (*integer == INT64_MIN)
                        throw SourceError("int value out of range");
                    locals.at(i.c) = -*integer;
                }
                else if (auto *floating = std::get_if<double>(&value))
                    locals.at(i.c) = -*floating;
                else
                    throw SourceError("numeric value required");
                break;
            }
            /*
             * Local binary operations share one checked dispatch path. Their
             * three operands identify two source slots and a destination slot.
             */
            case bytecode::OpCode::LBITAND:
            case bytecode::OpCode::LBITOR:
            case bytecode::OpCode::LBITXOR:
            case bytecode::OpCode::LADD:
            case bytecode::OpCode::LSUB:
            case bytecode::OpCode::LMUL:
            case bytecode::OpCode::LDIV:
            case bytecode::OpCode::LMOD:
            case bytecode::OpCode::LEQ:
            case bytecode::OpCode::LNE:
            case bytecode::OpCode::LLT:
            case bytecode::OpCode::LLE:
            case bytecode::OpCode::LGT:
            case bytecode::OpCode::LGE:
            case bytecode::OpCode::LAND:
            case bytecode::OpCode::LOR: {
                const auto &left = locals.at(i.a);
                const auto &right = locals.at(i.b);
                if (std::holds_alternative<std::monostate>(left) ||
                    std::holds_alternative<std::monostate>(right))
                    throw SourceError("use of uninitialized local variable");
                Value result;
                if (i.opcode == bytecode::OpCode::LBITAND || i.opcode == bytecode::OpCode::LBITOR ||
                    i.opcode == bytecode::OpCode::LBITXOR) {
                    const auto *l = std::get_if<std::int64_t>(&left);
                    const auto *r = std::get_if<std::int64_t>(&right);
                    if (!l || !r)
                        throw SourceError("bitwise operands must be integers");
                    const auto operation = i.opcode == bytecode::OpCode::LBITAND  ? "&"
                                           : i.opcode == bytecode::OpCode::LBITOR ? "|"
                                                                                  : "^";
                    result = detail::bitwise_value(operation, *l, *r);
                } else if (i.opcode == bytecode::OpCode::LAND ||
                           i.opcode == bytecode::OpCode::LOR) {
                    auto l = std::get_if<bool>(&left), r = std::get_if<bool>(&right);
                    if (!l || !r)
                        throw SourceError("bool operands required");
                    result = i.opcode == bytecode::OpCode::LAND ? *l && *r : *l || *r;
                } else if (auto *string_left = std::get_if<std::string>(&left)) {
                    auto *string_right = std::get_if<std::string>(&right);
                    if (!string_right)
                        throw SourceError("string operands must have the same type");
                    switch (i.opcode) {
                    case bytecode::OpCode::LADD: {
                        auto value = *string_left + *string_right;
                        if (value.size() > axiom_str_max)
                            throw SourceError("str value exceeds runtime size limit");
                        result = std::move(value);
                        break;
                    }
                    case bytecode::OpCode::LEQ:
                        result = detail::runtime_compare_strings(*string_left, *string_right) == 0;
                        break;
                    case bytecode::OpCode::LNE:
                        result = detail::runtime_compare_strings(*string_left, *string_right) != 0;
                        break;
                    case bytecode::OpCode::LLT:
                        result = detail::runtime_compare_strings(*string_left, *string_right) < 0;
                        break;
                    case bytecode::OpCode::LLE:
                        result = detail::runtime_compare_strings(*string_left, *string_right) <= 0;
                        break;
                    case bytecode::OpCode::LGT:
                        result = detail::runtime_compare_strings(*string_left, *string_right) > 0;
                        break;
                    case bytecode::OpCode::LGE:
                        result = detail::runtime_compare_strings(*string_left, *string_right) >= 0;
                        break;
                    default:
                        throw SourceError("unsupported string operation");
                    }
                } else if (auto *bool_left = std::get_if<bool>(&left)) {
                    auto *bool_right = std::get_if<bool>(&right);
                    if (!bool_right ||
                        (i.opcode != bytecode::OpCode::LEQ && i.opcode != bytecode::OpCode::LNE))
                        throw SourceError("unsupported bool operation");
                    result = i.opcode == bytecode::OpCode::LEQ ? *bool_left == *bool_right
                                                               : *bool_left != *bool_right;
                } else if (std::holds_alternative<std::int64_t>(left) &&
                           std::holds_alternative<std::int64_t>(right)) {
                    result = signed_binary(i.opcode, std::get<std::int64_t>(left),
                                           std::get<std::int64_t>(right));
                } else {
                    double a = number(left), b = number(right);
                    bool integral = std::holds_alternative<std::int64_t>(left) &&
                                    std::holds_alternative<std::int64_t>(right);
                    switch (i.opcode) {
                    case bytecode::OpCode::LADD:
                        result = integral
                                     ? Value{checked_axiom_int(
                                           static_cast<long double>(std::get<std::int64_t>(left)) +
                                           std::get<std::int64_t>(right))}
                                     : Value{a + b};
                        break;
                    case bytecode::OpCode::LSUB:
                        result = integral
                                     ? Value{checked_axiom_int(
                                           static_cast<long double>(std::get<std::int64_t>(left)) -
                                           std::get<std::int64_t>(right))}
                                     : Value{a - b};
                        break;
                    case bytecode::OpCode::LMUL:
                        result = integral
                                     ? Value{checked_axiom_int(
                                           static_cast<long double>(std::get<std::int64_t>(left)) *
                                           std::get<std::int64_t>(right))}
                                     : Value{a * b};
                        break;
                    case bytecode::OpCode::LDIV:
                        if (b == 0.0)
                            throw SourceError("division by zero");
                        result = a / b;
                        break;
                    case bytecode::OpCode::LMOD: {
                        auto divisor = std::get<std::int64_t>(right);
                        if (divisor == 0)
                            throw SourceError("modulo by zero");
                        result = std::get<std::int64_t>(left) % divisor;
                        break;
                    }
                    case bytecode::OpCode::LEQ:
                        result = a == b;
                        break;
                    case bytecode::OpCode::LNE:
                        result = a != b;
                        break;
                    case bytecode::OpCode::LLT:
                        result = a < b;
                        break;
                    case bytecode::OpCode::LLE:
                        result = a <= b;
                        break;
                    case bytecode::OpCode::LGT:
                        result = a > b;
                        break;
                    case bytecode::OpCode::LGE:
                        result = a >= b;
                        break;
                    default:
                        throw SourceError("unsupported local opcode");
                    }
                }
                locals.at(i.c) = std::move(result);
                break;
            }
            /*
             * Check the unsigned operation contract separately from ordinary
             * signed arithmetic.
             */
            case bytecode::OpCode::checked_unsigned: {
                const auto operation = static_cast<bytecode::OpCode>(i.a);
                const auto right = pop();
                const auto left = operation == bytecode::OpCode::nop ? Value{} : pop();
                stack.push_back(evaluate_unsigned(operation, i.b == 1 || i.b == 2, left, right));
                break;
            }
            case bytecode::OpCode::SHL:
            case bytecode::OpCode::SHR: {
                auto count = pop();
                auto value = pop();
                stack.push_back(
                    shift_value(value, count, i.opcode == bytecode::OpCode::SHL, i.flags));
                break;
            }
            case bytecode::OpCode::LSHL:
            case bytecode::OpCode::LSHR: {
                auto result = shift_value(locals.at(i.a), locals.at(i.b),
                                          i.opcode == bytecode::OpCode::LSHL, i.flags);
                locals.at(i.c) = std::move(result);
                break;
            }
            case bytecode::OpCode::BITNOT:
            case bytecode::OpCode::LBITNOT: {
                const auto input = i.opcode == bytecode::OpCode::BITNOT ? pop() : locals.at(i.a);
                const auto *integer = std::get_if<std::int64_t>(&input);
                if (!integer)
                    throw SourceError("! operand must be an initialized integer");
                const bool byte = (i.flags & bytecode::bitnot_byte_flag) != 0;
                if (byte && (*integer < 0 || *integer > 255))
                    throw SourceError("byte value outside 0..255");
                Value result = static_cast<std::int64_t>(
                    byte ? detail::runtime_byte_not(static_cast<std::uint8_t>(*integer))
                         : detail::bitnot_value(*integer));
                if (i.opcode == bytecode::OpCode::BITNOT)
                    stack.push_back(std::move(result));
                else
                    locals.at(i.c) = std::move(result);
                break;
            }
            case bytecode::OpCode::BITAND:
            case bytecode::OpCode::BITOR:
            case bytecode::OpCode::BITXOR: {
                const auto right = pop();
                const auto left = pop();
                const auto *l = std::get_if<std::int64_t>(&left);
                const auto *r = std::get_if<std::int64_t>(&right);
                if (!l || !r)
                    throw SourceError("bitwise operands must be integers");
                const auto operation = i.opcode == bytecode::OpCode::BITAND  ? "&"
                                       : i.opcode == bytecode::OpCode::BITOR ? "|"
                                                                             : "^";
                stack.push_back(detail::bitwise_value(operation, *l, *r));
                break;
            }
            default: {
                auto right = pop(), left = pop();
                if (i.opcode == bytecode::OpCode::ADD &&
                    std::holds_alternative<std::string>(left)) {
                    auto value = std::get<std::string>(left) + std::get<std::string>(right);
                    if (value.size() > axiom_str_max)
                        throw SourceError("str value exceeds runtime size limit");
                    stack.push_back(std::move(value));
                    break;
                }
                if (auto *l = std::get_if<bool>(&left)) {
                    auto *r = std::get_if<bool>(&right);
                    if (!r || (i.opcode != bytecode::OpCode::equal &&
                               i.opcode != bytecode::OpCode::not_equal))
                        throw SourceError("unsupported bool operation");
                    stack.push_back(i.opcode == bytecode::OpCode::equal ? *l == *r : *l != *r);
                    break;
                }
                if (auto *l = std::get_if<std::string>(&left)) {
                    auto *r = std::get_if<std::string>(&right);
                    if (!r)
                        throw SourceError("string operands must have the same type");
                    const auto order = detail::runtime_compare_strings(*l, *r);
                    switch (i.opcode) {
                    case bytecode::OpCode::equal:
                        stack.push_back(order == 0);
                        break;
                    case bytecode::OpCode::not_equal:
                        stack.push_back(order != 0);
                        break;
                    case bytecode::OpCode::less:
                        stack.push_back(order < 0);
                        break;
                    case bytecode::OpCode::less_equal:
                        stack.push_back(order <= 0);
                        break;
                    case bytecode::OpCode::greater:
                        stack.push_back(order > 0);
                        break;
                    case bytecode::OpCode::greater_equal:
                        stack.push_back(order >= 0);
                        break;
                    default:
                        throw SourceError("unsupported string operation");
                    }
                    break;
                }
                if (std::holds_alternative<std::int64_t>(left) &&
                    std::holds_alternative<std::int64_t>(right)) {
                    stack.push_back(signed_binary(i.opcode, std::get<std::int64_t>(left),
                                                  std::get<std::int64_t>(right)));
                    break;
                }
                double a = number(left), b = number(right);
                bool integral = std::holds_alternative<std::int64_t>(left) &&
                                std::holds_alternative<std::int64_t>(right);
                switch (i.opcode) {
                case bytecode::OpCode::ADD:
                    stack.push_back(
                        integral ? Value{checked_axiom_int(
                                       static_cast<long double>(std::get<std::int64_t>(left)) +
                                       std::get<std::int64_t>(right))}
                                 : Value{a + b});
                    break;
                case bytecode::OpCode::subtract:
                    stack.push_back(a - b);
                    break;
                case bytecode::OpCode::multiply:
                    stack.push_back(
                        integral ? Value{checked_axiom_int(
                                       static_cast<long double>(std::get<std::int64_t>(left)) *
                                       std::get<std::int64_t>(right))}
                                 : Value{a * b});
                    break;
                case bytecode::OpCode::divide:
                    if (b == 0.0)
                        throw SourceError("division by zero");
                    stack.push_back(a / b);
                    break;
                case bytecode::OpCode::modulo: {
                    auto divisor = std::get<std::int64_t>(right);
                    if (divisor == 0)
                        throw SourceError("modulo by zero");
                    stack.push_back(std::get<std::int64_t>(left) % divisor);
                    break;
                }
                case bytecode::OpCode::equal:
                    stack.push_back(a == b);
                    break;
                case bytecode::OpCode::not_equal:
                    stack.push_back(a != b);
                    break;
                case bytecode::OpCode::less:
                    stack.push_back(a < b);
                    break;
                case bytecode::OpCode::less_equal:
                    stack.push_back(a <= b);
                    break;
                case bytecode::OpCode::greater:
                    stack.push_back(a > b);
                    break;
                case bytecode::OpCode::greater_equal:
                    stack.push_back(a >= b);
                    break;
                default:
                    throw SourceError("unsupported opcode");
                }
            }
            }
        } catch (const SourceError &error) {
            if (manual) {
                restore_manual();
                report_instruction(nullptr, &error);
                continue;
            }
            if (hooks_.fault && error.mark_debug_reported())
                hooks_.fault(error);
            report_instruction(nullptr, &error);
            if (!handle_error(error)) {
                auto message = error.message() + "\n  at " + bytecode::function_label(program_, f) +
                               " pc=" + std::to_string(pc - 1);
                SourceError propagated(std::move(message), error.line(), error.column(),
                                       error.object(), error.original_message());
                if (hooks_.fault)
                    (void)propagated.mark_debug_reported();
                throw propagated;
            }
            continue;
        } catch (const std::exception &error) {
            if (manual) {
                restore_manual();
                report_instruction(nullptr, &error);
                continue;
            }
            if (hooks_.fault)
                hooks_.fault(error);
            report_instruction(nullptr, &error);
            SourceError wrapped(error.what());
            if (!handle_error(wrapped)) {
                if (hooks_.fault) {
                    (void)wrapped.mark_debug_reported();
                    throw wrapped;
                }
                throw;
            }
            continue;
        }
        if (manual && stack.size() > f.max_stack) {
            restore_manual();
            const std::runtime_error error("manual instruction exceeds frame stack limit");
            report_instruction(nullptr, &error);
        } else {
            report_instruction(nullptr, nullptr);
        }
    }
    throw SourceError("function ended without return");
}

} // namespace axiom
