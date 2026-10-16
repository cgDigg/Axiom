#include "axiom/bytecode.hpp"
#include "axiom/language.hpp"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <string>

namespace {
std::int64_t run(std::string_view source) {
    auto value = axiom::VirtualMachine(axiom::compile_source(source)).call("main");
    return std::get<std::int64_t>(value);
}

template <class Action> void runtime_error(Action action, std::string_view reason) {
    try {
        action();
        assert(false && "expected runtime error");
    } catch (const axiom::SourceError &error) {
        assert(std::string(error.what()).find(reason) != std::string::npos);
    }
}
} // namespace

int main() {
    assert(run("func main:int(){value low:byte=0;value high:byte=255;return 42;}") == 42);
    assert(run("func main:int(){value data:int[4]={1,2,3,42};return data[3];}") == 42);
    runtime_error(
        [] {
            auto program =
                axiom::compile_source("func main:int(){value data:int[1]={42};return data[1];}");
            (void)axiom::VirtualMachine(std::move(program)).call("main");
        },
        "array index out of bounds");
    runtime_error(
        [] {
            auto program =
                axiom::compile_source("func main:int(){value data:int[1]={42};return data[0-1];}");
            (void)axiom::VirtualMachine(std::move(program)).call("main");
        },
        "array index must be a non-negative int");
    runtime_error(
        [] {
            auto program = axiom::compile_source(
                "import std;func main:string(){value text:string=\"A\"S;return text[1];}");
            (void)axiom::VirtualMachine(std::move(program)).call("main");
        },
        "string index out of bounds");

    const std::string maximum_text(512, 'x');
    assert(run("func main:int(){value text:str=\"" + maximum_text + "\";return 42;}") == 42);
    try {
        (void)axiom::compile_source("func main:int(){value text:str=\"" + std::string(513, 'x') +
                                    "\";return 0;}");
        assert(false && "oversized str accepted");
    } catch (const axiom::SourceError &error) {
        assert(std::string(error.what()).find("string literal exceeds 512 characters") !=
               std::string::npos);
    }
    try {
        (void)axiom::compile_source("func main:int(){return 4294967297;}");
        assert(false && "oversized int literal accepted");
    } catch (const axiom::SourceError &error) {
        assert(std::string(error.what()).find("int literal out of range") != std::string::npos);
    }
    runtime_error(
        [] {
            auto program =
                axiom::compile_source("func main:int(){value n:int=4294967296;return n+1;}");
            (void)axiom::VirtualMachine(std::move(program)).call("main");
        },
        "int value out of range");
    runtime_error(
        [] {
            auto program = axiom::compile_source(
                "func fail:int(){value data:int[1]={1};return data[2];}func middle:int(){return fail();}func main:int(){return middle();}");
            (void)axiom::VirtualMachine(std::move(program)).call("main");
        },
        "at fail [_Ffaili]");
    runtime_error(
        [] {
            auto program = axiom::compile_source(
                "func fail:int(){value data:int[1]={1};return data[2];}func middle:int(){return fail();}func main:int(){return middle();}");
            (void)axiom::VirtualMachine(std::move(program)).call("main");
        },
        "at main [_Fmaini]");
    runtime_error(
        [] {
            auto program = axiom::compile_source(
                "func recurse:int(int depth){if depth==0;{return 0;}return recurse(depth-1);}func main:int(){return recurse(600);}");
            (void)axiom::VirtualMachine(std::move(program)).call("main");
        },
        "maximum function call depth exceeded");

    assert(
        run("func main:int(){value i:int=0;value sum:int=0;while i<100000;{sum=sum+1;i=i+1;}return sum-99958;}") ==
        42);

    axiom::bytecode::Program invalid_ret;
    invalid_ret.strings = {"main", "_Fmaini"};
    invalid_ret.functions = {{"main", "_Fmaini", 0, 0, 0, 1, 0, 1, 0}};
    invalid_ret.code = {{axiom::bytecode::OpCode::RET, 0, 0, 2}};
    try {
        (void)axiom::bytecode::encode(invalid_ret);
        assert(false && "invalid RET accepted");
    } catch (const axiom::bytecode::FormatError &) {
    }

    auto valid = axiom::compile_source("func main:int(){return 42;}");
    auto bytes = axiom::bytecode::encode(valid);
    bytes.back() ^= 0x80;
    try {
        (void)axiom::bytecode::decode(bytes);
        assert(false && "corrupt AXBIN accepted");
    } catch (const axiom::bytecode::FormatError &) {
    }

    std::cout << "stress and abnormal runtime cases: OK\n";
}
