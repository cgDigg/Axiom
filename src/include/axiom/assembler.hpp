#pragma once
#include "bytecode.hpp"
#include <map>
#include <string_view>

namespace axiom::bytecode {
struct AssemblyLocal {
    std::uint32_t slot{};
    bool boolean{}, writable{true}, initialized{};
};

struct AssemblyBlock {
    std::vector<Instruction> code;
    std::vector<Constant> constants;
    std::vector<std::string> diagnostics;
};

// Label addresses and constant indices are relative to the returned block.
// Inline blocks must leave an empty stack and cannot return from their caller.
[[nodiscard]] AssemblyBlock assemble_block(std::string_view source,
                                           const std::map<std::string, AssemblyLocal> &locals,
                                           bool inline_block = true);
[[nodiscard]] Program assemble_program(std::string_view source, std::uint32_t local_count = 16);
} // namespace axiom::bytecode
