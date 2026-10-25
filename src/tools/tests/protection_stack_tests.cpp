#include "axiom/aot.hpp"
#include "axiom/assembler.hpp"
#include "axiom/jit.hpp"
#include "axiom/language.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>

using namespace axiom::bytecode;
using O = OpCode;

static void require(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}

template <class F> static void rejects(F action, const char *message) {
    try {
        action();
    } catch (const std::exception &error) {
        require(std::string(error.what()).find(message) != std::string::npos, error.what());
        return;
    }
    throw std::runtime_error("expected rejection");
}

static Program fixture(std::vector<Instruction> code, unsigned locals = 12) {
    Program p;
    p.minor = 8;
    p.constants = {std::int64_t{42}, std::int64_t{7}, true};
    p.code = std::move(code);
    p.functions = {
        {"main", "_Fmaini", 0, 0, locals, 64, 0, static_cast<unsigned>(p.code.size()), 0}};
    return p;
}

static std::int64_t run(const Program &p) {
    return std::get<std::int64_t>(axiom::VirtualMachine(p).call("main"));
}

int main() {
    try {
        auto p = fixture({{O::constant},
                          {O::SLCL, 0, 0, 9},
                          {O::push_local, 0, 0, 9},
                          {O::constant, 0, 0, 1},
                          {O::SLCL, 0, 0, 9},
                          {O::push_local, 0, 0, 9},
                          {O::pop_local, 0, 0, 10},
                          {O::pop_local, 0, 0, 9},
                          {O::LLCL, 0, 0, 9},
                          {O::RET, 0, 0, 1}});
        verify(p);
        require(run(p) == 42, "nested protection mismatch");
        require(run(decode(encode(p))) == 42, "binary round trip mismatch");
        const auto text = format_assembly(p);
        require(text.find("push local=9") != std::string::npos &&
                    text.find("pop local=9") != std::string::npos,
                "unreadable protection assembly");
        require(encode(parse_assembly(text)) == encode(p), "text round trip mismatch");
        axiom::ExecutionEngine jit(p, {}, {}, true);
        require(std::get<std::int64_t>(jit.call("main")) == 42 && jit.last_call_native(),
                "native JIT protection mismatch");
        const auto native = axiom::generate_aot(p);
        require(native.assembly.find("push") != std::string::npos, "native AOT generation failed");
        const auto arithmetic = axiom::compile_source(
            "func quotient:int(a:int,b:int){a//=b;return a;}"
            "func main:int(){value a:int=40;value step:int=2;return quotient(a+step,1);}");
        const auto checked_cpp = axiom::generate_aot_cpp(arithmetic);
        const auto unchecked_cpp = axiom::generate_aot_cpp(arithmetic, false, {}, true);
        require(checked_cpp.cpp.find("jo axiom_native_trap") != std::string::npos &&
                    unchecked_cpp.cpp.find("jo axiom_native_trap") == std::string::npos &&
                    unchecked_cpp.cpp.find("jz axiom_native_trap") != std::string::npos,
                "C++ -O guard policy mismatch");
        auto simple = assemble_program(
            "constant 42; SLCL 9; push local=9; constant 7; SLCL 9; pop local=9; LLCL 9; RET;");
        require(simple.minor == 8 && run(simple) == 42, "standalone protection mismatch");
        auto inlined = axiom::compile_source(
            "func main:int(){value a:int=42; asm{push local=a; constant 7; SLCL a; pop local=a;}return a;}");
        require(run(inlined) == 42, "inline protection mismatch");
        rejects(
            [] {
                (void)assemble_program("pop local=9; constant 0; RET;");
            },
            "protection stack underflow");
        rejects(
            [] {
                (void)assemble_program("constant 1; SLCL 9; push local=9; constant 0; RET;");
            },
            "empty protection");
        rejects(
            [] {
                (void)axiom::compile_source(
                    "func main:int(){value a:const int=1; asm{push a; pop a;}return a;}");
            },
            "const");
        auto invalid = p;
        invalid.minor = 7;
        rejects(
            [&] {
                verify(invalid);
            },
            "1.8");
        invalid = p;
        invalid.code[2].a = 12;
        rejects(
            [&] {
                verify(invalid);
            },
            "outside function");
        invalid = fixture({{O::constant, 0, 0, 2},
                           {O::BR, 0, 0, 2, 4},
                           {O::constant},
                           {O::SLCL, 0, 0, 9},
                           {O::push_local, 0, 0, 9},
                           {O::jump, 0, 0, 6},
                           {O::constant},
                           {O::RET, 0, 0, 1}});
        rejects(
            [&] {
                verify(invalid);
            },
            "protection");
        auto snapshot = fixture({{O::constant},
                                 {O::SLCL},
                                 {O::nop},
                                 {O::LLCL},
                                 {O::SLCL, 0, 0, 9},
                                 {O::constant, 0, 0, 1},
                                 {O::SLCL},
                                 {O::LLCL, 0, 0, 9},
                                 {O::SLCL},
                                 {O::LLCL},
                                 {O::RET, 0, 0, 1}});
        const auto expected = run(snapshot);
        (void)optimize(snapshot);
        require(run(snapshot) == expected && std::any_of(snapshot.code.begin(), snapshot.code.end(),
                                                         [](const auto &i) {
                                                             return i.opcode == O::push_local;
                                                         }),
                "compiler snapshot rewrite missing");
        require(run(decode(encode(snapshot))) == 42, "optimized snapshot round trip mismatch");
        auto caught = fixture({{O::constant},
                               {O::SLCL, 0, 0, 9},
                               {O::push_local, 0, 0, 9},
                               {O::try_begin, 0, 0, 13},
                               {O::constant, 0, 0, 1},
                               {O::SLCL, 0, 0, 9},
                               {O::push_local, 0, 0, 9},
                               {O::constant, 0, 0, 1},
                               {O::constant, 0, 0, 3},
                               {O::divide},
                               {O::pop},
                               {O::pop_local, 0, 0, 10},
                               {O::try_end},
                               {O::pop_local, 0, 0, 9},
                               {O::LLCL, 0, 0, 9},
                               {O::RET, 0, 0, 1}});
        caught.constants.push_back(std::int64_t{0});
        verify(caught);
        require(run(caught) == 42, "exception did not unwind the protection stack");
        auto frame = fixture({{O::constant},
                              {O::SLCL, 0, 0, 9},
                              {O::push_local, 0, 0, 9},
                              {O::call, 0, 0, 1},
                              {O::pop},
                              {O::pop_local, 0, 0, 9},
                              {O::LLCL, 0, 0, 9},
                              {O::RET, 0, 0, 1},
                              {O::constant, 0, 0, 1},
                              {O::SLCL, 0, 0, 9},
                              {O::push_local, 0, 0, 9},
                              {O::constant},
                              {O::SLCL, 0, 0, 9},
                              {O::pop_local, 0, 0, 9},
                              {O::LLCL, 0, 0, 9},
                              {O::RET, 0, 0, 1}});
        frame.functions[0].code_count = 8;
        frame.functions.push_back({"callee", "_Fcalleei", 0, 0, 12, 64, 8, 8, 0});
        verify(frame);
        require(run(frame) == 42 && run(frame) == 42, "protection leaked across calls");
        auto overflow = fixture({{O::constant}, {O::SLCL, 0, 0, 9}});
        overflow.code.insert(overflow.code.end(), protection_stack_limit + 1,
                             {O::push_local, 0, 0, 9});
        overflow.code.push_back({O::RET});
        overflow.functions[0].code_count = static_cast<unsigned>(overflow.code.size());
        rejects(
            [&] {
                verify(overflow);
            },
            "exceeds 256");
        auto uninitialized = fixture({{O::push_local, 0, 0, 9},
                                      {O::pop_local, 0, 0, 9},
                                      {O::LLCL, 0, 0, 9},
                                      {O::RET, 0, 0, 1}});
        rejects(
            [&] {
                (void)run(uninitialized);
            },
            "uninitialized");
        std::cout << "Protection stack VM/JIT/AOT and validation passed\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
