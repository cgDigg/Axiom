#include "mclang/bytecode.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>

int main() {
    using namespace mclang::bytecode;
    Program input;
    input.strings={"main", "_Fmaini", "int"};
    input.constants={std::int64_t{40}, std::int64_t{2}};
    input.functions={{"main", "_Fmaini", 0, 0, 0, 2, 0, 4, 0}};
    input.code={{OpCode::constant,0,0,0}, {OpCode::constant,0,0,1}, {OpCode::add}, {OpCode::return_value}};
    const auto bytes=encode(input);
    const auto output=decode(bytes);
    assert(output.major==1 && output.entry_function==0);
    assert(output.strings==input.strings);
    assert(output.constants==input.constants);
    assert(output.functions==input.functions);
    assert(output.code==input.code);
    auto damaged=bytes; damaged.back()^=0x40;
    try { (void)decode(damaged); assert(false && "CRC damage was accepted"); }
    catch (const FormatError&) {}
    std::cout << "bytecode round trip: OK\n";
}
