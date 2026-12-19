#include "axiom/assembler.hpp"
#include "axiom/language.hpp"
#include "axiom/aot.hpp"
#include "axiom/jit.hpp"
#include <iostream>

namespace {
void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

void check(const std::string &source, std::int64_t expected, bool strict_jit = true) {
    auto program = axiom::compile_source(source);
    axiom::bytecode::verify(program);
    require(std::get<std::int64_t>(axiom::VirtualMachine(program).call("main")) == expected,
            "inline asm result mismatch");
    (void)axiom::generate_aot(program);
    axiom::ExecutionEngine jit(program, std::filesystem::current_path(), {}, strict_jit);
    try {
        require(std::get<std::int64_t>(jit.call("main")) == expected, "inline asm JIT mismatch");
    } catch (const std::exception &error) {
        throw std::runtime_error(std::string(error.what()) + "\nsource: " + source);
    }
}

template <class Action> void rejects(Action action, const std::string &message) {
    try {
        action();
    } catch (const std::exception &error) {
        require(std::string(error.what()).find(message) != std::string::npos,
                "unexpected diagnostic: " + std::string(error.what()));
        return;
    }
    throw std::runtime_error("expected diagnostic: " + message);
}
} // namespace

int main() {
    try {
        auto program =
            axiom::bytecode::assemble_program("constant 40; SLCL 0; constant 2; SLCL 1; jump sum;\n"
                                              "sum: LADD 0 1 0; LLCL 0; RET;");
        require(std::get<std::int64_t>(axiom::VirtualMachine(program).call("main")) == 42,
                "standalone assembly mismatch");
        (void)axiom::bytecode::decode(axiom::bytecode::encode(program));
        auto unused = axiom::bytecode::assemble_block("constant 7; SLCL 0; constant 42; RET;",
                                                      {{"0", {0}}}, false);
        require(unused.code[1].opcode == axiom::bytecode::OpCode::pop &&
                    !unused.diagnostics.empty(),
                "unused slot store was not safely corrected");
        auto redundant =
            axiom::bytecode::assemble_program("constant 42\nSLCL 0\nLLCL 0\nSLCL 0\nLLCL 0\nRET\n");
        require(redundant.code.size() < 7, "redundant slot traffic was not optimized");
        rejects(
            [] {
                auto trapping = axiom::bytecode::assemble_program(
                    "constant 1; constant 0; divide; SLCL 0; constant 42; RET;");
                (void)axiom::VirtualMachine(trapping).call("main");
            },
            "zero");
        check("func main:int(){value a:int=40; asm{LLCL a; constant 2; ADD; SLCL a;} return a;}",
              42);
        check(
            "func main:int(){value a:int=0; value one:int=1; value limit:int=42; value more:bool=false;"
            "asm{loop: LADD a one a; LLT a limit more; LIFJUMP more loop done; done:}return a;}",
            42);
        check("func inc:inline int(a:int){asm{LLCL a; constant 1; ADD; SLCL a;}return a;}"
              "func main:int(){return inc(41);}",
              42);
        check(
            "func main:int(){value a:int=1; asm{jump done; done:} asm{jump done; done:} return a;}",
            1);
        check("func generic:inline auto(a:auto){asm{LLCL a; constant 1; ADD; SLCL a;}return a;}"
              "func main:int(){return generic(41);}",
              42);
        check("func main:int(){value a:int=2; value b:int=0; asm{LNEG a b;}return b;}", -2, false);
        check("func main:int(){value a:int=1; asm{\n// comment\nconstant - 2\nSLCL a\n}return a;}",
              -2);
        rejects(
            [] {
                (void)axiom::bytecode::assemble_program("jump missing;");
            },
            "undefined label");
        rejects(
            [] {
                (void)axiom::bytecode::assemble_program("x: nop; x: RET;");
            },
            "duplicate label");
        rejects(
            [] {
                (void)axiom::bytecode::assemble_program("LLCL 0; RET;");
            },
            "uninitialized");
        rejects(
            [] {
                (void)axiom::bytecode::assemble_program("constant 2; SLCL 16; RET;");
            },
            "unknown");
        rejects(
            [] {
                (void)axiom::bytecode::assemble_program("ADD; RET;");
            },
            "underflow");
        rejects(
            [] {
                (void)axiom::bytecode::assemble_program(
                    "constant true; BR a b; a: constant 1; jump end; b: jump end; end: RET;");
            },
            "stack");
        rejects(
            [] {
                (void)axiom::compile_source(
                    "func main:int(){value a:const int=1; asm{constant 2; SLCL a;}return a;}");
            },
            "const local");
        rejects(
            [] {
                (void)axiom::compile_source("func main:int(){asm{constant 1;}return 0;}");
            },
            "empty stack");
        rejects(
            [] {
                (void)axiom::compile_source("func main:int(){asm{RET;}return 0;}");
            },
            "RET is not allowed");
        rejects(
            [] {
                (void)axiom::compile_source(
                    "func main:int(){value a:int; asm{LLCL a; pop;}return 0;}");
            },
            "uninitialized");
        rejects(
            [] {
                (void)axiom::compile_source(
                    "func main:int(){value a:int=1; asm{constant true; SLCL a;}return a;}");
            },
            "type mismatch");
        rejects(
            [] {
                (void)axiom::compile_source(
                    "func helper:const int(a:int){asm{nop;}return a;}func main:int(){return helper(1);}");
            },
            "const functions");
        rejects(
            [] {
                (void)axiom::compile_source(
                    "func id:const int(a:int){return a;}func main:int(){value a:int=1; asm{constant 2; SLCL a;}return id(a);}");
            },
            "compile time");
        std::cout << "Bytecode assembler and inline asm passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
