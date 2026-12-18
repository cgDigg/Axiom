/*
 * Module: Recognizes local-slot instruction sequences that may execute as
 * fused scalar operations.
 */

#pragma once

#include "axiom/bytecode.hpp"
#include <optional>
#include <set>

namespace axiom {

/*
 * Records a recognized local arithmetic sequence, including the slots and
 * consumed instruction range.
 */
struct LocalBinarySuperinstruction {
    bytecode::OpCode operation;
    unsigned left, right, destination;

    [[nodiscard]] bool arithmetic() const {
        return operation == bytecode::OpCode::ADD || operation == bytecode::OpCode::multiply;
    }
};

inline std::optional<LocalBinarySuperinstruction>
match_local_binary(const bytecode::Program &program, std::uint32_t pc, std::uint32_t end,
                   const std::set<std::uint32_t> &leaders) {
    using O = bytecode::OpCode;
    if (end - pc < 4 || program.code[pc].opcode != O::LLCL ||
        program.code[pc + 1].opcode != O::LLCL ||
        leaders.lower_bound(pc + 1) != leaders.upper_bound(pc + 3))
        return std::nullopt;
    const auto &store = program.code[pc + 3];
    if (store.opcode != O::SLCL || (store.flags & bytecode::local_store_keep_flag))
        return std::nullopt;
    const auto operation = program.code[pc + 2].opcode;
    switch (operation) {
    case O::ADD:
    case O::multiply:
    case O::equal:
    case O::not_equal:
    case O::less:
    case O::less_equal:
    case O::greater:
    case O::greater_equal:
        return LocalBinarySuperinstruction{operation, program.code[pc].a,
                                           program.code[pc + 1].a, store.a};
    default:
        return std::nullopt;
    }
}

} // namespace axiom
