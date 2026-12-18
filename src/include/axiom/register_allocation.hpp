/*
 * Module: Local-slot live range analysis and native register reuse.
 */

#pragma once
#include "axiom/bytecode.hpp"
#include <algorithm>
#include <numeric>
#include <set>

namespace axiom {
struct RegisterPlan {
    std::vector<int> slots;
    std::vector<bool> entry_reads;
    bool analyzed{};
    std::size_t registers{}, assigned{};
};

// Conservative CFG liveness and interference coloring. Values with overlapping
// lifetimes never share a register; -1 means the canonical stack slot is used.
inline RegisterPlan allocate_local_registers(const bytecode::Program &program,
                                             const bytecode::Function &function,
                                             const std::vector<bool> &eligible,
                                             unsigned available = 5, bool unique = false) {
    using O = bytecode::OpCode;
    RegisterPlan plan;
    if (function.local_count > 512)
        return plan;
    plan.slots.assign(function.local_count, -1);
    const auto count = function.code_count, locals = function.local_count;
    if (!count || count > 8192 || eligible.size() != locals || !available ||
        function.code_offset > program.code.size() ||
        count > program.code.size() - function.code_offset)
        return plan;

    struct Access {
        std::vector<unsigned> uses, defs, successors;
    };

    std::vector<Access> access(count);
    std::vector<std::uint64_t> weight(locals);
    for (unsigned pc = 0; pc < count; ++pc) {
        const auto &i = program.code[function.code_offset + pc];
        auto &a = access[pc];
        auto edge = [&](unsigned target) {
            if (target >= function.code_offset && target - function.code_offset < count)
                a.successors.push_back(target - function.code_offset);
        };
        if (i.opcode == O::try_begin || i.opcode == O::try_end || i.opcode == O::throw_value)
            return plan; // Exception edges need their own unwind-aware allocator.
        switch (i.opcode) {
        case O::LLCL:
        case O::push_local:
            a.uses = {i.a};
            break;
        case O::SLCL:
        case O::pop_local:
        case O::free_local:
            a.defs = {i.a};
            break;
        case O::LCALL:
            a.defs = {i.c};
            break;
        case O::LIFJUMP:
            a.uses = {i.a};
            break;
        case O::LNEG:
        case O::LBITNOT:
            a.uses = {i.a};
            a.defs = {i.c};
            break;
        default:
            if ((i.opcode >= O::LADD && i.opcode <= O::LOR) ||
                (i.opcode >= O::LBITAND && i.opcode <= O::LBITXOR) || i.opcode == O::LSHL ||
                i.opcode == O::LSHR) {
                a.uses = {i.a, i.b};
                a.defs = {i.c};
            }
            break;
        }
        for (auto slot : a.uses) {
            if (slot >= locals)
                return plan;
            weight[slot] += 2;
        }
        for (auto slot : a.defs) {
            if (slot >= locals)
                return plan;
            ++weight[slot];
        }
        if (i.opcode == O::jump)
            edge(i.a);
        else if (i.opcode == O::BR) {
            edge(i.a);
            edge(i.b);
        } else if (i.opcode == O::LIFJUMP) {
            edge(i.b);
            edge(i.c);
        } else if (i.opcode != O::RET && pc + 1 < count)
            a.successors.push_back(pc + 1);
    }
    const auto words = (locals + 63) / 64;
    using Bits = std::vector<std::uint64_t>;
    std::vector<Bits> live_in(count, Bits(words)), live_out(count, Bits(words));
    bool changed = true;
    for (unsigned pass = 0; changed; ++pass) {
        if (pass == 128)
            return plan;
        changed = false;
        for (unsigned pc = count; pc-- > 0;) {
            Bits next(words);
            for (auto successor : access[pc].successors)
                for (unsigned n = 0; n < words; ++n)
                    next[n] |= live_in[successor][n];
            auto before = next;
            for (auto slot : access[pc].defs)
                before[slot / 64] &= ~(std::uint64_t{1} << (slot % 64));
            for (auto slot : access[pc].uses)
                before[slot / 64] |= std::uint64_t{1} << (slot % 64);
            if (next != live_out[pc] || before != live_in[pc])
                changed = true;
            live_out[pc] = std::move(next);
            live_in[pc] = std::move(before);
        }
    }
    std::vector<std::set<unsigned>> interference(locals);
    auto connect = [&](unsigned a, unsigned b) {
        if (a != b) {
            interference[a].insert(b);
            interference[b].insert(a);
        }
    };
    auto contains = [](const Bits &bits, unsigned slot) {
        return (bits[slot / 64] & (std::uint64_t{1} << (slot % 64))) != 0;
    };
    plan.analyzed = true;
    plan.entry_reads.resize(locals);
    for (unsigned n = 0; n < locals; ++n)
        plan.entry_reads[n] = contains(live_in.front(), n);
    for (unsigned a = 0; a < locals; ++a)
        if (contains(live_in.front(), a))
            for (unsigned b = a + 1; b < locals; ++b)
                if (contains(live_in.front(), b))
                    connect(a, b);
    for (unsigned pc = 0; pc < count; ++pc)
        for (auto defined : access[pc].defs)
            for (unsigned live = 0; live < locals; ++live)
                if (contains(live_out[pc], live))
                    connect(defined, live);
    std::vector<unsigned> order(locals);
    std::iota(order.begin(), order.end(), 0u);
    std::stable_sort(order.begin(), order.end(), [&](unsigned a, unsigned b) {
        return weight[a] > weight[b];
    });
    std::vector<bool> occupied(available);
    for (auto slot : order) {
        if (!eligible[slot] || !weight[slot])
            continue;
        std::vector<bool> blocked(available);
        for (auto adjacent : interference[slot])
            if (plan.slots[adjacent] >= 0)
                blocked[plan.slots[adjacent]] = true;
        for (unsigned reg = 0; reg < available; ++reg) {
            if (blocked[reg] || (unique && occupied[reg]))
                continue;
            plan.slots[slot] = static_cast<int>(reg);
            occupied[reg] = true;
            plan.registers = std::max(plan.registers, static_cast<std::size_t>(reg + 1));
            ++plan.assigned;
            break;
        }
    }
    return plan;
}
} // namespace axiom
