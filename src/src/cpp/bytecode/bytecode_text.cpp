/*
 * Module: Round-trips complete AXBIN metadata and instructions through
 * readable text assembly with symbolic block labels.
 */

#include "axiom/assembler.hpp"
#include <algorithm>
#include <bit>
#include <charconv>
#include <cctype>
#include <cstdio>
#include <sstream>
#include <array>
#include <set>

namespace axiom::bytecode {
namespace {
[[noreturn]] void error(std::size_t line, const std::string &message) {
    throw FormatError("axasm line " + std::to_string(line) + ": " + message);
}

std::string quote(std::string_view text) {
    constexpr char hex[] = "0123456789abcdef";
    std::string result = "\"";
    for (unsigned char ch : text) {
        if (ch == '\\' || ch == '"') {
            result += '\\';
            result += static_cast<char>(ch);
        } else if (ch < 32 || ch == 127) {
            result += "\\x";
            result += hex[ch >> 4];
            result += hex[ch & 15];
        } else
            result += static_cast<char>(ch);
    }
    return result + '"';
}

int hex_digit(char ch) {
    if (ch >= '0' && ch <= '9')
        return ch - '0';
    if (ch >= 'a' && ch <= 'f')
        return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F')
        return ch - 'A' + 10;
    return -1;
}

std::string quoted(std::istream &input, std::size_t line) {
    input >> std::ws;
    if (input.get() != '"')
        error(line, "expected quoted string");
    std::string value;
    for (int next; (next = input.get()) != EOF;) {
        auto ch = static_cast<char>(next);
        if (ch == '"')
            return value;
        if (ch == '\\') {
            const auto escape = input.get();
            if (escape == 'x') {
                const auto high = hex_digit(static_cast<char>(input.get()));
                const auto low = hex_digit(static_cast<char>(input.get()));
                if (high < 0 || low < 0)
                    error(line, "invalid hexadecimal string escape");
                ch = static_cast<char>((high << 4) | low);
            } else if (escape == '\\' || escape == '"')
                ch = static_cast<char>(escape);
            else
                error(line, "invalid string escape (use \\xNN for control bytes)");
        }
        value += ch;
    }
    error(line, "unterminated quoted string");
}

template <class T> T number(std::istream &input, std::size_t line) {
    std::string token;
    input >> token;
    T result{};
    const auto parsed = std::from_chars(token.data(), token.data() + token.size(), result);
    if (token.empty() || parsed.ec != std::errc{} || parsed.ptr != token.data() + token.size())
        error(line, "invalid or out-of-range integer: " + token);
    return result;
}

bool target(OpCode opcode, unsigned operand) {
    return ((opcode == OpCode::jump || opcode == OpCode::try_begin || opcode == OpCode::BR) &&
            operand == 0) ||
           (opcode == OpCode::BR && operand == 1) || (opcode == OpCode::LIFJUMP && operand >= 1);
}

std::string upper(std::string value) {
    for (auto &ch : value)
        ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return value;
}

std::array<std::string_view, 3> fields(OpCode op) {
    if ((op >= OpCode::LADD && op <= OpCode::LOR && op != OpCode::LNEG) ||
        (op >= OpCode::LBITAND && op <= OpCode::LBITXOR) || op == OpCode::LSHL ||
        op == OpCode::LSHR)
        return {"left", "right", "dest"};
    switch (op) {
    case OpCode::constant:
        return {"const", "", ""};
    case OpCode::checked_unsigned:
        return {"operation", "floating", ""};
    case OpCode::LLCL:
    case OpCode::SLCL:
    case OpCode::free_local:
    case OpCode::push_local:
    case OpCode::pop_local:
        return {"local", "", ""};
    case OpCode::jump:
        return {"target", "", ""};
    case OpCode::BR:
        return {"true", "false", ""};
    case OpCode::LIFJUMP:
        return {"local", "true", "false"};
    case OpCode::call:
        return {"function", "args", ""};
    case OpCode::LCALL:
        return {"function", "args", "dest"};
    case OpCode::RET:
        return {"returns", "", ""};
    case OpCode::function_ref:
        return {"function", "", ""};
    case OpCode::LNEG:
    case OpCode::LBITNOT:
        return {"source", "", "dest"};
    case OpCode::try_begin:
        return {"handler", "filter", "message"};
    case OpCode::load_member:
    case OpCode::store_member:
        return {"member", "", ""};
    case OpCode::load_static:
    case OpCode::store_static:
        return {"global", "", ""};
    case OpCode::new_object:
        return {"type", "members", "ancestry"};
    case OpCode::make_array:
        return {"count", "type", ""};
    default:
        return {"a", "b", "c"};
    }
}

std::string readable_name(std::string_view name) {
    std::string result;
    for (unsigned char ch : name)
        result += (ch < 128 && (std::isalnum(ch) || ch == '_')) ? static_cast<char>(ch) : '_';
    return result.empty() ? "function" : result;
}
} // namespace

/*
 * Emit all metadata needed for round-trip assembly, replacing numerical branch
 * addresses with scoped labels.
 */
std::string format_assembly(const Program &program) {
    verify(program);
    std::ostringstream out;
    out << ".axasm 1\n.program " << program.major << ' ' << program.minor << ' ' << program.flags
        << ' ' << program.entry_function << '\n';
    for (const auto &value : program.strings)
        out << ".string " << quote(value) << '\n';
    for (const auto &value : program.dependencies)
        out << ".dependency " << quote(value) << '\n';
    for (const auto &constant : program.constants) {
        out << ".constant ";
        if (std::holds_alternative<std::monostate>(constant))
            out << "null";
        else if (const auto *boolean = std::get_if<bool>(&constant))
            out << "bool " << (*boolean ? 1 : 0);
        else if (const auto *integer = std::get_if<std::int64_t>(&constant))
            out << "int " << *integer;
        else if (const auto *unsigned_value = std::get_if<std::uint64_t>(&constant))
            out << "uint " << *unsigned_value;
        else if (const auto *floating = std::get_if<double>(&constant))
            out << "float " << std::bit_cast<std::uint64_t>(*floating);
        else
            out << "str " << quote(std::get<std::string>(constant));
        out << '\n';
    }
    for (const auto &fn : program.functions)
        out << ".function " << quote(fn.name) << ' ' << quote(fn.symbol) << ' ' << fn.return_type
            << ' ' << fn.parameter_count << ' ' << fn.local_count << ' ' << fn.max_stack << ' '
            << fn.code_offset << ' ' << fn.code_count << ' ' << fn.flags << '\n';
    for (const auto &record : program.debug_records)
        out << ".debug " << quote(record.path) << ' ' << quote(record.symbol) << ' '
            << quote(record.annotations) << ' ' << record.line << ' ' << record.column << ' '
            << record.begin << ' ' << record.end << ' ' << record.source_hash << '\n';
    std::map<std::uint32_t, std::string> labels;
    std::map<std::uint32_t, std::string> function_names;
    std::map<std::string, unsigned> counts;
    for (const auto &function : program.functions)
        if (function.code_count)
            ++counts[readable_name(function.name)];
    for (std::size_t fi = 0; fi < program.functions.size(); ++fi) {
        const auto &fn = program.functions[fi];
        if (!fn.code_count)
            continue;
        const auto prefix = "fn_" + std::to_string(fi) + "_" + readable_name(fn.name);
        const auto base = readable_name(fn.name);
        function_names[fn.code_offset] =
            counts[base] == 1 ? base : base + "_overload_" + std::to_string(fi);
        labels[fn.code_offset] = prefix + "_entry";
        std::map<std::uint32_t, std::string> blocks;
        for (auto pc = fn.code_offset; pc < fn.code_offset + fn.code_count; ++pc) {
            const auto &ins = program.code[pc];
            const std::uint32_t operands[]{ins.a, ins.b, ins.c};
            for (unsigned operand = 0; operand < 3; ++operand) {
                if (!target(ins.opcode, operand))
                    continue;
                auto &kind = blocks[operands[operand]];
                if (operands[operand] <= pc)
                    kind = "loop";
                else if (kind.empty())
                    kind = ins.opcode == OpCode::try_begin ? "catch"
                           : ins.opcode == OpCode::BR      ? (operand == 0 ? "true" : "false")
                           : ins.opcode == OpCode::LIFJUMP ? (operand == 1 ? "true" : "false")
                                                           : "block";
            }
        }
        unsigned block{};
        for (const auto &[pc, kind] : blocks)
            if (!labels.contains(pc))
                labels[pc] = prefix + "_" + kind + "_" + std::to_string(++block);
    }
    out << "\n.code\n# Operands are named; unspecified fields default to zero.\n";
    for (std::size_t pc = 0; pc < program.code.size(); ++pc) {
        const auto &ins = program.code[pc];
        if (const auto function = function_names.find(static_cast<std::uint32_t>(pc));
            function != function_names.end())
            out << "\nfunc " << function->second << ":\n";
        if (const auto label = labels.find(static_cast<std::uint32_t>(pc)); label != labels.end())
            out << '\n' << label->second << ":\n";
        out << "    " << (ins.opcode == OpCode::pop_local ? "pop" : opcode_name(ins.opcode));
        const auto names = fields(ins.opcode);
        constexpr std::array<std::string_view, 3> raw_names{"a", "b", "c"};
        const std::uint32_t operands[]{ins.a, ins.b, ins.c};
        for (unsigned operand = 0; operand < 3; ++operand) {
            if (names[operand].empty() && operands[operand] == 0)
                continue;
            if (names[operand] == raw_names[operand] && operands[operand] == 0)
                continue;
            out << ' ' << (names[operand].empty() ? raw_names[operand] : names[operand]) << '=';
            if (target(ins.opcode, operand))
                out << labels.at(operands[operand]);
            else
                out << operands[operand];
        }
        if (ins.format)
            out << " format=" << static_cast<unsigned>(ins.format);
        if (ins.flags)
            out << " flags=" << static_cast<unsigned>(ins.flags);
        const auto annotation = instruction_annotation(program, ins);
        if (!annotation.empty())
            out << " # " << quote(annotation);
        out << '\n';
    }
    return out.str();
}

/*
 * Read metadata and instructions, then resolve symbolic targets after all
 * blocks have been recorded.
 */
Program parse_assembly(std::string_view source) {
    Program program;
    std::istringstream input{std::string(source)};
    std::string text;
    std::size_t line{};
    bool header{}, metadata{}, code{};

    struct Fixup {
        std::uint32_t pc;
        unsigned operand;
        std::string label;
        std::size_t line;
    };

    std::map<std::string, std::uint32_t> labels;
    std::set<std::string> function_scopes;
    std::string scope;
    std::vector<Fixup> fixups;
    std::map<std::string, OpCode> opcodes;
    for (unsigned value = 0; value <= static_cast<unsigned>(OpCode::subtract); ++value) {
        const auto opcode = static_cast<OpCode>(value);
        opcodes.emplace(upper(opcode_name(opcode)), opcode);
    }
    opcodes.emplace("POP_LOCAL", OpCode::pop_local);
    while (std::getline(input, text)) {
        ++line;
        std::istringstream row(text);
        std::string name;
        if (!(row >> name) || name.starts_with('#'))
            continue;
        if (!header && name != ".axasm")
            error(line, "expected .axasm 1 header");
        if (name == ".axasm") {
            if (header || number<unsigned>(row, line) != 1)
                error(line, "duplicate or unsupported .axasm header");
            header = true;
        } else if (name == ".program") {
            if (metadata || code)
                error(line, "duplicate or misplaced .program");
            program.major = number<std::uint16_t>(row, line);
            program.minor = number<std::uint16_t>(row, line);
            program.flags = number<std::uint32_t>(row, line);
            program.entry_function = number<std::uint32_t>(row, line);
            metadata = true;
        } else if (!metadata)
            error(line, "expected .program metadata");
        else if (name == ".code") {
            if (code)
                error(line, "duplicate .code");
            code = true;
        } else if (!code) {
            if (name == ".string")
                program.strings.push_back(quoted(row, line));
            else if (name == ".dependency")
                program.dependencies.push_back(quoted(row, line));
            else if (name == ".constant") {
                std::string kind;
                row >> kind;
                if (kind == "null")
                    program.constants.emplace_back(std::monostate{});
                else if (kind == "bool") {
                    const auto value = number<unsigned>(row, line);
                    if (value > 1)
                        error(line, "bool constant must be 0 or 1");
                    program.constants.emplace_back(value != 0);
                } else if (kind == "int")
                    program.constants.emplace_back(number<std::int64_t>(row, line));
                else if (kind == "uint")
                    program.constants.emplace_back(number<std::uint64_t>(row, line));
                else if (kind == "float")
                    program.constants.emplace_back(
                        std::bit_cast<double>(number<std::uint64_t>(row, line)));
                else if (kind == "str")
                    program.constants.emplace_back(quoted(row, line));
                else
                    error(line, "unknown constant kind: " + kind);
            } else if (name == ".function") {
                Function fn;
                fn.name = quoted(row, line);
                fn.symbol = quoted(row, line);
                fn.return_type = number<std::uint32_t>(row, line);
                fn.parameter_count = number<std::uint32_t>(row, line);
                fn.local_count = number<std::uint32_t>(row, line);
                fn.max_stack = number<std::uint32_t>(row, line);
                fn.code_offset = number<std::uint32_t>(row, line);
                fn.code_count = number<std::uint32_t>(row, line);
                fn.flags = number<std::uint32_t>(row, line);
                program.functions.push_back(std::move(fn));
            } else if (name == ".debug") {
                Program::DebugRecord record;
                record.path = quoted(row, line);
                record.symbol = quoted(row, line);
                record.annotations = quoted(row, line);
                record.line = number<std::uint32_t>(row, line);
                record.column = number<std::uint32_t>(row, line);
                record.begin = number<std::uint32_t>(row, line);
                record.end = number<std::uint32_t>(row, line);
                record.source_hash = number<std::uint64_t>(row, line);
                program.debug_records.push_back(std::move(record));
            } else
                error(line, "unknown metadata directive: " + name);
        } else {
            if (name == "func") {
                std::string function;
                if (!(row >> function) || !function.ends_with(':'))
                    error(line, "expected func name:");
                function.pop_back();
                if (function.empty() || !function_scopes.insert(function).second)
                    error(line, "empty or duplicate function scope");
                if (std::none_of(program.functions.begin(), program.functions.end(),
                                 [&](const Function &fn) {
                                     return fn.code_count && fn.code_offset == program.code.size();
                                 }))
                    error(line, "func must begin at a declared function entry");
                scope = function + ".";
                row >> std::ws;
                if (row.peek() != EOF && row.peek() != '#')
                    error(line, "unexpected text after function scope");
                continue;
            }
            if (name.ends_with(':')) {
                name.pop_back();
                if (name.empty() ||
                    !labels.emplace(scope + name, static_cast<std::uint32_t>(program.code.size()))
                         .second)
                    error(line, "empty or duplicate label: " + name);
                if (!(row >> name) || name.starts_with('#'))
                    continue;
            }
            const auto opcode = opcodes.find(upper(name));
            if (opcode == opcodes.end())
                error(line, "unknown instruction: " + name);
            Instruction ins{opcode->second};
            std::uint32_t *operands[]{&ins.a, &ins.b, &ins.c};
            row >> std::ws;
            const auto rest = row.tellg();
            std::string first;
            row >> first;
            if (ins.opcode == OpCode::pop && first.starts_with("local="))
                ins.opcode = OpCode::pop_local;
            row.clear();
            if (rest != std::streampos(-1))
                row.seekg(rest);
            const bool named =
                first.empty() || first.starts_with('#') || first.find('=') != std::string::npos;
            if (named) {
                std::set<unsigned> assigned;
                const auto names = fields(ins.opcode);
                std::string token;
                while (row >> token) {
                    if (token.starts_with('#'))
                        break;
                    const auto split = token.find('=');
                    if (split == std::string::npos || split + 1 == token.size())
                        error(line, "expected name=value operand");
                    const auto key = token.substr(0, split);
                    const auto value = token.substr(split + 1);
                    unsigned field = 5;
                    if (key == "a" || key == "b" || key == "c")
                        field = static_cast<unsigned>(key[0] - 'a');
                    else if (key == "format")
                        field = 3;
                    else if (key == "flags")
                        field = 4;
                    else
                        for (unsigned operand = 0; operand < 3; ++operand)
                            if (!names[operand].empty() && key == names[operand])
                                field = operand;
                    if (field == 5 || !assigned.insert(field).second)
                        error(line, "unknown or duplicate operand: " + key);
                    if (field < 3 && target(ins.opcode, field))
                        fixups.push_back({static_cast<std::uint32_t>(program.code.size()), field,
                                          scope + value, line});
                    else {
                        std::istringstream numeric(value);
                        const auto parsed = number<std::uint32_t>(numeric, line);
                        if (field < 3)
                            *operands[field] = parsed;
                        else {
                            if (parsed > 255)
                                error(line, "instruction format/flags must fit one byte");
                            (field == 3 ? ins.format : ins.flags) =
                                static_cast<std::uint8_t>(parsed);
                        }
                    }
                }
                for (unsigned operand = 0; operand < 3; ++operand)
                    if (target(ins.opcode, operand) && !assigned.contains(operand))
                        error(line, "missing jump label");
                program.code.push_back(ins);
                continue;
            }
            for (unsigned operand = 0; operand < 3; ++operand) {
                if (target(ins.opcode, operand)) {
                    std::string label;
                    if (!(row >> label))
                        error(line, "missing jump label");
                    fixups.push_back({static_cast<std::uint32_t>(program.code.size()), operand,
                                      scope + label, line});
                } else
                    *operands[operand] = number<std::uint32_t>(row, line);
            }
            const auto format = number<unsigned>(row, line);
            const auto flags = number<unsigned>(row, line);
            if (format > 255 || flags > 255)
                error(line, "instruction format/flags must fit one byte");
            ins.format = static_cast<std::uint8_t>(format);
            ins.flags = static_cast<std::uint8_t>(flags);
            program.code.push_back(ins);
        }
        row >> std::ws;
        if (row.peek() != EOF && row.peek() != '#')
            error(line, "unexpected trailing operands");
    }
    if (!header || !metadata || !code)
        error(line, "missing .axasm, .program or .code directive");
    for (const auto &fixup : fixups) {
        const auto found = labels.find(fixup.label);
        if (found == labels.end())
            error(fixup.line, "undefined label: " + fixup.label);
        auto &ins = program.code[fixup.pc];
        std::uint32_t *operands[]{&ins.a, &ins.b, &ins.c};
        *operands[fixup.operand] = found->second;
    }
    for (const auto &record : program.debug_records)
        if (record.begin > record.end || record.end > program.code.size())
            error(line, "debug range is outside the instruction stream");
    verify(program);
    return program;
}
} // namespace axiom::bytecode
