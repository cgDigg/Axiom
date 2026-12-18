#include "axiom/register_allocation.hpp"
#include "axiom/jit.hpp"
#include "axiom/aot.hpp"
#include "../../src/cpp/jit/jit_superinstructions.hpp"
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
void require(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}

axiom::bytecode::Program sequential() {
    using O = axiom::bytecode::OpCode;
    axiom::bytecode::Program p;
    p.functions.push_back({"main", "_Fmaini", 0, 0, 8, 2, 0, 0, 0});
    p.constants = {std::int64_t{7}, std::int64_t{42}};
    for (unsigned n = 0; n < 8; ++n) {
        p.code.push_back({O::constant, 0, 0, 0});
        p.code.push_back({O::SLCL, 0, 0, n});
        p.code.push_back({O::LLCL, 0, 0, n});
        p.code.push_back({O::pop});
    }
    p.code.push_back({O::constant, 0, 0, 1});
    p.code.push_back({O::RET, 0, 0, 1});
    p.functions[0].code_count = static_cast<unsigned>(p.code.size());
    axiom::bytecode::verify(p);
    return p;
}

axiom::bytecode::Program pressure() {
    using O = axiom::bytecode::OpCode;
    auto p = sequential();
    p.functions[0].local_count = 17;
    p.code.clear();
    p.constants.clear();
    for (unsigned n = 0; n < 17; ++n) {
        p.constants.emplace_back(static_cast<std::int64_t>(n + 1));
        p.code.push_back({O::constant, 0, 0, n});
        p.code.push_back({O::SLCL, 0, 0, n});
    }
    p.code.push_back({O::LLCL, 0, 0, 0});
    for (unsigned n = 1; n < 17; ++n) {
        p.code.push_back({O::LLCL, 0, 0, n});
        p.code.push_back({O::ADD});
        if (n == 1) {
            p.code.push_back({O::SLCL, 0, 0, 0});
            p.code.push_back({O::LLCL, 0, 0, 0});
        }
    }
    p.code.push_back({O::RET, 0, 0, 1});
    p.functions[0].code_count = static_cast<unsigned>(p.code.size());
    axiom::bytecode::verify(p);
    return p;
}

axiom::bytecode::Program fusion_loop(std::int64_t initial) {
    using O = axiom::bytecode::OpCode;
    auto p = sequential();
    p.functions[0].local_count = 4;
    p.constants = {std::int64_t{0}, std::int64_t{100}, initial, std::int64_t{1}};
    p.code.clear();
    for (unsigned n = 0; n < 4; ++n) {
        p.code.push_back({O::constant, 0, 0, n});
        p.code.push_back({O::SLCL, 0, 0, n});
    }
    const axiom::bytecode::Instruction loop[] = {
        {O::LLCL, 0, 0, 0}, {O::LLCL, 0, 0, 1}, {O::less}, {O::BR, 0, 0, 12, 21},
        {O::LLCL, 0, 0, 2}, {O::LLCL, 0, 0, 3}, {O::ADD}, {O::SLCL, 0, 0, 2},
        {O::LLCL, 0, 0, 0}, {O::LLCL, 0, 0, 3}, {O::ADD}, {O::SLCL, 0, 0, 0},
        {O::jump, 0, 0, 8}, {O::LLCL, 0, 0, 2}, {O::RET, 0, 0, 1},
    };
    p.code.insert(p.code.end(), std::begin(loop), std::end(loop));
    p.functions[0].code_count = static_cast<unsigned>(p.code.size());
    axiom::bytecode::verify(p);
    return p;
}
} // namespace

int main() {
    try {
        const auto p = sequential();
        const auto reused =
            axiom::allocate_local_registers(p, p.functions[0], std::vector<bool>(8, true), 2);
        require(reused.assigned == 8 && reused.registers == 1,
                "non-overlapping locals did not share a register");
        const auto limited = pressure();
        const auto fused = axiom::match_local_binary(limited, 34,
                                                     limited.functions[0].code_count, {});
        require(fused && fused->arithmetic() && fused->left == 0 &&
                    fused->right == 1 && fused->destination == 0,
                "four-instruction local addition did not fuse");
        require(!axiom::match_local_binary(limited, 34, limited.functions[0].code_count, {36}),
                "fusion swallowed a jump target");
        const auto spilled = axiom::allocate_local_registers(limited, limited.functions[0],
                                                             std::vector<bool>(17, true), 2);
        require(spilled.assigned == 2 && spilled.registers == 2,
                "overlapping live values did not spill");
        auto disabled =
            axiom::allocate_local_registers(p, p.functions[0], std::vector<bool>(8, false));
        require(!disabled.assigned, "ineligible values were allocated");
        auto invalid = p.functions[0];
        invalid.code_offset = UINT32_MAX;
        require(!axiom::allocate_local_registers(p, invalid, std::vector<bool>(8, true)).assigned,
                "allocator inspected an invalid code range");
        invalid.local_count = UINT32_MAX;
        require(axiom::allocate_local_registers(p, invalid, {}).slots.empty(),
                "invalid local count was allocated");
        const auto unique =
            axiom::allocate_local_registers(p, p.functions[0], std::vector<bool>(8, true), 5, true);
        require(unique.assigned == 5, "OSR allocation did not preserve distinct local states");
        auto unsafe = p;
        using O = axiom::bytecode::OpCode;
        unsafe.functions[0].local_count = 1;
        unsafe.functions[0].code_count = 6;
        unsafe.constants = {false, std::int64_t{7}};
        unsafe.code = {{O::constant, 0, 0, 0}, {O::BR, 0, 0, 2, 4}, {O::constant, 0, 0, 1},
                       {O::SLCL, 0, 0, 0},     {O::LLCL, 0, 0, 0},  {O::RET, 0, 0, 1}};
        const auto initialized =
            axiom::allocate_local_registers(unsafe, unsafe.functions[0], {true});
        require(initialized.analyzed && initialized.entry_reads[0],
                "CFG lost a potentially uninitialized local");
        auto assembly = axiom::generate_aot(limited).assembly;
        require(assembly.find("register=rbx") != std::string::npos,
                "AOT did not emit register locals");
        require(assembly.find("mov rbx,") != std::string::npos,
                "AOT did not restore callee-saved registers");
#if defined(_M_X64) || defined(__x86_64__)
        const auto dir = std::filesystem::current_path();
        unsafe.strings.push_back("@axiom.hint|_Fmaini|hot");
        bool rejected = false;
        try {
            axiom::ExecutionEngine unsafe_engine(unsafe, dir);
            (void)unsafe_engine.call("main");
        } catch (const axiom::SourceError &error) {
            rejected = error.message().find("uninitialized") != std::string::npos;
        }
        require(rejected, "native JIT bypassed an uninitialized-local check");
        for (const auto &test : {p, limited}) {
            axiom::VirtualMachine vm(test);
            axiom::ExecutionEngine jit(test, dir, {}, true);
            require(jit.call("main") == vm.call("main") && jit.last_call_native(),
                    "register JIT disagrees with VM");
        }
        std::string loop_source = "func main:int(){value i:int=0;value sum:int=0;";
        for (int n = 1; n <= 14; ++n)
            loop_source += "value v" + std::to_string(n) + ":int=" + std::to_string(n) + ";";
        loop_source += "while i<100;{sum+=i;i++;}return sum";
        for (int n = 1; n <= 14; ++n)
            loop_source += "+v" + std::to_string(n);
        loop_source += ";}";
        auto loop = axiom::compile_source(loop_source);
        axiom::ExecutionEngine engine(loop, dir, {}, false, [] {
            return std::chrono::steady_clock::time_point{};
        });
        require(std::get<std::int64_t>(engine.call("main")) == 5055,
                "OSR register locals corrupted loop result");
        const auto profiles = engine.jit_profiles();
        require(std::any_of(profiles.begin(), profiles.end(),
                            [](const auto &s) {
                                return s.loop && s.register_locals == 16 && s.native_entries > 0;
                            }),
                "adaptive JIT did not execute with sixteen register locals");
        for (const auto initial : {0ll, 4294967296ll - 60}) {
            auto test = fusion_loop(initial);
            axiom::VirtualMachine vm(test);
            axiom::ExecutionEngine jit(test, dir, {}, false, [] {
                return std::chrono::steady_clock::time_point{};
            });
            auto outcome = [](auto &runner) {
                try {
                    return std::to_string(std::get<std::int64_t>(runner.call("main")));
                } catch (const axiom::SourceError &error) {
                    return error.message();
                }
            };
            require(outcome(jit) == outcome(vm), "fused region disagrees with VM");
            const auto fused_profiles = jit.jit_profiles();
            require(std::any_of(fused_profiles.begin(), fused_profiles.end(), [&](const auto &s) {
                        return s.loop && s.native_entries && (!initial || s.failures);
                    }),
                    "fused loop did not enter native code or report the overflow fallback");
        }
#endif
        std::cout << "register reuse, pressure, OSR and AOT allocation tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
