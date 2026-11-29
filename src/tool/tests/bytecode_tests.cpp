#include "axiom/bytecode.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <filesystem>
#include <iostream>

int main() {
    using namespace axiom::bytecode;
    Program input;
    input.strings = {"main", "_Fmaini", "int"};
    input.constants = {std::int64_t{40}, std::int64_t{2}};
    input.functions = {{"main", "_Fmaini", 0, 0, 0, 2, 0, 4, 0}};
    input.code = {{OpCode::constant, 0, 0, 0},
                  {OpCode::constant, 0, 0, 1},
                  {OpCode::ADD},
                  {OpCode::RET, 0, 0, 1}};
    const auto bytes = encode(input);
    constexpr std::array<std::uint8_t, 8> axiom_magic{'A', 'X', 'I', 'O', 'M', 0, 1, 0};
    assert(bytes.size() >= axiom_magic.size() &&
           std::equal(axiom_magic.begin(), axiom_magic.end(), bytes.begin()));
    const auto output = decode(bytes);
    assert(output.major == 1 && output.minor == 3 && output.entry_function == 0);
    assert(opcode_name(OpCode::LLCL) == "LLCL");
    assert(opcode_name(OpCode::SLCL) == "SLCL");
    assert(opcode_name(OpCode::ADD) == "ADD");
    assert(opcode_name(OpCode::RET) == "RET");
    assert(opcode_name(OpCode::BR) == "BR");
    assert(opcode_name(OpCode::LADD) == "LADD");
    assert(opcode_name(OpCode::LCALL) == "LCALL");
    assert(opcode_name(OpCode::LIFJUMP) == "LIFJUMP");
    assert(output.strings == input.strings);
    assert(output.constants == input.constants);
    assert(output.functions == input.functions);
    assert(output.code == input.code);
    assert(describe_constant(Constant{std::string{"line\n\\\""}}) == "str(\"line\\n\\\\\\\"\")");
    assert(instruction_annotation(output, output.code[0]) == "constant[0] = int(40)");
    Program annotated = output;
    annotated.functions.push_back({"sum", "_Fsumi", 0, 0, 0, 0, 0, 0, 0});
    assert(instruction_annotation(annotated, {OpCode::call, 0, 0, 1, 0, 0}) ==
           "function[1] sum _Fsumi");
    assert(instruction_annotation(annotated, {OpCode::LCALL, 0, 0, 1, 0, 2}) ==
           "function[1] sum _Fsumi");
    auto damaged = bytes;
    damaged.back() ^= 0x40;
    try {
        (void)decode(damaged);
        assert(false && "CRC damage was accepted");
    } catch (const FormatError &) {
    }
    std::cout << "bytecode round trip: OK\n";
}
