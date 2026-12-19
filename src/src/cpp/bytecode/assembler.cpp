/*
 * Module: Parses standalone and inline bytecode instructions, resolves
 * symbolic branch targets and validates operand shapes.
 */

#include "axiom/assembler.hpp"
#include <algorithm>
#include <charconv>
#include <cctype>
#include <deque>
#include <optional>
#include <set>
#include <sstream>

namespace axiom::bytecode {
namespace {
/*
 * Keeps one parsed instruction and its textual location until branch targets
 * and operands are resolved.
 */
struct Row {
    std::string name;
    std::vector<std::string> operands;
    std::size_t line{};
};

[[noreturn]] void fail(std::size_t line, const std::string &message) {
    throw FormatError("asm line " + std::to_string(line) + ": " + message);
}

std::string upper(std::string value) {
    for (auto &ch : value)
        ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return value;
}

bool identifier(const std::string &value) {
    if (value.empty() || (!std::isalpha(static_cast<unsigned char>(value[0])) && value[0] != '_'))
        return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char ch) {
        return std::isalnum(ch) || ch == '_';
    });
}

/*
 * Describes an opcode and the named operands accepted by the textual
 * assembler.
 */
struct Spec {
    OpCode opcode;
    std::string roles; // r/w local, t label, v immediate; other instructions have no operands.
};

const std::map<std::string, Spec> specs{{"NOP", {OpCode::nop, ""}},
                                        {"CONSTANT", {OpCode::constant, "v"}},
                                        {"LLCL", {OpCode::LLCL, "r"}},
                                        {"SLCL", {OpCode::SLCL, "w"}},
                                        {"POP", {OpCode::pop, ""}},
                                        {"PUSH", {OpCode::push_local, "r"}},
                                        {"POP_LOCAL", {OpCode::pop_local, "w"}},
                                        {"ADD", {OpCode::ADD, ""}},
                                        {"SUBTRACT", {OpCode::subtract, ""}},
                                        {"MULTIPLY", {OpCode::multiply, ""}},
                                        {"DIVIDE", {OpCode::divide, ""}},
                                        {"MODULO", {OpCode::modulo, ""}},
                                        {"NEGATE", {OpCode::negate, ""}},
                                        {"EQUAL", {OpCode::equal, ""}},
                                        {"NOT_EQUAL", {OpCode::not_equal, ""}},
                                        {"LESS", {OpCode::less, ""}},
                                        {"LESS_EQUAL", {OpCode::less_equal, ""}},
                                        {"GREATER", {OpCode::greater, ""}},
                                        {"GREATER_EQUAL", {OpCode::greater_equal, ""}},
                                        {"JUMP", {OpCode::jump, "t"}},
                                        {"BR", {OpCode::BR, "tt"}},
                                        {"LIFJUMP", {OpCode::LIFJUMP, "rtt"}},
                                        {"LADD", {OpCode::LADD, "rrw"}},
                                        {"LSUB", {OpCode::LSUB, "rrw"}},
                                        {"LMUL", {OpCode::LMUL, "rrw"}},
                                        {"LDIV", {OpCode::LDIV, "rrw"}},
                                        {"LMOD", {OpCode::LMOD, "rrw"}},
                                        {"LNEG", {OpCode::LNEG, "rw"}},
                                        {"LEQ", {OpCode::LEQ, "rrw"}},
                                        {"LNE", {OpCode::LNE, "rrw"}},
                                        {"LLT", {OpCode::LLT, "rrw"}},
                                        {"LLE", {OpCode::LLE, "rrw"}},
                                        {"LGT", {OpCode::LGT, "rrw"}},
                                        {"LGE", {OpCode::LGE, "rrw"}},
                                        {"LAND", {OpCode::LAND, "rrw"}},
                                        {"LOR", {OpCode::LOR, "rrw"}},
                                        {"BITAND", {OpCode::BITAND, ""}},
                                        {"BITOR", {OpCode::BITOR, ""}},
                                        {"BITXOR", {OpCode::BITXOR, ""}},
                                        {"BITNOT", {OpCode::BITNOT, ""}},
                                        {"RET", {OpCode::RET, ""}}};
} // namespace

AssemblyBlock assemble_block(std::string_view source,
                             const std::map<std::string, AssemblyLocal> &locals,
                             bool inline_block) {
    AssemblyBlock result;
    std::vector<Row> rows;
    std::map<std::string, std::uint32_t> labels;
    std::istringstream input{std::string(source)};
    std::string line;
    std::size_t line_number{};
    while (std::getline(input, line)) {
        ++line_number;
        if (auto comment = line.find("//"); comment != std::string::npos)
            line.resize(comment);
        std::replace(line.begin(), line.end(), ',', ' ');
        std::istringstream statements(line);
        std::string statement;
        while (std::getline(statements, statement, ';')) {
            std::istringstream words(statement);
            std::string name;
            if (!(words >> name))
                continue;
            std::string next;
            // Accept both label: and label : (the language lexer inserts spaces).
            if (name.ends_with(':')) {
                name.pop_back();
                next = ":";
            } else {
                const auto position = words.tellg();
                words >> next;
                if (next != ":") {
                    words.clear();
                    words.seekg(position);
                }
            }
            if (next == ":") {
                if (!identifier(name) ||
                    !labels.emplace(name, static_cast<std::uint32_t>(rows.size())).second)
                    fail(line_number, "invalid or duplicate label: " + name);
                if (!(words >> name))
                    continue;
            }
            Row row{upper(name), {}, line_number};
            while (words >> next)
                row.operands.push_back(next);
            if (row.operands.size() == 2 && row.operands[0] == "-")
                row.operands = {"-" + row.operands[1]};
            if ((row.name == "PUSH" || row.name == "POP") && row.operands.size() == 3 &&
                row.operands[0] == "local" && row.operands[1] == "=")
                row.operands = {"local=" + row.operands[2]};
            if ((row.name == "PUSH" || row.name == "POP") && row.operands.size() == 1) {
                if (row.operands[0].starts_with("local="))
                    row.operands[0].erase(0, 6);
                if (row.name == "POP")
                    row.name = "POP_LOCAL";
            }
            rows.push_back(std::move(row));
        }
    }
    if (rows.size() > 65535)
        fail(1, "assembly block exceeds 65535 instructions");
    std::map<std::uint32_t, AssemblyLocal> slots;
    for (const auto &[name, local] : locals) {
        (void)name;
        slots.emplace(local.slot, local);
    }
    std::vector<std::vector<std::uint32_t>> reads(rows.size()), writes(rows.size());
    for (std::size_t pc = 0; pc < rows.size(); ++pc) {
        const auto &row = rows[pc];
        const auto found = specs.find(row.name);
        if (found == specs.end())
            fail(row.line, "unsupported instruction: " + row.name);
        const auto &[opcode, roles] = found->second;
        if (row.operands.size() != roles.size())
            fail(row.line, row.name + " expects " + std::to_string(roles.size()) + " operands");
        if (inline_block && opcode == OpCode::RET)
            fail(row.line, "RET is not allowed inside inline asm; use Axiom return");
        Instruction ins{opcode};
        std::uint32_t *fields[]{&ins.a, &ins.b, &ins.c};
        for (std::size_t index = 0; index < roles.size(); ++index) {
            const auto &operand = row.operands[index];
            if (roles[index] == 't') {
                const auto target = labels.find(operand);
                if (target == labels.end())
                    fail(row.line, "undefined label: " + operand);
                *fields[index] = target->second;
            } else if (roles[index] == 'v') {
                Constant value;
                if (operand == "true" || operand == "false")
                    value = operand == "true";
                else {
                    std::int64_t integer{};
                    const auto parsed =
                        std::from_chars(operand.data(), operand.data() + operand.size(), integer);
                    if (parsed.ec != std::errc{} || parsed.ptr != operand.data() + operand.size())
                        fail(row.line, "constant must be an Axiom int or bool literal");
                    value = integer;
                }
                ins.a = static_cast<std::uint32_t>(result.constants.size());
                result.constants.push_back(std::move(value));
            } else {
                const auto local = locals.find(operand);
                if (local == locals.end())
                    fail(row.line, "unknown or inaccessible local slot: " + operand);
                if (roles[index] == 'w' && !local->second.writable)
                    fail(row.line, "cannot write const local: " + operand);
                if (opcode >= OpCode::LADD && opcode <= OpCode::LOR && local->second.slot >= 16)
                    fail(row.line, "slot operation requires a slot in 0..15");
                *fields[index] = local->second.slot;
                (roles[index] == 'r' ? reads[pc] : writes[pc]).push_back(local->second.slot);
            }
        }
        if (opcode == OpCode::LNEG) {
            ins.c = ins.b;
            ins.b = 0;
        }
        if (opcode == OpCode::RET)
            ins.a = 1;
        result.code.push_back(ins);
    }
    // A sentinel is a valid block-local target for a label at the closing brace.
    result.code.push_back({OpCode::nop});

    /*
     * Represents the abstract operand and local kinds at a point in the native
     * control-flow graph.
     */
    struct State {
        std::vector<bool> stack;
        std::set<std::uint32_t> initialized;
        std::vector<bool> protection;
    };

    std::vector<std::optional<State>> states(result.code.size());
    State initial;
    for (const auto &[slot, local] : slots)
        if (local.initialized)
            initial.initialized.insert(slot);
    states[0] = initial;
    std::deque<std::size_t> pending{0};
    const auto merge = [&](std::size_t target, const State &state) {
        if (!states[target]) {
            states[target] = state;
            pending.push_back(target);
        } else {
            auto &previous = *states[target];
            if (previous.stack != state.stack)
                fail(target < rows.size() ? rows[target].line : line_number,
                     "incompatible stack at label");
            if (previous.protection != state.protection)
                fail(target < rows.size() ? rows[target].line : line_number,
                     "incompatible protection stack at label");
            auto intersection = previous.initialized;
            std::erase_if(intersection, [&](auto slot) {
                return !state.initialized.contains(slot);
            });
            if (intersection != previous.initialized) {
                previous.initialized = std::move(intersection);
                pending.push_back(target);
            }
        }
    };
    while (!pending.empty()) {
        const auto pc = pending.front();
        pending.pop_front();
        auto state = *states[pc];
        if (pc == rows.size()) {
            if (!inline_block)
                fail(line_number, "reachable end of program requires RET");
            if (!state.stack.empty())
                fail(line_number, "inline asm must leave an empty stack");
            if (!state.protection.empty())
                fail(line_number, "inline asm must leave an empty protection stack");
            continue;
        }
        const auto &ins = result.code[pc];
        const auto &row = rows[pc];
        for (auto slot : reads[pc])
            if (!state.initialized.contains(slot))
                fail(row.line, "read of uninitialized slot " + std::to_string(slot));
        auto pop = [&]() {
            if (state.stack.empty())
                fail(row.line, "stack underflow");
            const bool type = state.stack.back();
            state.stack.pop_back();
            return type;
        };
        auto expect = [&](bool actual, bool boolean) {
            if (actual != boolean)
                fail(row.line, "instruction operand type mismatch (int/bool)");
        };
        if (ins.opcode == OpCode::push_local) {
            if (state.protection.size() == protection_stack_limit)
                fail(row.line, "protection stack exceeds 256 values");
            state.protection.push_back(slots.at(ins.a).boolean);
        } else if (ins.opcode == OpCode::pop_local) {
            if (state.protection.empty())
                fail(row.line, "protection stack underflow");
            expect(state.protection.back(), slots.at(ins.a).boolean);
            state.protection.pop_back();
        } else if (ins.opcode == OpCode::constant)
            state.stack.push_back(std::holds_alternative<bool>(result.constants[ins.a]));
        else if (ins.opcode == OpCode::LLCL)
            state.stack.push_back(slots.at(ins.a).boolean);
        else if (ins.opcode == OpCode::SLCL)
            expect(pop(), slots.at(ins.a).boolean);
        else if (ins.opcode == OpCode::pop)
            (void)pop();
        else if (ins.opcode == OpCode::BR)
            expect(pop(), true);
        else if (ins.opcode == OpCode::LIFJUMP)
            expect(slots.at(ins.a).boolean, true);
        else if (ins.opcode == OpCode::RET) {
            if (!state.protection.empty())
                fail(row.line, "RET requires an empty protection stack");
            expect(pop(), false);
            if (!state.stack.empty())
                fail(row.line, "RET requires exactly one int on stack");
        } else if (ins.opcode == OpCode::negate || ins.opcode == OpCode::BITNOT) {
            expect(pop(), false);
            state.stack.push_back(false);
        } else if (!writes[pc].empty() && ins.opcode != OpCode::SLCL) {
            const bool logical = ins.opcode == OpCode::LAND || ins.opcode == OpCode::LOR;
            const bool comparison = ins.opcode >= OpCode::LEQ && ins.opcode <= OpCode::LGE;
            for (auto slot : reads[pc])
                expect(slots.at(slot).boolean, logical);
            expect(slots.at(writes[pc].front()).boolean, logical || comparison);
        } else if (ins.opcode != OpCode::nop && ins.opcode != OpCode::jump) {
            const bool right = pop();
            const bool left = pop();
            const bool comparison =
                ins.opcode >= OpCode::equal && ins.opcode <= OpCode::greater_equal;
            if (ins.opcode == OpCode::equal || ins.opcode == OpCode::not_equal)
                expect(left, right);
            else {
                expect(left, false);
                expect(right, false);
            }
            state.stack.push_back(comparison);
        }
        if (state.stack.size() > 64)
            fail(row.line, "assembly stack exceeds 64 values");
        state.initialized.insert(writes[pc].begin(), writes[pc].end());
        if (ins.opcode == OpCode::jump)
            merge(ins.a, state);
        else if (ins.opcode == OpCode::BR) {
            merge(ins.a, state);
            merge(ins.b, state);
        } else if (ins.opcode == OpCode::LIFJUMP) {
            merge(ins.b, state);
            merge(ins.c, state);
        } else if (ins.opcode != OpCode::RET)
            merge(pc + 1, state);
    }
    // Report unused/unreachable code without deleting potentially trapping computations.
    std::set<std::uint32_t> used;
    for (std::size_t pc = 0; pc < rows.size(); ++pc)
        if (states[pc])
            used.insert(reads[pc].begin(), reads[pc].end());
    for (std::size_t pc = 0; pc < rows.size(); ++pc) {
        if (!states[pc])
            result.diagnostics.push_back("asm line " + std::to_string(rows[pc].line) +
                                         ": unreachable instruction");
        if (!inline_block)
            for (auto slot : writes[pc])
                if (!used.contains(slot)) {
                    result.diagnostics.push_back("asm line " + std::to_string(rows[pc].line) +
                                                 ": unused slot " + std::to_string(slot));
                    // Preserve evaluation and any overflow/division checks. Only discard the
                    // store itself when this program never reads the destination anywhere.
                    if (result.code[pc].opcode == OpCode::SLCL)
                        result.code[pc] = {OpCode::pop};
                }
    }
    return result;
}

/*
 * Build a verified program from text; symbolic branch destinations are
 * resolved before returning it.
 */
Program assemble_program(std::string_view source, std::uint32_t local_count) {
    const auto first = source.find_first_not_of(" \t\r\n");
    if (first != std::string_view::npos && source.substr(first).starts_with(".axasm"))
        return parse_assembly(source.substr(first));
    if (local_count > 16)
        throw FormatError("assembly program supports 0..16 int slots");
    std::map<std::string, AssemblyLocal> locals;
    for (std::uint32_t slot = 0; slot < local_count; ++slot)
        locals.emplace(std::to_string(slot), AssemblyLocal{slot});
    auto block = assemble_block(source, locals, false);
    Program program;
    program.minor =
        std::any_of(block.code.begin(), block.code.end(),
                    [](const auto &i) {
                        return i.opcode == OpCode::push_local || i.opcode == OpCode::pop_local;
                    })
            ? 8
            : 7;
    if (std::any_of(block.code.begin(), block.code.end(), [](const auto &i) {
            return i.opcode == OpCode::subtract;
        }))
        program.minor = 13;
    program.constants = std::move(block.constants);
    program.code = std::move(block.code);
    program.functions.push_back({"main", "_Fmaini", 0, 0, local_count, 64, 0,
                                 static_cast<std::uint32_t>(program.code.size()), 0});
    verify(program);
    (void)optimize(program);
    return program;
}
} // namespace axiom::bytecode
