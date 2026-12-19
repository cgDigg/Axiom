#include "axiom/jit.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
void require(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}

axiom::JitProfile loop_profile(const axiom::ExecutionEngine &engine) {
    const auto profiles = engine.jit_profiles();
    const auto found = std::find_if(profiles.begin(), profiles.end(), [](const auto &p) {
        return p.loop;
    });
    require(found != profiles.end(), "loop profile missing");
    return *found;
}

axiom::JitProfile side_profile(const axiom::ExecutionEngine &engine, bool side) {
    const auto profiles = engine.jit_profiles();
    const auto found = std::find_if(profiles.begin(), profiles.end(), [&](const auto &p) {
        return !p.loop && p.side == side;
    });
    require(found != profiles.end(), "branch profile missing");
    return *found;
}

std::int64_t call(axiom::ExecutionEngine &engine, std::string_view name, std::int64_t n) {
    return std::get<std::int64_t>(engine.call(name == "main" ? "run" : name, {n}));
}

axiom::bytecode::Program compile(std::string source) {
    const auto position = source.find("func main:");
    if (position != std::string::npos)
        source.replace(position, 10, "func run:");
    source += "\nfunc main:int(){return 0;}";
    return axiom::compile_source(source);
}
} // namespace

int main() {
#if !defined(_M_X64) && !defined(__x86_64__)
    return 77;
#else
    try {
        auto now = std::chrono::steady_clock::time_point{};
        const auto clock = [&] {
            return now;
        };
        const auto dir = std::filesystem::current_path();
        auto program = compile("func main:int(n:int){value i:int=0;while i<n;{i+=1;}return i;}");
        auto invalid = program;
        invalid.functions.front().code_count = UINT32_MAX;
        bool invalid_rejected = false;
        try {
            axiom::AdaptiveJit bad(invalid, clock);
        } catch (const axiom::bytecode::FormatError &) {
            invalid_rejected = true;
        }
        require(invalid_rejected, "profiling inspected unverified bytecode");
        axiom::ExecutionEngine engine(program, dir, {}, false, clock);
        require(call(engine, "main", 30) == 30, "VM warmup result mismatch");
        require(!engine.last_call_native() && loop_profile(engine).executions == 30,
                "JIT compiled before iteration 31");
        require(call(engine, "main", 1) == 1 && engine.last_call_native(),
                "iteration 31 did not enter native region");
        auto profile = loop_profile(engine);
        const auto compiled = profile.compilations;
        require(compiled > 0 && profile.cached_regions > 0, "native region was not cached");
        now += std::chrono::seconds(29);
        engine.collect_jit();
        require(loop_profile(engine).cached_regions > 0, "code expired before 30 idle seconds");
        require(call(engine, "main", 1) == 1 && engine.last_call_native(),
                "reentry did not reuse JIT");
        const auto reused = loop_profile(engine).compilations;
        require(reused >= compiled, "compilation counters regressed");
        require(call(engine, "main", 1) == 1 && loop_profile(engine).compilations == reused,
                "steady reentry recompiled machine code");
        now += std::chrono::seconds(30);
        engine.collect_jit();
        require(!loop_profile(engine).cached_regions && loop_profile(engine).evictions > 0,
                "idle code was not released");
        require(call(engine, "main", 1) == 1 && loop_profile(engine).compilations > reused,
                "expired loop did not recompile");
        require(call(engine, "main", 1000005) == 1000005,
                "native loop budget did not resume in VM");
        require(loop_profile(engine).executions == 1000039,
                "native loop iteration accounting lost a yielded iteration");

        auto branches = compile("func choose:int(n:int){if n>0;{return n+1;}else{return n+2;}}");
        axiom::ExecutionEngine branch_engine(branches, dir, {}, false, clock);
        for (int n = 0; n < 5; ++n)
            require(call(branch_engine, "choose", 1) == 2, "branch warmup mismatch");
        require(!side_profile(branch_engine, true).cached_regions,
                "branch compiled with only 5 observations");
        require(call(branch_engine, "choose", 1) == 2 &&
                    side_profile(branch_engine, true).cached_regions,
                "6th hot observation did not compile");
        for (int n = 0; n < 24; ++n)
            require(call(branch_engine, "choose", 0) == 2, "false-side result mismatch");
        require(side_profile(branch_engine, true).cached_regions,
                "exactly 20 percent incorrectly evicted");
        require(call(branch_engine, "choose", 0) == 2 &&
                    !side_profile(branch_engine, true).cached_regions,
                "below 20 percent did not evict");
        require(side_profile(branch_engine, false).cached_regions,
                "false side did not compile independently");

        axiom::ExecutionEngine forty(branches, dir, {}, false, clock);
        for (int n = 0; n < 6; ++n)
            (void)call(forty, "choose", 0);
        for (int n = 0; n < 3; ++n)
            (void)call(forty, "choose", 1);
        require(!side_profile(forty, true).cached_regions, "below 40 percent compiled");
        (void)call(forty, "choose", 1);
        require(side_profile(forty, true).cached_regions, "exactly 40 percent failed to compile");
        for (int n = 0; n < 3; ++n)
            (void)call(forty, "choose", 0);
        const auto before = side_profile(forty, true).native_entries;
        (void)call(forty, "choose", 1);
        require(side_profile(forty, true).native_entries > before,
                "cached code was not reused in 20-40 percent hysteresis band");

        // Advance the injected clock during active execution, far beyond 30s.
        auto ticking = std::chrono::steady_clock::time_point{};
        axiom::ExecutionEngine active(program, dir, {}, false, [&] {
            ticking += std::chrono::seconds(1);
            return ticking;
        });
        require(call(active, "main", 100) == 100, "active-loop execution failed");
        require(loop_profile(active).cached_regions && loop_profile(active).evictions == 0,
                "executing loop code was expired");
        require(loop_profile(active).executions == 100, "native loop iterations were not profiled");

        auto guarded = compile(R"(
func main:int(n:int){
 value i:int=0;
 while i<n;{
   i+=1;
   if i==31;{
     value x:int=9223372036854775807;
     try {i+=1;value y:int=x+1;i+=y;}catch(Error){return i;}
   }
 }
 return i;
})");
        axiom::ExecutionEngine guards(guarded, dir, {}, false, clock);
        const auto guard_result = call(guards, "main", 40);
        if (guard_result != 32)
            std::cerr << "guard result=" << guard_result << '\n';
        require(guard_result == 32, "guard fallback replayed or lost completed writes");
        auto profiles = guards.jit_profiles();
        require(std::any_of(profiles.begin(), profiles.end(),
                            [](const auto &p) {
                                return p.failures > 0;
                            }),
                "native guard failure was not tested");
        axiom::VirtualMachine vm(guarded, dir);
        require(std::get<std::int64_t>(vm.call("run", {std::int64_t{40}})) == 32,
                "VM/JIT error handling diverged");

        auto cold =
            compile("@unhot func main:int(n:int){value i:int=0;while i<n;{i+=1;}return i;}");
        axiom::ExecutionEngine cold_engine(cold, dir, {}, false, clock);
        require(call(cold_engine, "main", 100) == 100 && !cold_engine.last_call_native(),
                "cold annotation was ignored");
        auto objects = compile(
            "import std;func main:int(n:int){value i:int=0;while i<n;{value s:string=string(i);i+=1;}return i;}");
        axiom::ExecutionEngine mixed(objects, dir, {}, false, clock);
        require(call(mixed, "main", 40) == 40 && mixed.last_call_native(),
                "unsupported instructions prevented scalar region execution");
        auto breaks = compile(
            "func main:int(n:int){value a:int=0;value b:int=0;while true;{if b==5;{break;}while true;{if a==n;{break;}a++;}b++;}return a;}");
        axiom::ExecutionEngine break_engine(breaks, dir, {}, false, clock);
        require(call(break_engine, "main", 100005) == 100005, "break-loop native transfer failed");
        auto break_profiles = break_engine.jit_profiles();
        require(std::any_of(break_profiles.begin(), break_profiles.end(),
                            [](const auto &p) {
                                return p.loop && p.native_entries > 0 && p.native_entries < 100;
                            }),
                "break loop still dispatched every iteration through VM");
        axiom::ExecutionEngine background(breaks, dir);
        bool background_native = false;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        do {
            require(call(background, "main", 100005) == 100005,
                    "background compilation changed VM state");
            background_native = background.last_call_native();
            std::this_thread::yield();
        } while (!background_native && std::chrono::steady_clock::now() < deadline);
        require(background_native, "background workers never published native code");
        auto long_loop =
            axiom::compile_source("func main:int(){value i:int=0;while i<1000005;{i++;}return i;}");
        axiom::ExecutionEngine strict_long(long_loop, dir, {}, true);
        require(std::get<std::int64_t>(strict_long.call("main")) == 1000005 &&
                    strict_long.last_call_native(),
                "strict JIT rejected a valid long-running loop");
        std::cout << "adaptive loop/branch JIT, expiry and precise fallback tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
#endif
}
