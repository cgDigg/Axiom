/*
 * Module: Performs control-flow-aware bytecode verification and optimization,
 * preserving stack and local-slot semantics.
 */

#include "axiom/bytecode.hpp"

#include <algorithm>
#include <deque>
#include <optional>
#include <set>

namespace axiom::bytecode {
namespace {

// Track exact depth, but only a bounded suffix of initialization facts. This
// keeps verification linear in large array initializers; unknown older values
// simply prevent a peephole rewrite, never authorize one.
struct Stack {
    std::size_t depth{};
    std::vector<bool> known;

    std::size_t size() const {
        return depth;
    }

    bool empty() const {
        return depth == 0;
    }

    bool back() const {
        return !known.empty() && known.back();
    }

    void push_back(bool value) {
        if (known.size() == 64) {
            known.erase(known.begin());
        }
        known.push_back(value);
        ++depth;
    }

    void resize(std::size_t size) {
        const auto removed = depth - size;
        known.resize(removed >= known.size() ? 0 : known.size() - removed);
        depth = size;
    }

    void check_top() {
        if (known.empty()) {
            known.push_back(true);
        } else {
            known.back() = true;
        }
    }

    bool operator==(const Stack &) const = default;
};

/*
 * Represents the abstract operand and local kinds at a point in the native
 * control-flow graph.
 */
struct State {
    std::vector<bool> locals;
    Stack stack;
    std::vector<bool> protection;
    bool operator==(const State &) const = default;
};

/*
 * Stores the converged type and stack information consumed by native emission.
 */
struct Analysis {
    std::vector<std::optional<State>> states;
    std::vector<bool> leaders;
    std::uint32_t max_stack{};
};

[[noreturn]] void fail(const Function &function, std::uint32_t pc, const std::string &message) {
    throw FormatError("bytecode verification: function " + function.name + " (" + function.symbol +
                      "), instruction " + std::to_string(pc) + ": " + message);
}

bool local_binary(OpCode op) {
    return (op >= OpCode::LADD && op <= OpCode::LOR && op != OpCode::LNEG) ||
           (op >= OpCode::LBITAND && op <= OpCode::LBITXOR) || op == OpCode::LSHL ||
           op == OpCode::LSHR;
}

bool stack_binary(OpCode op) {
    return op == OpCode::ADD || op == OpCode::subtract || op == OpCode::multiply || op == OpCode::divide ||
           op == OpCode::modulo || (op >= OpCode::equal && op <= OpCode::greater_equal) ||
           op == OpCode::floor_divide || (op >= OpCode::BITAND && op <= OpCode::BITXOR) ||
           op == OpCode::SHL || op == OpCode::SHR;
}

std::optional<OpCode> local_operation(OpCode op) {
    switch (op) {
    case OpCode::BITAND:
        return OpCode::LBITAND;
    case OpCode::BITOR:
        return OpCode::LBITOR;
    case OpCode::BITXOR:
        return OpCode::LBITXOR;
    case OpCode::ADD:
        return OpCode::LADD;
    case OpCode::subtract:
        return OpCode::LSUB;
    case OpCode::multiply:
        return OpCode::LMUL;
    case OpCode::divide:
        return OpCode::LDIV;
    case OpCode::modulo:
        return OpCode::LMOD;
    case OpCode::equal:
        return OpCode::LEQ;
    case OpCode::not_equal:
        return OpCode::LNE;
    case OpCode::less:
        return OpCode::LLT;
    case OpCode::less_equal:
        return OpCode::LLE;
    case OpCode::greater:
        return OpCode::LGT;
    case OpCode::greater_equal:
        return OpCode::LGE;
    default:
        return std::nullopt;
    }
}

/*
 * Propagate abstract execution state through branch targets and merge incoming
 * paths before optimization.
 */
Analysis analyze(const Program &program, const Function &function) {
    Analysis result;
    if (function.code_count == 0) {
        return result;
    }
    if (function.parameter_count > function.local_count) {
        fail(function, function.code_offset, "parameter count exceeds local slots");
    }
    const auto begin = function.code_offset;
    const auto end = begin + function.code_count;
    result.states.resize(function.code_count);
    result.leaders.resize(function.code_count);
    result.leaders[0] = true;
    auto target = [&](std::uint32_t pc, std::uint32_t destination) {
        if (destination < begin || destination >= end) {
            fail(function, pc, "control-flow target is outside function");
        }
        result.leaders[destination - begin] = true;
    };
    auto local = [&](std::uint32_t pc, std::uint32_t slot) {
        if (slot >= function.local_count) {
            fail(function, pc, "local slot is outside function");
        }
    };
    for (auto pc = begin; pc < end; ++pc) {
        const auto &instruction = program.code[pc];
        const auto op = instruction.opcode;
        if (op == OpCode::push_local || op == OpCode::pop_local || op == OpCode::LLCL ||
            op == OpCode::SLCL || op == OpCode::free_local || op == OpCode::LNEG ||
            op == OpCode::LBITNOT || op == OpCode::LIFJUMP || local_binary(op)) {
            local(pc, instruction.a);
        }
        if (local_binary(op)) {
            local(pc, instruction.b);
        }
        if (op == OpCode::LCALL || op == OpCode::LNEG || op == OpCode::LBITNOT ||
            local_binary(op)) {
            local(pc, instruction.c);
        }
        if (op == OpCode::call || op == OpCode::LCALL) {
            if (instruction.b != program.functions[instruction.a].parameter_count) {
                fail(function, pc, "CALL argument count does not match target function");
            }
        }
        if (op == OpCode::jump || op == OpCode::try_begin) {
            target(pc, instruction.a);
        } else if (op == OpCode::BR) {
            target(pc, instruction.a);
            target(pc, instruction.b);
        } else if (op == OpCode::LIFJUMP) {
            target(pc, instruction.b);
            target(pc, instruction.c);
        }
        if (op == OpCode::try_begin || op == OpCode::try_end) {
            result.leaders[pc - begin] = true;
        }
        if (op == OpCode::jump || op == OpCode::BR || op == OpCode::LIFJUMP || op == OpCode::RET ||
            op == OpCode::throw_value || op == OpCode::try_begin || op == OpCode::try_end) {
            if (pc + 1 < end) {
                result.leaders[pc + 1 - begin] = true;
            }
        }
    }
    std::deque<std::uint32_t> pending;
    auto merge = [&](std::uint32_t pc, const State &incoming) {
        auto &existing = result.states[pc - begin];
        if (!existing) {
            existing = incoming;
            pending.push_back(pc);
            return;
        }
        if (existing->stack.size() != incoming.stack.size()) {
            fail(function, pc, "inconsistent stack depth at control-flow merge");
        }
        auto combined = *existing;
        if (combined.protection.size() != incoming.protection.size())
            fail(function, pc, "inconsistent protection stack depth at control-flow merge");
        for (std::size_t index = 0; index < combined.protection.size(); ++index)
            combined.protection[index] = combined.protection[index] && incoming.protection[index];
        for (std::size_t index = 0; index < combined.locals.size(); ++index) {
            combined.locals[index] = combined.locals[index] && incoming.locals[index];
        }
        const auto known = std::min(combined.stack.known.size(), incoming.stack.known.size());
        std::vector<bool> intersection(known);
        for (std::size_t index = 0; index < known; ++index) {
            intersection[index] =
                combined.stack.known[combined.stack.known.size() - known + index] &&
                incoming.stack.known[incoming.stack.known.size() - known + index];
        }
        combined.stack.known = std::move(intersection);
        if (combined != *existing) {
            existing = std::move(combined);
            pending.push_back(pc);
        }
    };
    // Host VM callers can supply monostate even for a typed parameter. Do not
    // assume initialization merely from a parameter declaration.
    merge(begin, State{std::vector<bool>(function.local_count), {}, {}});
    while (!pending.empty()) {
        const auto pc = pending.front();
        pending.pop_front();
        auto state = *result.states[pc - begin];
        const auto &instruction = program.code[pc];
        const auto op = instruction.opcode;
        auto consume = [&](std::size_t count) {
            if (state.stack.size() < count) {
                fail(function, pc, "operand stack underflow");
            }
            state.stack.resize(state.stack.size() - count);
        };
        bool terminal{};
        switch (op) {
        case OpCode::push_local:
            if (state.protection.size() == protection_stack_limit)
                fail(function, pc, "protection stack exceeds 256 values");
            state.locals[instruction.a] = true; // Runtime checks initialization.
            state.protection.push_back(true);
            break;
        case OpCode::pop_local:
            if (state.protection.empty())
                fail(function, pc, "protection stack underflow");
            state.locals[instruction.a] = state.protection.back();
            state.protection.pop_back();
            break;
        case OpCode::function_ref:
            state.stack.push_back(true);
            break;
        case OpCode::call_indirect:
            consume(static_cast<std::size_t>(instruction.b) + 1);
            state.stack.push_back(false);
            break;
        case OpCode::constant:
            state.stack.push_back(
                !std::holds_alternative<std::monostate>(program.constants[instruction.a]));
            break;
        case OpCode::LLCL:
            state.locals[instruction.a] = true; // Successful load checks initialization.
            state.stack.push_back(true);
            break;
        case OpCode::SLCL: {
            if (state.stack.empty()) {
                fail(function, pc, "operand stack underflow");
            }
            state.locals[instruction.a] = state.stack.back();
            if ((instruction.flags & local_store_keep_flag) != 0) {
                state.locals[instruction.a] = true;
                state.stack.check_top();
            } else {
                consume(1);
            }
            break;
        }
        case OpCode::free_local:
            state.locals[instruction.a] = false;
            break;
        case OpCode::pop:
            consume(1);
            break;
        case OpCode::call:
        case OpCode::LCALL:
            consume(instruction.b);
            if (op == OpCode::call) {
                state.stack.push_back(false); // Can return void or a malformed host value.
            } else {
                state.locals[instruction.c] = false;
            }
            break;
        case OpCode::make_array:
            consume(instruction.a);
            state.stack.push_back(true);
            break;
        case OpCode::new_object:
        case OpCode::load_static:
            state.stack.push_back(true);
            break;
        case OpCode::store_static:
            if (state.stack.empty()) {
                fail(function, pc, "operand stack underflow");
            }
            break;
        case OpCode::store_member:
        case OpCode::store_index: {
            if (state.stack.empty()) {
                fail(function, pc, "operand stack underflow");
            }
            const bool initialized = state.stack.back();
            consume(op == OpCode::store_member ? 2 : 3);
            state.stack.push_back(initialized);
            break;
        }
        case OpCode::load_index:
        case OpCode::list_new:
        case OpCode::list_delete:
            consume(2);
            state.stack.push_back(true);
            break;
        case OpCode::load_member:
        case OpCode::array_size:
        case OpCode::make_container:
        case OpCode::container_type:
        case OpCode::negate:
            consume(1);
            state.stack.push_back(true);
            break;
        case OpCode::try_begin: {
            // Errors clear the operand stack; assignments in a protected body
            // may or may not have happened when an exception reaches a handler.
            State handler{std::vector<bool>(function.local_count), {}, state.protection};
            if ((instruction.flags & typed_catch_flag) != 0) {
                handler.locals[instruction.c] = true;
            }
            merge(instruction.a, handler);
            break;
        }
        case OpCode::jump:
            merge(instruction.a, state);
            terminal = true;
            break;
        case OpCode::BR:
            consume(1);
            merge(instruction.a, state);
            merge(instruction.b, state);
            terminal = true;
            break;
        case OpCode::LIFJUMP:
            state.locals[instruction.a] = true;
            merge(instruction.b, state);
            merge(instruction.c, state);
            terminal = true;
            break;
        case OpCode::RET:
            if (!state.protection.empty())
                fail(function, pc, "RET requires an empty protection stack");
            consume(instruction.a);
            terminal = true;
            break;
        case OpCode::throw_value:
            consume(1);
            terminal = true;
            break;
        case OpCode::checked_unsigned:
            consume(instruction.a == 0 ? 1 : 2);
            state.stack.push_back(true);
            break;
        case OpCode::BITNOT:
            consume(1);
            state.stack.push_back(true);
            break;
        case OpCode::LBITNOT:
        case OpCode::LNEG:
            state.locals[instruction.a] = true;
            state.locals[instruction.c] = true;
            break;
        default:
            if (local_binary(op)) {
                state.locals[instruction.a] = true;
                state.locals[instruction.b] = true;
                state.locals[instruction.c] = true;
            } else if (stack_binary(op)) {
                consume(2);
                state.stack.push_back(true);
            }
            break;
        }
        result.max_stack =
            std::max(result.max_stack, static_cast<std::uint32_t>(state.stack.size()));
        if (!terminal) {
            if (pc + 1 == end) {
                fail(function, pc, "reachable function end without RET or throw");
            }
            merge(pc + 1, state);
        }
    }
    return result;
}

bool plain(const Instruction &instruction) {
    return instruction.format == 0 && instruction.flags == 0;
}

/*
 * Rewrite eligible instruction sequences and repair control-flow mappings for
 * removed instructions.
 */
bool optimize_pass(Program &program, OptimizationStats &stats) {
    std::vector<bool> removed(program.code.size());
    bool changed{};
    for (auto &function : program.functions) {
        const auto analysis = analyze(program, function);
        function.max_stack = analysis.max_stack;
        const auto begin = function.code_offset;
        const auto end = begin + function.code_count;
        const bool protected_function = std::any_of(
            program.code.begin() + begin, program.code.begin() + end, [](const auto &instruction) {
                return instruction.opcode == OpCode::try_begin;
            });
        const bool existing_snapshots = std::any_of(
            program.code.begin() + begin, program.code.begin() + end, [](const auto &i) {
                return i.opcode == OpCode::push_local || i.opcode == OpCode::pop_local;
            });
        bool snapshot_inserted = existing_snapshots;
        std::vector<std::vector<std::uint32_t>> operand_references(function.local_count);
        for (auto position = begin; position < end; ++position) {
            const auto &i = program.code[position];
            const std::uint32_t fields[]{i.a, i.b, i.c};
            for (auto field : fields)
                if (field < operand_references.size() &&
                    (operand_references[field].empty() ||
                     operand_references[field].back() != position))
                    operand_references[field].push_back(position);
        }
        auto window = [&](std::uint32_t pc, std::uint32_t count) {
            if (count > end - pc) {
                return false;
            }
            for (auto offset = 1u; offset < count; ++offset) {
                if (analysis.leaders[pc + offset - begin] || removed[pc + offset]) {
                    return false;
                }
            }
            return true;
        };
        auto erase = [&](std::uint32_t pc, std::uint32_t count) {
            std::fill(removed.begin() + pc, removed.begin() + pc + count, true);
            changed = true;
            ++stats.rewrites;
        };
        for (auto pc = begin; pc < end; ++pc) {
            if (removed[pc]) {
                continue;
            }
            auto &first = program.code[pc];
            const auto &incoming = analysis.states[pc - begin];
            if (!incoming || (first.opcode == OpCode::nop && plain(first))) {
                erase(pc, 1);
                continue;
            }
            if (first.opcode == OpCode::jump && plain(first)) {
                if (!protected_function) {
                    auto destination = first.a;
                    std::set<std::uint32_t> visited{pc};
                    while (program.code[destination].opcode == OpCode::jump &&
                           plain(program.code[destination]) && visited.insert(destination).second) {
                        destination = program.code[destination].a;
                    }
                    if (!visited.contains(destination) && first.a != destination) {
                        first.a = destination;
                        changed = true;
                        ++stats.rewrites;
                    }
                }
                if (first.a == pc + 1) {
                    erase(pc, 1);
                    continue;
                }
            }
            if (!window(pc, 2)) {
                continue;
            }
            auto &second = program.code[pc + 1];
            // Replace a single-use temporary snapshot inside one basic block.
            // Raw operand matching is deliberately conservative: an ambiguous use
            // prevents the rewrite rather than risking a live local's value.
            if (!protected_function && !snapshot_inserted && first.opcode == OpCode::LLCL &&
                plain(first) && second.opcode == OpCode::SLCL && plain(second) &&
                first.a != second.a && second.a >= function.parameter_count) {
                const auto saved = second.a;
                const auto &references = operand_references[saved];
                if (references.size() == 2 && references[0] == pc + 1) {
                    const auto restore = references[1];
                    if (restore > pc + 1 && window(pc, restore + 2 - pc) &&
                        program.code[restore].opcode == OpCode::LLCL &&
                        plain(program.code[restore]) &&
                        program.code[restore + 1].opcode == OpCode::SLCL &&
                        plain(program.code[restore + 1]) &&
                        incoming->protection.size() < protection_stack_limit) {
                        first = {OpCode::push_local, 0, 0, first.a};
                        program.code[restore] = {OpCode::pop_local, 0, 0,
                                                 program.code[restore + 1].a};
                        program.minor = std::max<std::uint16_t>(program.minor, 8);
                        snapshot_inserted = true;
                        erase(pc + 1, 1);
                        erase(restore + 1, 1);
                        continue;
                    }
                }
            }
            if (first.opcode == OpCode::SLCL && plain(first) && second.opcode == OpCode::LLCL &&
                plain(second) && first.a == second.a) {
                first.flags = local_store_keep_flag;
                program.minor = std::max<std::uint16_t>(program.minor, 3);
                erase(pc + 1, 1);
            } else if (first.opcode == OpCode::LLCL && plain(first) &&
                       second.opcode == OpCode::SLCL && plain(second) && first.a == second.a &&
                       incoming->locals[first.a]) {
                erase(pc, 2);
            } else if (second.opcode == OpCode::pop && plain(second)) {
                if ((first.opcode == OpCode::constant && plain(first)) ||
                    (first.opcode == OpCode::LLCL && plain(first) && incoming->locals[first.a])) {
                    erase(pc, 2);
                } else if (first.opcode == OpCode::SLCL && first.flags == local_store_keep_flag &&
                           !incoming->stack.empty() && incoming->stack.back()) {
                    first.flags = 0;
                    erase(pc + 1, 1);
                }
            } else if (first.opcode == OpCode::constant && plain(first) &&
                       second.opcode == OpCode::BR && plain(second) &&
                       std::holds_alternative<bool>(program.constants[first.a])) {
                first = {OpCode::jump, 0, 0,
                         std::get<bool>(program.constants[first.a]) ? second.a : second.b};
                erase(pc + 1, 1);
            } else if (first.opcode == OpCode::call && plain(first) &&
                       second.opcode == OpCode::SLCL && plain(second) && second.a < 16) {
                first = {OpCode::LCALL, 0, 0, first.a, first.b, second.a};
                erase(pc + 1, 1);
            } else if (first.opcode == OpCode::LLCL && plain(first) && first.a < 16 &&
                       second.opcode == OpCode::BR && plain(second)) {
                first = {OpCode::LIFJUMP, 0, 0, first.a, second.a, second.b};
                erase(pc + 1, 1);
            } else if (window(pc, 4) && first.opcode == OpCode::LLCL && plain(first) &&
                       first.a < 16 && second.opcode == OpCode::LLCL && plain(second) &&
                       second.a < 16 && plain(program.code[pc + 2]) &&
                       local_operation(program.code[pc + 2].opcode) &&
                       program.code[pc + 3].opcode == OpCode::SLCL && plain(program.code[pc + 3]) &&
                       program.code[pc + 3].a < 16) {
                first = {*local_operation(program.code[pc + 2].opcode),
                         0,
                         0,
                         first.a,
                         second.a,
                         program.code[pc + 3].a};
                erase(pc + 1, 3);
            } else if (window(pc, 3) && first.opcode == OpCode::LLCL && plain(first) &&
                       first.a < 16 && second.opcode == OpCode::negate && plain(second) &&
                       program.code[pc + 2].opcode == OpCode::SLCL && plain(program.code[pc + 2]) &&
                       program.code[pc + 2].a < 16) {
                first = {OpCode::LNEG, 0, 0, first.a, 0, program.code[pc + 2].a};
                erase(pc + 1, 2);
            }
        }
    }
    if (!changed) {
        return false;
    }
    std::vector<std::uint32_t> relocated(program.code.size() + 1);
    std::uint32_t count{};
    for (std::size_t index = 0; index < program.code.size(); ++index) {
        relocated[index] = count;
        if (!removed[index]) {
            ++count;
        }
    }
    relocated.back() = count;
    std::vector<Instruction> compacted;
    compacted.reserve(count);
    for (std::size_t index = 0; index < program.code.size(); ++index) {
        if (removed[index]) {
            continue;
        }
        auto instruction = program.code[index];
        if (instruction.opcode == OpCode::jump || instruction.opcode == OpCode::try_begin) {
            instruction.a = relocated[instruction.a];
        } else if (instruction.opcode == OpCode::BR) {
            instruction.a = relocated[instruction.a];
            instruction.b = relocated[instruction.b];
        } else if (instruction.opcode == OpCode::LIFJUMP) {
            instruction.b = relocated[instruction.b];
            instruction.c = relocated[instruction.c];
        }
        compacted.push_back(instruction);
    }
    for (auto &function : program.functions) {
        const auto end = function.code_offset + function.code_count;
        function.code_count = relocated[end] - relocated[function.code_offset];
        function.code_offset = relocated[function.code_offset];
    }
    program.code = std::move(compacted);
    return true;
}
} // namespace

/*
 * Check the program and its per-function execution-state invariants before
 * execution.
 */
void verify(const Program &program) {
    validate(program);
    std::vector<bool> owned(program.code.size());
    for (const auto &function : program.functions) {
        for (auto pc = function.code_offset; pc < function.code_offset + function.code_count;
             ++pc) {
            if (owned[pc]) {
                fail(function, pc, "overlapping function code ranges");
            }
            owned[pc] = true;
        }
        (void)analyze(program, function);
    }
}

std::vector<std::uint32_t> protection_depths(const Program &program, const Function &function) {
    const auto analysis = analyze(program, function);
    std::vector<std::uint32_t> result;
    result.reserve(analysis.states.size());
    for (const auto &state : analysis.states)
        result.push_back(state ? static_cast<std::uint32_t>(state->protection.size()) : UINT32_MAX);
    return result;
}

/*
 * Repeat safe instruction rewrites until the optimizer reaches its stopping
 * condition.
 */
OptimizationStats optimize(Program &program) {
    verify(program);
    OptimizationStats stats;
    stats.instructions_before = program.code.size();
    while (optimize_pass(program, stats)) {
        ++stats.passes;
        verify(program);
    }
    verify(program);
    stats.instructions_after = program.code.size();
    return stats;
}
} // namespace axiom::bytecode
