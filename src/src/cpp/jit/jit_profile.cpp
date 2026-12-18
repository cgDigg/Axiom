/*
 * Module: Profiles hot loops and branches, schedules native compilation and
 * manages execution and eviction of compiled regions.
 */

#include "axiom/jit_profile.hpp"
#include "axiom/register_allocation.hpp"
#include "jit_local_registers.hpp"
#include "jit_superinstructions.hpp"
#include <algorithm>
#include <array>
#include <mutex>
#include <set>
#include <thread>
#include <condition_variable>
#include <unordered_map>
#include <deque>

namespace axiom {
namespace {
using O = bytecode::OpCode;
using Time = std::chrono::steady_clock::time_point;

int scalar_type(const Value &value) {
    if (std::holds_alternative<std::int64_t>(value))
        return 1;
    if (std::holds_alternative<bool>(value))
        return 2;
    return 0;
}

/*
 * The two vectors describe the scalar kinds expected at entry and at each
 * recorded resume point.
 */
struct Shape {
    std::vector<int> locals, stack;
    bool operator==(const Shape &) const = default;
};

/*
 * Stores the native code and execution shape associated with one compiled
 * region.
 */
struct Region {
    using Native = std::uint32_t (*)(std::int64_t *, std::int64_t *, std::uint64_t *);
    std::uint32_t start{};
    /*
     * Compiled code assumes this exact shape of the VM locals and operand
     * stack.
     */
    Shape input;
    std::uint32_t exit_pc{};
    /*
     * Maps native exit PCs to the VM state shape needed for safe resumption.
     */
    std::unordered_map<std::uint32_t, Shape> resumes;
    bool whole_loop{};
    std::size_t register_locals{};
    Native native{};
};

/*
 * Tracks observations for a candidate JIT region independently of other branch
 * or loop sites.
 */
struct Site {
    JitProfile stats;
    std::uint32_t entry{}, begin{}, end{};
    bool eligible{true};
    /*
     * An active site must retain executable memory until all users have left.
     */
    unsigned active{};
    /*
     * Idle time is used to expire compiled code after execution has left the
     * site.
     */
    Time idle{};
    std::vector<Region> regions;
    /*
     * Invalidates pending compilation jobs when the site is retired or
     * replaced.
     */
    std::uint64_t generation{};
};

/*
 * Tracks profiling state for one active interpreted invocation.
 */
struct Frame {
    std::uint32_t function{};
    std::set<std::size_t> loops;
    std::optional<std::size_t> branch;
};
} // namespace

/*
 * Owns profiling counters and compiled regions for a single execution engine.
 */
struct AdaptiveJit::Impl {
    const bytecode::Program &program;
    asmjit::JitRuntime runtime;
    JitClock clock;
    mutable std::mutex mutex;
    std::condition_variable wake;
    bool stopping{}, native{};
    std::thread reaper;
    std::vector<std::thread> workers;
    std::mutex compiler_mutex;

    /*
     * The worker receives a snapshot of the site and input shape. Publication
     * must check its generation.
     */
    struct Job {
        std::size_t owner{};
        std::uint64_t generation{};
        std::uint32_t function{}, pc{};
        Shape input;
        std::optional<Site> loop;
    };

    std::deque<Job> jobs;
    bool asynchronous{};
    std::vector<Site> sites;
    std::vector<Frame> frames;
    std::set<std::uint32_t> control;
    std::set<std::uint32_t> leaders;

    Impl(const bytecode::Program &p, JitClock now) : program(p), clock(std::move(now)) {
        bytecode::verify(p);
        const bool real_clock = !clock;
        asynchronous = real_clock;
        if (!clock)
            clock = [] {
                return std::chrono::steady_clock::now();
            };
        for (std::uint32_t fi = 0; fi < p.functions.size(); ++fi) {
            const auto &f = p.functions[fi];
            const auto end = f.code_offset + f.code_count;
            const bool cold = std::find(p.strings.begin(), p.strings.end(),
                                        "@axiom.hint|" + f.symbol + "|unhot") != p.strings.end();
            std::set<std::uint32_t> loop_conditions;
            for (auto pc = f.code_offset; pc < end; ++pc) {
                const auto &i = p.code[pc];
                if (i.opcode == O::jump || i.opcode == O::BR || i.opcode == O::LIFJUMP)
                    control.insert(fi);
                if (i.opcode != O::jump || i.a > pc)
                    continue;
                auto entry = i.a;
                for (auto q = i.a; q < pc; ++q) {
                    const auto &condition = p.code[q];
                    if (condition.opcode == O::BR && condition.a > q && condition.a <= pc &&
                        condition.b > pc) {
                        entry = condition.a;
                        loop_conditions.insert(q);
                        break;
                    }
                    if (condition.opcode == O::LIFJUMP && condition.b > q && condition.b <= pc &&
                        condition.c > pc) {
                        entry = condition.b;
                        loop_conditions.insert(q);
                        break;
                    }
                }
                auto existing = std::find_if(sites.begin(), sites.end(), [&](const auto &s) {
                    return s.stats.loop && s.stats.function == fi && s.begin == i.a;
                });
                if (existing != sites.end()) {
                    existing->end = std::max(existing->end, pc + 1);
                    continue;
                }
                Site site;
                site.stats.function = fi;
                site.stats.instruction = i.a;
                site.stats.loop = true;
                site.entry = entry;
                site.begin = i.a;
                site.end = pc + 1;
                site.eligible = !cold;
                site.idle = clock();
                sites.push_back(std::move(site));
            }
            for (auto pc = f.code_offset; pc < end; ++pc) {
                const auto &i = p.code[pc];
                if (i.opcode == O::jump)
                    leaders.insert(i.a);
                if (i.opcode != O::BR && i.opcode != O::LIFJUMP)
                    continue;
                const auto yes = i.opcode == O::BR ? i.a : i.b, no = i.opcode == O::BR ? i.b : i.c;
                leaders.insert(yes);
                leaders.insert(no);
                for (bool side : {false, true}) {
                    Site site;
                    site.stats.function = fi;
                    site.stats.instruction = pc;
                    site.stats.side = side;
                    site.entry = side ? yes : no;
                    site.begin = site.entry;
                    site.end = end;
                    site.eligible = !cold && !loop_conditions.contains(pc);
                    site.idle = clock();
                    sites.push_back(std::move(site));
                }
            }
        }
        // Real-time eviction also works while the caller is idle. An injected clock
        // is polled explicitly, keeping tests deterministic and free of sleeps.
        if (real_clock)
            reaper = std::thread([this] {
                std::unique_lock lock(mutex);
                while (!wake.wait_for(lock, std::chrono::milliseconds(100), [this] {
                    return stopping;
                }))
                    collect_locked();
            });
        if (real_clock)
            for (unsigned n = 0; n < 2; ++n)
                workers.emplace_back([this] {
                    work();
                });
    }

    ~Impl() {
        {
            std::lock_guard lock(mutex);
            stopping = true;
            wake.notify_all();
        }
        if (reaper.joinable())
            reaper.join();
        for (auto &worker : workers)
            if (worker.joinable())
                worker.join();
        for (auto &site : sites)
            release(site);
    }

    /*
     * Release compiled regions and invalidate jobs that still refer to the old
     * generation.
     */
    void release(Site &site) {
        std::lock_guard compiler_lock(compiler_mutex);
        ++site.generation;
        bool released = false;
        for (auto &region : site.regions)
            if (region.native) {
                (void)runtime.release(region.native);
                released = true;
            }
        site.regions.clear();
        site.stats.cached_regions = 0;
        if (released)
            ++site.stats.evictions;
    }

    /*
     * Wait for queued compilation work and publish a completed region only
     * while its owner is still valid.
     */
    void work() {
        for (;;) {
            Job job;
            {
                std::unique_lock lock(mutex);
                wake.wait(lock, [&] {
                    return stopping || !jobs.empty();
                });
                if (stopping)
                    return;
                job = std::move(jobs.front());
                jobs.pop_front();
                if (sites[job.owner].generation != job.generation)
                    continue;
            }
            Region code;
            try {
                if (job.loop)
                    code = compile(job.function, job.pc, job.input, &*job.loop);
                if (!code.native)
                    code = compile(job.function, job.pc, job.input);
            } catch (const std::exception &) {
                code.start = job.pc;
                code.input = job.input;
            }
            std::lock_guard lock(mutex);
            auto &site = sites[job.owner];
            auto found =
                std::find_if(site.regions.begin(), site.regions.end(), [&](const auto &region) {
                    return region.start == job.pc && region.input == job.input;
                });
            if (stopping || site.generation != job.generation || found == site.regions.end()) {
                if (code.native) {
                    std::lock_guard compiler_lock(compiler_mutex);
                    (void)runtime.release(code.native);
                }
                continue;
            }
            if (code.native) {
                ++site.stats.compilations;
                site.stats.register_locals =
                    std::max(site.stats.register_locals, code.register_locals);
                ++site.stats.cached_regions;
                site.idle = clock();
            }
            *found = std::move(code);
        }
    }

    /*
     * Perform eviction with the shared profile state locked.
     */
    void collect_locked() {
        const auto now = clock();
        for (auto &site : sites)
            if (!site.active && !site.regions.empty() &&
                now - site.idle >= std::chrono::seconds(30))
                release(site);
    }

    /*
     * Maintain invocation-specific loop and branch observations across nested
     * calls.
     */
    void frame(std::uint32_t fi, bool enter) {
        std::lock_guard lock(mutex);
        if (enter) {
            collect_locked();
            frames.push_back({fi, {}, std::nullopt});
            return;
        }
        const auto now = clock();
        for (auto index : frames.back().loops) {
            auto &site = sites[index];
            if (--site.active == 0)
                site.idle = now;
        }
        frames.pop_back();
        collect_locked();
    }

    /*
     * Record each branch outcome for its own side of the prediction
     * statistics.
     */
    void branch(std::uint32_t fi, std::uint32_t pc, bool taken) {
        std::lock_guard lock(mutex);
        frames.back().branch.reset();
        for (std::size_t n = 0; n < sites.size(); ++n) {
            auto &site = sites[n];
            if (site.stats.loop || site.stats.function != fi || site.stats.instruction != pc)
                continue;
            ++site.stats.observations;
            if (site.stats.side == taken) {
                ++site.stats.executions;
                frames.back().branch = n;
            }
            // Strictly below 20%; equality keeps the existing code (hysteresis).
            if (static_cast<long double>(site.stats.executions) <
                static_cast<long double>(site.stats.observations) * 0.2L)
                release(site);
        }
    }

    Region compile(std::uint32_t fi, std::uint32_t start, const Shape &input,
                   const Site *loop = nullptr) {
        Region result;
        result.start = start;
        result.input = input;
#if defined(_M_X64) || defined(__x86_64__)
        using namespace asmjit;
        if (input.locals.size() > 128 || input.stack.size() > 64 ||
            std::find(input.stack.begin(), input.stack.end(), 0) != input.stack.end())
            return result;
        CodeHolder code;
        if (code.init(runtime.environment(), runtime.cpu_features()) != Error::kOk)
            return result;

        struct Errors : ErrorHandler {
            bool failed{};

            void handle_error(Error, const char *, BaseEmitter *) override {
                failed = true;
            }
        } errors;

        code.set_error_handler(&errors);
        x86::Assembler a(&code);
#ifdef _WIN32
        const auto local_base = x86::rcx, stack_base = x86::rdx;
#else
        const auto local_base = x86::rdi, stack_base = x86::rsi;
#endif
        auto state = input;
        std::vector<std::pair<std::uint32_t, Shape>> edges;
        const auto &f = program.functions[fi];
        const auto begin = loop ? loop->begin : start;
        const auto end = loop ? loop->end : f.code_offset + f.code_count;
        std::vector<bool> eligible(f.local_count);
        for (std::size_t n = 0; n < input.locals.size(); ++n)
            eligible[n] = input.locals[n] != 0;
        // OSR exposes the full local state to the VM. Keep distinct cached slots
        // distinct, including dead debug values, until the next region exit.
        const auto allocation = allocate_local_registers(program, f, eligible,
                                                         JitLocalRegisters::capacity, true);
        result.register_locals = allocation.assigned;
        const JitLocalRegisters registers(a, allocation.registers);
        registers.save();
        auto backing_slot = [&](std::size_t n) {
            return x86::qword_ptr(local_base, static_cast<int>(n * 8));
        };
        auto local = [&](std::size_t n) {
            const int index = allocation.analyzed ? allocation.slots[n] : -1;
            return registers.slot(index, backing_slot(n));
        };
        for (std::size_t n = 0; n < allocation.slots.size(); ++n) {
            if (allocation.slots[n] >= 0) {
                a.mov(x86::rax, backing_slot(n));
                registers.store(local(n), x86::rax);
            }
        }
        const auto epilogue = a.new_label();
        std::vector<Label> labels;
        if (loop) {
            if (!input.stack.empty() || end - begin > 256)
                return result;
            for (auto q = begin; q < end; ++q)
                labels.push_back(a.new_label());
#ifdef _WIN32
            a.mov(x86::r11, x86::r8);
#else
            a.mov(x86::r11, x86::rdx);
#endif
            a.mov(x86::r10, 0);
            a.jmp(labels[start - begin]);
            result.whole_loop = true;
        }
        std::vector<std::pair<Label, std::uint32_t>> failures;
        auto operand = [&](std::size_t n) {
            return x86::qword_ptr(stack_base, static_cast<int>(n * 8));
        };
        auto compare = [&](O op) {
            a.cmp(x86::rax, x86::r8);
            if (op == O::equal || op == O::LEQ)
                a.sete(x86::al);
            else if (op == O::not_equal || op == O::LNE)
                a.setne(x86::al);
            else if (op == O::less || op == O::LLT)
                a.setl(x86::al);
            else if (op == O::less_equal || op == O::LLE)
                a.setle(x86::al);
            else if (op == O::greater || op == O::LGT)
                a.setg(x86::al);
            else
                a.setge(x86::al);
            a.movzx(x86::eax, x86::al);
        };
        auto bounds = [&](const Label &failed) {
            a.jo(failed);
            a.mov(x86::r9, 4294967296ll);
            a.cmp(x86::rax, x86::r9);
            a.jg(failed);
            a.neg(x86::r9);
            a.cmp(x86::rax, x86::r9);
            a.jl(failed);
        };
        auto pc = begin;
        for (; pc < end && (loop || pc - start < 64); ++pc) {
            if (!loop && pc != start && leaders.contains(pc))
                break;
            if (loop) {
                a.bind(labels[pc - begin]);
                if (pc == start) {
                    const auto available = a.new_label();
                    a.cmp(x86::r10, 1000000);
                    a.jb(available);
                    // The VM will execute the next body entry after this yield.
                    a.inc(x86::r10);
                    a.mov(x86::qword_ptr(stack_base, 63 * 8), x86::r10);
                    a.mov(x86::eax, pc);
                    a.jmp(epilogue);
                    a.bind(available);
                    a.inc(x86::r10);
                    a.mov(x86::qword_ptr(stack_base, 63 * 8), x86::r10);
                }
            }
            result.resumes.emplace(pc, state);
            const auto &i = program.code[pc];
            const auto depth = state.stack.size();
            // A region can be entered at start even when the loop header is earlier.
            const auto fusion_end = loop ? (pc < start ? start : end) : start + std::min(end - start, 64u);
            const auto fused = match_local_binary(program, pc, fusion_end, leaders);
            if (fused && depth + 2 <= (loop ? 63u : 64u) &&
                state.locals[fused->left] != 0 &&
                state.locals[fused->left] == state.locals[fused->right] &&
                (!fused->arithmetic() || state.locals[fused->left] == 1)) {
                registers.load(x86::rax, local(fused->left));
                registers.load(x86::r8, local(fused->right));
                if (fused->arithmetic()) {
                    // On failure, the original slots and stack are intact.
                    // Resume at the first load to let the VM report the fault.
                    const auto failed = a.new_label();
                    failures.emplace_back(failed, pc);
                    if (fused->operation == O::ADD)
                        a.add(x86::rax, x86::r8);
                    else
                        a.imul(x86::rax, x86::r8);
                    bounds(failed);
                } else {
                    compare(fused->operation);
                }
                registers.store(local(fused->destination), x86::rax);
                state.locals[fused->destination] = fused->arithmetic() ? 1 : 2;
                if (loop)
                    for (unsigned offset = 1; offset <= 3; ++offset)
                        a.bind(labels[pc + offset - begin]);
                pc += 3;
                continue;
            }
            const bool binary = i.opcode == O::ADD || i.opcode == O::multiply;
            const bool cmp = i.opcode == O::equal || i.opcode == O::not_equal ||
                             i.opcode == O::less || i.opcode == O::less_equal ||
                             i.opcode == O::greater || i.opcode == O::greater_equal;
            const bool slot_binary =
                i.opcode == O::LADD || i.opcode == O::LSUB || i.opcode == O::LMUL;
            const bool slot_cmp = i.opcode == O::LEQ || i.opcode == O::LNE || i.opcode == O::LLT ||
                                  i.opcode == O::LLE || i.opcode == O::LGT || i.opcode == O::LGE;
            if (binary && (depth < 2 || state.stack[depth - 1] != 1 || state.stack[depth - 2] != 1))
                break;
            if (cmp && (depth < 2 || !state.stack[depth - 1] ||
                        state.stack[depth - 1] != state.stack[depth - 2]))
                break;
            if ((slot_binary || slot_cmp) &&
                (i.a >= state.locals.size() || i.b >= state.locals.size() ||
                 i.c >= state.locals.size() || !state.locals[i.a] ||
                 state.locals[i.a] != state.locals[i.b] || (slot_binary && state.locals[i.a] != 1)))
                break;
            if ((i.opcode == O::LLCL || i.opcode == O::constant) && depth == (loop ? 63u : 64u))
                break;
            if (i.opcode == O::LLCL && (i.a >= state.locals.size() || !state.locals[i.a]))
                break;
            if (i.opcode == O::SLCL && (i.a >= state.locals.size() || !depth))
                break;
            if ((i.opcode == O::pop || i.opcode == O::negate) && !depth)
                break;
            if (i.opcode == O::negate && state.stack.back() != 1)
                break;
            if (i.opcode == O::constant &&
                (!std::holds_alternative<std::int64_t>(program.constants[i.a]) &&
                 !std::holds_alternative<bool>(program.constants[i.a])))
                break;
            // A nested backedge is compiled as its own loop, so each loop keeps
            // its own iteration budget and entry counters.
            const bool loop_jump = loop && i.opcode == O::jump && (i.a > pc || i.a == begin);
            const bool loop_branch =
                loop &&
                ((i.opcode == O::BR && depth == 1 && state.stack.back() == 2) ||
                 (i.opcode == O::LIFJUMP && i.a < state.locals.size() && state.locals[i.a] == 2));
            if (i.opcode != O::nop && i.opcode != O::constant && i.opcode != O::LLCL &&
                i.opcode != O::SLCL && i.opcode != O::pop && i.opcode != O::negate && !binary &&
                !cmp && !slot_binary && !slot_cmp && !loop_jump && !loop_branch)
                break;
            auto failed = a.new_label();
            failures.emplace_back(failed, pc);
            auto transfer = [&](std::uint32_t target) {
                if (target >= begin && target < end) {
                    edges.emplace_back(target, state);
                    a.jmp(labels[target - begin]);
                } else {
                    edges.emplace_back(target, state);
                    a.mov(x86::eax, target);
                    a.jmp(epilogue);
                }
            };
            if (loop_jump) {
                if (!state.stack.empty())
                    break;
                transfer(i.a);
            } else if (loop_branch) {
                if (i.opcode == O::BR) {
                    a.mov(x86::rax, operand(depth - 1));
                    state.stack.pop_back();
                } else
                    registers.load(x86::rax, local(i.a));
                const auto yes = a.new_label();
                a.test(x86::rax, x86::rax);
                a.jnz(yes);
                a.inc(x86::qword_ptr(x86::r11, (pc - begin) * 16));
                transfer(i.opcode == O::BR ? i.b : i.c);
                a.bind(yes);
                a.inc(x86::qword_ptr(x86::r11, (pc - begin) * 16 + 8));
                transfer(i.opcode == O::BR ? i.a : i.b);
            } else if (i.opcode == O::constant) {
                const auto &value = program.constants[i.a];
                const bool boolean = std::holds_alternative<bool>(value);
                const auto scalar = boolean ? static_cast<std::int64_t>(std::get<bool>(value))
                                            : std::get<std::int64_t>(value);
                if (!boolean && (scalar < -4294967296ll || scalar > 4294967296ll)) {
                    failures.pop_back();
                    break;
                }
                a.mov(x86::rax, scalar);
                a.mov(operand(depth), x86::rax);
                state.stack.push_back(boolean ? 2 : 1);
            } else if (i.opcode == O::LLCL) {
                registers.load(x86::rax, local(i.a));
                a.mov(operand(depth), x86::rax);
                state.stack.push_back(state.locals[i.a]);
            } else if (i.opcode == O::SLCL) {
                a.mov(x86::rax, operand(depth - 1));
                registers.store(local(i.a), x86::rax);
                state.locals[i.a] = state.stack.back();
                if (!(i.flags & bytecode::local_store_keep_flag))
                    state.stack.pop_back();
            } else if (i.opcode == O::pop)
                state.stack.pop_back();
            else if (i.opcode == O::negate) {
                a.mov(x86::rax, operand(depth - 1));
                a.neg(x86::rax);
                bounds(failed);
                a.mov(operand(depth - 1), x86::rax);
            } else if (binary || cmp) {
                a.mov(x86::rax, operand(depth - 2));
                a.mov(x86::r8, operand(depth - 1));
                if (cmp)
                    compare(i.opcode);
                else {
                    if (i.opcode == O::ADD)
                        a.add(x86::rax, x86::r8);
                    else
                        a.imul(x86::rax, x86::r8);
                    bounds(failed);
                }
                a.mov(operand(depth - 2), x86::rax);
                state.stack.pop_back();
                state.stack.back() = cmp ? 2 : 1;
            } else if (slot_binary || slot_cmp) {
                registers.load(x86::rax, local(i.a));
                registers.load(x86::r8, local(i.b));
                if (slot_cmp)
                    compare(i.opcode);
                else {
                    if (i.opcode == O::LADD)
                        a.add(x86::rax, x86::r8);
                    else if (i.opcode == O::LSUB)
                        a.sub(x86::rax, x86::r8);
                    else
                        a.imul(x86::rax, x86::r8);
                    bounds(failed);
                }
                registers.store(local(i.c), x86::rax);
                state.locals[i.c] = slot_cmp ? 2 : 1;
            }
        }
        if (loop && (pc != end || state.locals != input.locals || !state.stack.empty()))
            return result;
        if (loop) {
            if (result.resumes.at(start) != input)
                return result;
            for (const auto &[target, shape] : edges) {
                const auto [entry, inserted] = result.resumes.emplace(target, shape);
                if (!inserted && entry->second != shape)
                    return result;
            }
        }
        if (pc == start)
            return result;
        result.exit_pc = pc;
        result.resumes.emplace(pc, state);
        a.mov(x86::eax, pc);
        a.jmp(epilogue);
        for (auto [label, offset] : failures) {
            a.bind(label);
            a.mov(x86::eax, offset);
            a.jmp(epilogue);
        }
        a.bind(epilogue);
        for (std::size_t n = 0; n < allocation.slots.size(); ++n) {
            if (allocation.slots[n] >= 0) {
                registers.load(x86::r8, local(n));
                a.mov(backing_slot(n), x86::r8);
            }
        }
        registers.restore();
        a.ret();
        if (errors.failed)
            return result;
        {
            std::lock_guard compiler_lock(compiler_mutex);
            if (runtime.add(&result.native, &code) != Error::kOk)
                result.native = nullptr;
        }
#else
        (void)fi;
        (void)loop;
#endif
        return result;
    }

    /*
     * Check whether the current VM state can enter a compiled region; restore
     * VM execution at the returned PC.
     */
    void region(std::uint32_t fi, std::uint32_t &pc, std::vector<Value> &locals,
                std::vector<Value> &stack) {
        if (!control.contains(fi))
            return;
        std::lock_guard lock(mutex);
        auto &frame = frames.back();
        const auto now = clock();
        for (auto it = frame.loops.begin(); it != frame.loops.end();) {
            auto &site = sites[*it];
            if (pc < site.begin || pc >= site.end) {
                if (--site.active == 0)
                    site.idle = now;
                it = frame.loops.erase(it);
            } else
                ++it;
        }
        std::optional<std::size_t> owner;
        for (std::size_t n = 0; n < sites.size(); ++n) {
            auto &site = sites[n];
            if (!site.stats.loop || site.stats.function != fi)
                continue;
            if (pc < site.begin || pc >= site.end)
                continue;
            if (!frame.loops.contains(n)) {
                frame.loops.insert(n);
                ++site.active;
            }
            if (pc == site.entry)
                ++site.stats.executions;
            if (site.eligible && site.stats.executions > 30)
                owner = n;
        }
        if (frame.branch) {
            const auto n = *frame.branch;
            auto &site = sites[n];
            if (pc == site.entry && site.eligible && site.stats.observations > 5 &&
                (site.stats.cached_regions ||
                 static_cast<long double>(site.stats.executions) >=
                     static_cast<long double>(site.stats.observations) * 0.4L))
                owner = n;
            frame.branch.reset();
        }
        collect_locked();
        if (!owner)
            return;
        auto &site = sites[*owner];
        Shape shape;
        for (const auto &v : locals)
            shape.locals.push_back(scalar_type(v));
        for (const auto &v : stack)
            shape.stack.push_back(scalar_type(v));
        auto found = std::find_if(site.regions.begin(), site.regions.end(), [&](const auto &r) {
            return r.start == pc && r.input == shape;
        });
        if (found == site.regions.end()) {
            if (!site.stats.loop && static_cast<long double>(site.stats.executions) <
                                        static_cast<long double>(site.stats.observations) * 0.4L)
                return;
            // Bound specialization storage even for functions with changing values/types.
            if (site.regions.size() >= 256)
                return;
            if (asynchronous) {
                if (jobs.size() >= 64)
                    return;
                Job job;
                job.owner = *owner;
                job.generation = site.generation;
                job.function = fi;
                job.pc = pc;
                job.input = shape;
                if (site.stats.loop && pc == site.entry) {
                    job.loop = Site{};
                    job.loop->begin = site.begin;
                    job.loop->end = site.end;
                    job.loop->entry = site.entry;
                }
                Region pending;
                pending.start = pc;
                pending.input = shape;
                site.regions.push_back(std::move(pending));
                jobs.push_back(std::move(job));
                wake.notify_all();
                return;
            }
            auto code =
                site.stats.loop && pc == site.entry ? compile(fi, pc, shape, &site) : Region{};
            if (!code.native)
                code = compile(fi, pc, shape);
            if (code.native) {
                ++site.stats.compilations;
                site.stats.register_locals =
                    std::max(site.stats.register_locals, code.register_locals);
                ++site.stats.cached_regions;
            }
            site.regions.push_back(std::move(code));
            found = std::prev(site.regions.end());
        }
        if (!found->native)
            return;
        std::array<std::int64_t, 128> raw_locals{};
        std::array<std::int64_t, 64> raw_stack{};
        for (std::size_t n = 0; n < locals.size(); ++n)
            if (shape.locals[n])
                raw_locals[n] = shape.locals[n] == 1 ? std::get<std::int64_t>(locals[n])
                                                     : std::get<bool>(locals[n]);
        for (std::size_t n = 0; n < stack.size(); ++n)
            raw_stack[n] =
                shape.stack[n] == 1 ? std::get<std::int64_t>(stack[n]) : std::get<bool>(stack[n]);
        ++site.active;
        std::array<std::uint64_t, 512> branch_counts{};
        const auto next = found->native(raw_locals.data(), raw_stack.data(), branch_counts.data());
        --site.active;
        if (!site.active)
            site.idle = clock();
        ++site.stats.native_entries;
        native = true;
        if (found->whole_loop) {
            const auto iterations = static_cast<std::uint64_t>(raw_stack[63]);
            if (iterations > 1)
                site.stats.executions += iterations - 1;
            if (next >= site.begin && next < site.end)
                ++site.stats.failures;
            for (auto &condition : sites) {
                if (condition.stats.loop || condition.stats.function != fi ||
                    condition.stats.instruction < site.begin ||
                    condition.stats.instruction >= site.end)
                    continue;
                const auto offset = (condition.stats.instruction - site.begin) * 2;
                condition.stats.observations += branch_counts[offset] + branch_counts[offset + 1];
                condition.stats.executions +=
                    branch_counts[offset + (condition.stats.side ? 1 : 0)];
                if (static_cast<long double>(condition.stats.executions) <
                    static_cast<long double>(condition.stats.observations) * 0.2L)
                    release(condition);
            }
        } else if (next < found->exit_pc)
            ++site.stats.failures;
        const auto &output = found->resumes.at(next);
        // Publish only successfully completed instructions. The failing instruction
        // has not changed its operands; VM resumes there, not at the region entry.
        for (std::size_t n = 0; n < locals.size(); ++n)
            if (output.locals[n])
                locals[n] =
                    output.locals[n] == 1 ? Value{raw_locals[n]} : Value{raw_locals[n] != 0};
        stack.resize(output.stack.size());
        for (std::size_t n = 0; n < stack.size(); ++n)
            stack[n] = output.stack[n] == 1 ? Value{raw_stack[n]} : Value{raw_stack[n] != 0};
        pc = next;
    }
};

AdaptiveJit::AdaptiveJit(const bytecode::Program &p, JitClock clock)
    : impl_(std::make_unique<Impl>(p, std::move(clock))) {
}

AdaptiveJit::~AdaptiveJit() = default;

VirtualMachine::ExecutionHooks AdaptiveJit::hooks() {
    return {[this](auto fi, auto enter) {
                impl_->frame(fi, enter);
            },
            [this](auto fi, auto &pc, auto &locals, auto &stack) {
                impl_->region(fi, pc, locals, stack);
            },
            [this](auto fi, auto pc, auto taken) {
                impl_->branch(fi, pc, taken);
            }, {}, {}, {}, {}};
}

std::vector<JitProfile> AdaptiveJit::profiles() const {
    std::lock_guard lock(impl_->mutex);
    std::vector<JitProfile> result;
    for (const auto &site : impl_->sites)
        result.push_back(site.stats);
    return result;
}

void AdaptiveJit::collect() {
    std::lock_guard lock(impl_->mutex);
    impl_->collect_locked();
}

bool AdaptiveJit::used_native() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->native;
}

void AdaptiveJit::reset_native() {
    std::lock_guard lock(impl_->mutex);
    impl_->native = false;
}

bool AdaptiveJit::has_control_flow(std::uint32_t fi) const {
    return impl_->control.contains(fi);
}
} // namespace axiom
