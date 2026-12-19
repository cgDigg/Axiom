/*
 * Module: Implements the execution engine, whole-function native compilation
 * and fallback to bytecode execution.
 */

#include "axiom/jit.hpp"
#include "axiom/register_allocation.hpp"
#include "jit_local_registers.hpp"
#include "jit_superinstructions.hpp"
#include "jit_scalar.hpp"
#include <algorithm>
#include <unordered_map>
#include <set>

namespace axiom {
/*
 * Coordinates whole-function native code, adaptive profiling and interpreter
 * fallback.
 */
struct ExecutionEngine::Impl {
    bytecode::Program program;
    VirtualMachine fallback;
    AdaptiveJit adaptive;
    asmjit::JitRuntime runtime;
    using Native = int (*)(std::int64_t *);
    std::unordered_map<std::uint32_t, Native> compiled;
    bool native{};
    bool jit_only{};

    Impl(bytecode::Program p, const std::filesystem::path &directory, std::vector<std::string> args,
         JitClock clock, bool strict)
        : program(std::move(p)), fallback(program, directory, std::move(args)),
          adaptive(program, std::move(clock)), jit_only(strict) {
        bytecode::verify(program);
        for (std::uint32_t i = 0; i < program.functions.size(); ++i)
            if (std::find(program.strings.begin(), program.strings.end(),
                          "@axiom.hint|" + program.functions[i].symbol + "|hot") !=
                program.strings.end())
                compiled.emplace(i, compile(i));
    }

    ~Impl() {
        for (auto [index, function] : compiled) {
            (void)index;
            if (function)
                (void)runtime.release(function);
        }
    }

    Native compile(std::uint32_t index) {
#if defined(_M_X64) || defined(__x86_64__)
        using O = bytecode::OpCode;
        using namespace asmjit;
        const auto &f = program.functions[index];
        if (f.flags || f.parameter_count || !f.code_count || f.local_count > 128 ||
            (f.return_type != static_cast<unsigned>(TypeKind::integer) &&
             f.return_type != static_cast<unsigned>(TypeKind::boolean) &&
             f.return_type != static_cast<unsigned>(TypeKind::floating)))
            return nullptr;
        if (std::find(program.strings.begin(), program.strings.end(),
                      "@axiom.hint|" + f.symbol + "|unhot") != program.strings.end())
            return nullptr;
        const auto end = f.code_offset + f.code_count;
        std::set<std::uint32_t> leaders{f.code_offset};
        std::set<std::uint32_t> branch_targets;
        for (auto pc = f.code_offset; pc < end; ++pc) {
            const auto &i = program.code[pc];
            if (i.opcode == O::jump)
                branch_targets.insert(i.a);
            if (i.opcode == O::BR) {
                branch_targets.insert(i.a);
                branch_targets.insert(i.b);
            }
            if (i.opcode == O::LIFJUMP) {
                branch_targets.insert(i.b);
                branch_targets.insert(i.c);
            }
            if ((i.opcode == O::jump || i.opcode == O::BR || i.opcode == O::LIFJUMP ||
                 i.opcode == O::RET) &&
                pc + 1 < end)
                leaders.insert(pc + 1);
        }
        leaders.insert(branch_targets.begin(), branch_targets.end());
        // Validate the scalar subset before generating code. Everything else is a VM fallback.
        std::vector<int> locals(f.local_count), stack;
        std::vector<std::pair<int, int>> operand_kinds(f.code_count);
        std::vector<int> protection;
        const auto protection_depth = bytecode::protection_depths(program, f);
        std::uint32_t protection_slots{};
        auto pop = [&]() {
            if (stack.empty())
                return 0;
            auto type = stack.back();
            stack.pop_back();
            return type;
        };
        // Validate operand types at control-flow joins, including the two
        // paths of short-circuit expressions. Local slots retain a single kind.
        using Shape = std::pair<std::vector<int>, std::vector<int>>;
        std::vector<std::optional<Shape>> entries(f.code_count);
        auto merge = [&](std::uint32_t target) {
            auto &entry = entries[target - f.code_offset];
            Shape shape{stack, protection};
            if (entry)
                return *entry == shape;
            entry = std::move(shape);
            return true;
        };
        bool fallthrough = true;
        for (auto pc = f.code_offset; pc < end; ++pc) {
            auto &entry = entries[pc - f.code_offset];
            if (!fallthrough && entry) {
                stack = entry->first;
                protection = entry->second;
            } else if (!fallthrough) {
                stack.clear();
                protection.clear();
            }
            if (!merge(pc))
                return nullptr;
            fallthrough = true;
            const auto &i = program.code[pc];
            if ((i.opcode == O::push_local || i.opcode == O::pop_local) &&
                protection_depth[pc - f.code_offset] != protection.size())
                return nullptr;
            switch (i.opcode) {
            case O::push_local:
                if (!locals[i.a] || protection.size() == 64)
                    return nullptr;
                protection.push_back(locals[i.a]);
                protection_slots =
                    std::max(protection_slots, static_cast<std::uint32_t>(protection.size()));
                break;
            case O::pop_local:
                if (protection.empty() || (locals[i.a] && locals[i.a] != protection.back()))
                    return nullptr;
                locals[i.a] = protection.back();
                protection.pop_back();
                break;
            case O::nop:
                break;
            case O::constant: {
                const auto kind = jit_detail::scalar_kind(program.constants[i.a]);
                if (!kind)
                    return nullptr;
                stack.push_back(kind);
                break;
            }
            case O::checked_unsigned: {
                const auto right = pop();
                const auto left = i.a == 0 ? right : pop();
                const auto result = jit_detail::unsigned_result(i, left, right);
                if (!result)
                    return nullptr;
                operand_kinds[pc - f.code_offset] = {left, right};
                stack.push_back(result);
                break;
            }
            case O::LLCL:
                if (!locals[i.a])
                    return nullptr;
                stack.push_back(locals[i.a]);
                break;
            case O::SLCL: {
                if (stack.empty())
                    return nullptr;
                auto type = stack.back();
                if (locals[i.a] && locals[i.a] != type)
                    return nullptr;
                locals[i.a] = type;
                if (!(i.flags & bytecode::local_store_keep_flag))
                    pop();
                break;
            }
            case O::pop:
                if (!pop())
                    return nullptr;
                break;
            case O::ADD:
            case O::subtract:
            case O::multiply:
                if (pop() != 1 || pop() != 1)
                    return nullptr;
                stack.push_back(1);
                break;
            case O::negate:
                if (pop() != 1)
                    return nullptr;
                stack.push_back(1);
                break;
            case O::equal:
            case O::not_equal:
            case O::less:
            case O::less_equal:
            case O::greater:
            case O::greater_equal: {
                auto right = pop(), left = pop();
                if (!right || right != left)
                    return nullptr;
                operand_kinds[pc - f.code_offset] = {left, right};
                stack.push_back(2);
                break;
            }
            case O::LADD:
            case O::LSUB:
            case O::LMUL:
                if (locals[i.a] != 1 || locals[i.b] != 1 ||
                    (locals[i.c] && locals[i.c] != 1)) {
                    return nullptr;
                }
                locals[i.c] = 1;
                break;
            case O::LEQ:
            case O::LNE:
            case O::LLT:
            case O::LLE:
            case O::LGT:
            case O::LGE:
                if (!locals[i.a] || locals[i.a] != locals[i.b] ||
                    (locals[i.c] && locals[i.c] != 2)) {
                    return nullptr;
                }
                locals[i.c] = 2;
                break;
            case O::BR:
                if (pop() != 2 || i.a < f.code_offset || i.a >= end || i.b < f.code_offset ||
                    i.b >= end || !merge(i.a) || !merge(i.b))
                    return nullptr;
                fallthrough = false;
                break;
            case O::LIFJUMP:
                if (locals[i.a] != 2 || i.b < f.code_offset || i.b >= end || i.c < f.code_offset ||
                    i.c >= end || !merge(i.b) || !merge(i.c))
                    return nullptr;
                fallthrough = false;
                break;
            case O::jump:
                if (i.a < f.code_offset || i.a >= end || !merge(i.a))
                    return nullptr;
                fallthrough = false;
                break;
            case O::RET: {
                const auto kind = pop();
                const bool valid =
                    f.return_type == static_cast<unsigned>(TypeKind::integer)
                        ? kind == jit_detail::integer || kind == jit_detail::unsigned_integer
                        : f.return_type == static_cast<unsigned>(TypeKind::boolean)
                            ? kind == jit_detail::boolean : kind == jit_detail::floating;
                if (i.a != 1 || !valid || !stack.empty())
                    return nullptr;
                operand_kinds[pc - f.code_offset] = {kind, 0};
                fallthrough = false;
                break;
            }
            default:
                return nullptr;
            }
        }

        struct EmissionErrors : ErrorHandler {
            bool failed{};

            void handle_error(Error, const char *, BaseEmitter *) override {
                failed = true;
            }
        } errors;

        CodeHolder code;
        if (code.init(runtime.environment(), runtime.cpu_features()) != Error::kOk)
            return nullptr;
        code.set_error_handler(&errors);
        x86::Assembler a(&code);
        std::vector<bool> eligible(f.local_count);
        for (unsigned n = 0; n < f.local_count; ++n)
            eligible[n] = locals[n] != 0;
        const auto allocation = allocate_local_registers(program, f, eligible, JitLocalRegisters::capacity);
        // This backend has no parameters or VM state at entry. Any old local
        // value required by a CFG path would be an uninitialized read.
        if (!allocation.analyzed || std::any_of(allocation.entry_reads.begin(),
                                                allocation.entry_reads.end(), [](bool value) {
                                                    return value;
                                                }))
            return nullptr;
        const JitLocalRegisters registers(a, allocation.registers);
        registers.save();
        auto failed = a.new_label(), done = a.new_label();
        std::vector<Label> labels;
        for (auto pc = f.code_offset; pc < end; ++pc)
            labels.push_back(a.new_label());
        const auto frame =
            static_cast<std::uint32_t>(((f.local_count + 64 + protection_slots) * 8 + 15) & ~15u);
        a.sub(x86::rsp, frame);
        a.lea(x86::r10, x86::ptr(x86::rsp, f.local_count * 8));
        a.mov(x86::r11, jit_only ? INT64_MAX : 1000000);
        auto slot = [&](unsigned n) {
            return registers.slot(allocation.slots[n], x86::qword_ptr(x86::rsp, n * 8));
        };
        auto push = [&]() {
            a.lea(x86::r9, x86::ptr(x86::rsp, (f.local_count + 63) * 8));
            a.cmp(x86::r10, x86::r9);
            a.ja(failed);
            a.mov(x86::qword_ptr(x86::r10), x86::rax);
            a.add(x86::r10, 8);
        };
        auto load = [&](const x86::Gp &reg) {
            a.lea(x86::r9, x86::ptr(x86::rsp, f.local_count * 8 + 8));
            a.cmp(x86::r10, x86::r9);
            a.jb(failed);
            a.sub(x86::r10, 8);
            a.mov(reg, x86::qword_ptr(x86::r10));
        };
        auto bounds = [&]() {
            a.jo(failed);
        };
        auto arithmetic = [&](O op) {
            if (op == O::ADD || op == O::LADD)
                a.add(x86::rax, x86::r8);
            else if (op == O::LSUB || op == O::subtract)
                a.sub(x86::rax, x86::r8);
            else
                a.imul(x86::rax, x86::r8);
            bounds();
        };
        auto fuse_local_binary = [&](std::uint32_t pc) {
            const auto fused = match_local_binary(program, pc, end, leaders);
            if (!fused)
                return false;
            // The original sequence pushes twice. Keep its stack-limit check
            // and budget charge even though the operands never touch the stack.
            a.lea(x86::r9, x86::ptr(x86::rsp, (f.local_count + 62) * 8));
            a.cmp(x86::r10, x86::r9);
            a.ja(failed);
            registers.load(x86::rax, slot(fused->left));
            registers.load(x86::r8, slot(fused->right));
            if (fused->arithmetic())
                arithmetic(fused->operation);
            else
                jit_detail::emit_comparison(a, fused->operation, locals[fused->left]);
            registers.store(slot(fused->destination), x86::rax);
            for (unsigned offset = 1; offset <= 3; ++offset)
                a.bind(labels[pc + offset - f.code_offset]);
            return true;
        };
        for (auto pc = f.code_offset; pc < end; ++pc) {
            const auto &i = program.code[pc];
            a.bind(labels[pc - f.code_offset]);
            // Charge the same instruction budget once per basic block, not once per opcode.
            if (leaders.contains(pc)) {
                auto next = leaders.upper_bound(pc);
                auto stop = next == leaders.end() ? end : *next;
                a.sub(x86::r11, stop - pc);
                a.jle(failed);
            }
            if (fuse_local_binary(pc)) {
                pc += 3;
                continue;
            }
            // A same-slot load/store has no effect unless another edge enters the store.
            if (i.opcode == O::LLCL && pc + 1 < end) {
                const auto &next = program.code[pc + 1];
                if (next.opcode == O::SLCL && next.a == i.a &&
                    !(next.flags & bytecode::local_store_keep_flag) &&
                    !branch_targets.contains(pc + 1)) {
                    a.bind(labels[pc + 1 - f.code_offset]);
                    ++pc;
                    continue;
                }
            }
            switch (i.opcode) {
            case O::nop:
                break;
            case O::constant: {
                const auto &v = program.constants[i.a];
                a.mov(x86::rax, jit_detail::scalar_bits(v));
                push();
                break;
            }
            case O::checked_unsigned: {
                const auto [left, right] = operand_kinds[pc - f.code_offset];
                if (i.a != 0)
                    load(x86::r8);
                load(x86::rax);
                jit_detail::emit_unsigned(a, i, left, right, failed);
                push();
                break;
            }
            case O::LLCL:
                registers.load(x86::rax, slot(i.a));
                push();
                break;
            case O::push_local:
                registers.load(x86::rax, slot(i.a));
                a.mov(
                    x86::qword_ptr(x86::rsp,
                                   (f.local_count + 64 + protection_depth[pc - f.code_offset]) * 8),
                    x86::rax);
                break;
            case O::pop_local:
                a.mov(x86::rax,
                      x86::qword_ptr(
                          x86::rsp,
                          (f.local_count + 64 + protection_depth[pc - f.code_offset] - 1) * 8));
                registers.store(slot(i.a), x86::rax);
                break;
            case O::SLCL:
                if (i.flags & bytecode::local_store_keep_flag)
                    a.mov(x86::rax, x86::qword_ptr(x86::r10, -8));
                else
                    load(x86::rax);
                registers.store(slot(i.a), x86::rax);
                break;
            case O::pop:
                a.sub(x86::r10, 8);
                break;
            case O::ADD:
            case O::subtract:
            case O::multiply:
                load(x86::r8);
                load(x86::rax);
                arithmetic(i.opcode);
                push();
                break;
            case O::negate:
                load(x86::rax);
                a.neg(x86::rax);
                bounds();
                push();
                break;
            case O::equal:
            case O::not_equal:
            case O::less:
            case O::less_equal:
            case O::greater:
            case O::greater_equal:
                load(x86::r8);
                load(x86::rax);
                jit_detail::emit_comparison(a, i.opcode, operand_kinds[pc - f.code_offset].first);
                push();
                break;
            case O::LADD:
            case O::LSUB:
            case O::LMUL:
                registers.load(x86::rax, slot(i.a));
                registers.load(x86::r8, slot(i.b));
                arithmetic(i.opcode);
                registers.store(slot(i.c), x86::rax);
                break;
            case O::LEQ:
            case O::LNE:
            case O::LLT:
            case O::LLE:
            case O::LGT:
            case O::LGE:
                registers.load(x86::rax, slot(i.a));
                registers.load(x86::r8, slot(i.b));
                jit_detail::emit_comparison(a, i.opcode, locals[i.a]);
                registers.store(slot(i.c), x86::rax);
                break;
            case O::jump:
                if (i.a != pc + 1)
                    a.jmp(labels[i.a - f.code_offset]);
                break;
            case O::BR:
                load(x86::rax);
                a.test(x86::rax, x86::rax);
                if (i.a == pc + 1)
                    a.jz(labels[i.b - f.code_offset]);
                else {
                    a.jnz(labels[i.a - f.code_offset]);
                    if (i.b != pc + 1)
                        a.jmp(labels[i.b - f.code_offset]);
                }
                break;
            case O::LIFJUMP:
                registers.load(x86::rax, slot(i.a));
                a.test(x86::rax, x86::rax);
                if (i.b == pc + 1)
                    a.je(labels[i.c - f.code_offset]);
                else {
                    a.jne(labels[i.b - f.code_offset]);
                    if (i.c != pc + 1)
                        a.jmp(labels[i.c - f.code_offset]);
                }
                break;
            case O::RET:
                load(x86::rax);
#ifdef _WIN32
                a.mov(x86::qword_ptr(x86::rcx), x86::rax);
#else
                a.mov(x86::qword_ptr(x86::rdi), x86::rax);
#endif
                a.mov(x86::eax, operand_kinds[pc - f.code_offset].first);
                a.jmp(done);
                break;
            default:
                break;
            }
        }
        a.bind(failed);
        a.xor_(x86::eax, x86::eax);
        a.bind(done);
        a.add(x86::rsp, frame);
        registers.restore();
        a.ret();
        if (errors.failed)
            return nullptr;
        Native result = nullptr;
        if (runtime.add(&result, &code) != Error::kOk)
            return nullptr;
        return result;
#else
        (void)index;
        return nullptr;
#endif
    }
};

ExecutionEngine::ExecutionEngine(bytecode::Program p, const std::filesystem::path &directory,
                                 std::vector<std::string> args, bool jit_only, JitClock clock)
    : impl_(std::make_unique<Impl>(std::move(p), directory, std::move(args), std::move(clock),
                                   jit_only)) {
    if (!jit_only)
        impl_->fallback.set_execution_hooks(impl_->adaptive.hooks());
}

ExecutionEngine::~ExecutionEngine() = default;

bool ExecutionEngine::last_call_native() const noexcept {
    return impl_->native;
}

std::vector<JitProfile> ExecutionEngine::jit_profiles() const {
    return impl_->adaptive.profiles();
}

void ExecutionEngine::collect_jit() {
    impl_->adaptive.collect();
}

Value ExecutionEngine::call(std::string_view name, const std::vector<Value> &args) {
    impl_->native = false;
    impl_->adaptive.reset_native();
    auto it = std::find_if(impl_->program.functions.begin(), impl_->program.functions.end(),
                           [&](const auto &f) {
                               return f.name == name;
                           });
    if (name == "main" && (impl_->program.flags & bytecode::stripped_symbols_flag))
        it = impl_->program.functions.begin() + impl_->program.entry_function;
    if (args.empty() && it != impl_->program.functions.end()) {
        auto index = static_cast<std::uint32_t>(it - impl_->program.functions.begin());
        const bool hot =
            std::find(impl_->program.strings.begin(), impl_->program.strings.end(),
                      "@axiom.hint|" + it->symbol + "|hot") != impl_->program.strings.end();
        if (!impl_->jit_only && !hot && impl_->adaptive.has_control_flow(index)) {
            auto result = impl_->fallback.call(name, args);
            impl_->native = impl_->adaptive.used_native();
            return result;
        }
        auto [entry, inserted] = impl_->compiled.emplace(index, nullptr);
        if (inserted)
            entry->second = impl_->compile(index);
        std::int64_t result{};
        if (entry->second) {
            const auto kind = entry->second(&result);
            if (kind) {
                impl_->native = true;
                return jit_detail::scalar_value(kind, result);
            }
        }
    }
    if (impl_->jit_only)
        throw SourceError(
            "native JIT unsupported or native safety check failed; VM fallback disabled: " +
            std::string(name));
    auto result = impl_->fallback.call(name, args);
    impl_->native = impl_->adaptive.used_native();
    return result;
}
} // namespace axiom
