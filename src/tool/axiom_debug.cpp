#include "axiom/cli.hpp"
#include "axiom/debug.hpp"
#include "axiom/language.hpp"
#include "axiom/value_display.hpp"
#include <algorithm>
#include <bit>
#include <cctype>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <sstream>
#include <type_traits>

namespace {

struct DebugQuit {};

struct Frame {
    const axiom::bytecode::Program *program;
    std::uint32_t function;
    std::uint32_t pc;
};

void show_value(const axiom::bytecode::Program &program, const axiom::Value &value) {
    axiom::display::Options options;
    options.include_debug_metadata = true;
    axiom::display::write(std::cout, program, value, options);
}

// Constants and runtime values share their scalar alternatives.
template <class Variant>
void show_any(const axiom::bytecode::Program &program, const Variant &value) {
    show_value(program, std::visit([](const auto &item) -> axiom::Value { return item; }, value));
}

bool parse_number(const std::string &text, std::size_t &value) {
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, value);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

std::optional<axiom::Value> read_debug_value(std::istringstream &input) {
    std::string type, text, extra;
    if (!(input >> type >> std::quoted(text)) || input >> extra)
        return std::nullopt;
    if (type == "str" && text.size() <= 512)
        return text;
    if (type == "bool" && (text == "true" || text == "false"))
        return text == "true";
    if (type == "int") {
        std::int64_t value{};
        const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
        if (result.ec == std::errc{} && result.ptr == text.data() + text.size() &&
            value >= -4294967296LL && value <= axiom::bytecode::unsigned_integer_max)
            return value;
    }
    if (type == "float") {
        double value{};
        const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
        if (result.ec == std::errc{} && result.ptr == text.data() + text.size() &&
            std::isfinite(value))
            return value;
    }
    return std::nullopt;
}

std::optional<axiom::bytecode::Instruction> manual_instruction(std::string name,
                                                               std::istringstream &input,
                                                               std::size_t slots,
                                                               std::size_t constants) {
    using O = axiom::bytecode::OpCode;
    for (char &c : name)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    struct Command {
        std::string_view name;
        O opcode;
        unsigned operands;
    };

    static constexpr Command commands[] = {
        {"nop", O::nop, 0},           {"constant", O::constant, 1},
        {"llcl", O::LLCL, 1},         {"slcl", O::SLCL, 1},
        {"pop", O::pop, 0},           {"add", O::ADD, 0},
        {"multiply", O::multiply, 0}, {"divide", O::divide, 0},
        {"modulo", O::modulo, 0},     {"negate", O::negate, 0},
        {"equal", O::equal, 0},       {"not_equal", O::not_equal, 0},
        {"less", O::less, 0},         {"less_equal", O::less_equal, 0},
        {"greater", O::greater, 0},   {"greater_equal", O::greater_equal, 0},
        {"ladd", O::LADD, 3},         {"lsub", O::LSUB, 3},
        {"lmul", O::LMUL, 3},         {"ldiv", O::LDIV, 3},
        {"lmod", O::LMOD, 3},         {"leq", O::LEQ, 3},
        {"lne", O::LNE, 3},           {"llt", O::LLT, 3},
        {"lle", O::LLE, 3},           {"lgt", O::LGT, 3},
        {"lge", O::LGE, 3},
    };
    for (const auto &command : commands) {
        if (command.name != name)
            continue;
        axiom::bytecode::Instruction instruction{command.opcode};
        std::uint32_t *fields[]{&instruction.a, &instruction.b, &instruction.c};
        const auto limit = command.opcode == O::constant ? constants : slots;
        std::string argument;
        for (unsigned n = 0; n < command.operands; ++n) {
            std::size_t index{};
            if (!(input >> argument) || !parse_number(argument, index) || index >= limit)
                return std::nullopt;
            *fields[n] = static_cast<std::uint32_t>(index);
        }
        if (input >> argument)
            return std::nullopt;
        return instruction;
    }
    return std::nullopt;
}

std::string inferred_type(const axiom::Value &value) {
    return std::visit([](const auto &item) -> std::string {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, std::monostate>)
            return "<empty>";
        else if constexpr (std::is_same_v<T, bool>)
            return "bool";
        else if constexpr (std::is_same_v<T, std::int64_t>)
            return "int";
        else if constexpr (std::is_same_v<T, std::uint64_t>)
            return "unsigned int";
        else if constexpr (std::is_same_v<T, double>)
            return "float";
        else if constexpr (std::is_same_v<T, std::string>)
            return "str";
        else if constexpr (std::is_same_v<T, axiom::FunctionValue>)
            return "fhandle";
        else if constexpr (std::is_same_v<T, std::shared_ptr<axiom::ObjectValue>>)
            return item ? item->type_name : "<empty object>";
        else
            return "array/List";
    }, value);
}

bool inspect_type(const axiom::bytecode::Program &program, const std::string &type) {
    for (const auto &record : program.debug_records) {
        if (record.symbol != type || !record.annotations.starts_with("@type "))
            continue;
        std::cout << "type " << type << " | origin " << record.path << ':' << record.line
                  << "\nstruct " << type;
        const auto base = record.annotations.substr(6);
        if (!base.empty())
            std::cout << " extends " << base;
        std::cout << " {";
        for (const auto &field : program.debug_records)
            if (field.symbol == type && field.annotations.starts_with("@field "))
                std::cout << ' ' << axiom::display::field_label(program, type, field.column) << ';';
        std::cout << " }";
        axiom::display::write_methods(std::cout, program, type);
        std::cout << '\n';
        return true;
    }
    return false;
}

void inspect_value(const axiom::bytecode::Program &program, const axiom::bytecode::Function &function,
                   const std::vector<axiom::Value> &slots, const std::vector<axiom::Value> &stack,
                   const std::string &subject, const std::string &argument) {
    const auto stack_query = subject == "stack" && !argument.empty();
    const auto &values = stack_query ? stack : slots;
    std::size_t index{};
    const auto numbered = parse_number(argument.empty() ? subject : argument, index);
    const axiom::bytecode::Program::DebugRecord *local{};
    std::string declared_type;
    if (!stack_query)
        for (const auto &record : program.debug_records) {
            if (record.symbol != function.symbol || record.begin != function.code_offset ||
                !record.annotations.starts_with("@local "))
                continue;
            std::istringstream input(record.annotations.substr(7));
            std::string name, type;
            if (!(input >> std::quoted(name) >> std::quoted(type)))
                continue;
            if (numbered ? record.column == index : name == subject) {
                local = &record;
                declared_type = std::move(type);
                index = record.column;
            }
        }
    if ((numbered || local) && index < values.size()) {
        const auto &value = values[index];
        std::cout << "type " << (local ? declared_type : inferred_type(value)) << " | origin ";
        if (local)
            std::cout << local->path << ':' << local->line << " (slot " << index << ')';
        else
            std::cout << (stack_query ? "stack[" : "slot[") << index << ']';
        std::cout << '\n';
        if (const auto *object = std::get_if<std::shared_ptr<axiom::ObjectValue>>(&value);
            object && *object) {
            const auto type = std::find_if(program.debug_records.begin(), program.debug_records.end(),
                                           [&](const auto &record) {
                                               return record.symbol == (*object)->type_name &&
                                                      record.annotations.starts_with("@type ");
                                           });
            if (type != program.debug_records.end())
                std::cout << "declared at " << type->path << ':' << type->line << '\n';
        }
        show_value(program, value);
        std::cout << '\n';
        if (local && std::holds_alternative<std::monostate>(value))
            (void)inspect_type(program, declared_type);
    } else if (numbered)
        std::cout << "value index out of range\n";
    else if (argument.empty() && !subject.empty() && inspect_type(program, subject))
        return;
    else
        std::cout << "unknown value or type (named lookups require matching .axdb metadata)\n";
}

int run_debugger(const std::filesystem::path &path, std::vector<std::string> args,
                 const std::filesystem::path &symbols = {}, bool silent = false,
                 bool verbose = false) {
    auto program = axiom::bytecode::read_file(path);
    std::vector<axiom::bytecode::Program::DebugRecord> records;
    auto debug_path = symbols.empty() ? path : symbols;
    debug_path.replace_extension(".axdb");
    if (std::filesystem::exists(debug_path)) {
        try {
            records = axiom::read_debug_file(program, debug_path);
            for (const auto &record : records) {
                if (!record.annotations.starts_with("@function ") ||
                    record.line >= program.functions.size())
                    continue;
                auto &function = program.functions[record.line];
                function.name = record.annotations.substr(10);
                function.symbol = record.symbol;
            }
            if (std::any_of(records.begin(), records.end(), [](const auto &record) {
                    return record.annotations.starts_with("@function ");
                }))
                program.flags &= ~axiom::bytecode::stripped_symbols_flag;
        } catch (const std::exception &error) {
            std::cout << "debug symbols: " << error.what() << '\n';
        }
    }
    program.debug_records = records;
    axiom::VirtualMachine vm(std::move(program), std::filesystem::absolute(path).parent_path(),
                             std::move(args));
    std::vector<Frame> frames;
    const axiom::bytecode::Program *main_program{};
    std::size_t remaining{};
    std::string until;
    bool reported{};
    auto location = [&](const Frame &frame) {
        const auto &function = frame.program->functions.at(frame.function);
        std::cout << axiom::bytecode::function_label(*frame.program, function)
                  << " pc=" << frame.pc;
        const axiom::bytecode::Program::DebugRecord *best{};
        if (frame.program == main_program) {
            for (const auto &record : records)
                if (!record.annotations.starts_with("@local ") &&
                    record.symbol == function.symbol && record.begin <= frame.pc &&
                    frame.pc < record.end &&
                    (!best || record.end - record.begin <= best->end - best->begin))
                    best = &record;
        }
        if (best)
            std::cout << " " << best->path << ':' << best->line << ':' << best->column;
        std::cout << '\n';
    };
    axiom::VirtualMachine::ExecutionHooks hooks;
    hooks.debug_frame = [&](const auto &active, auto fi, bool enter) {
        if (enter) {
            if (!main_program)
                main_program = &active;
            frames.push_back({&active, fi, active.functions.at(fi).code_offset});
        } else {
            frames.pop_back();
        }
    };
    hooks.fault = [&](const std::exception &error) {
        reported = true;
        std::cout << "error before catch: " << error.what() << '\n';
        for (auto frame = frames.rbegin(); frame != frames.rend(); ++frame) {
            std::cout << "  at ";
            location(*frame);
        }
        std::cout << std::flush;
    };
    hooks.external_call = [](const auto &active, auto origin, const auto &function,
                             const auto &arguments, const axiom::Value *result) {
        if (result) {
            std::cout << "external return: ";
            show_value(active, *result);
            std::cout << '\n';
            return;
        }
        std::cout << "external call " << function.name << " via " << origin << '(';
        for (std::size_t n = 0; n < arguments.size(); ++n) {
            if (n)
                std::cout << ", ";
            show_value(active, arguments[n]);
        }
        std::cout << ")\n" << std::flush;
    };
    bool running_manual = false;
    hooks.instruction_result = [&](const auto &instruction, auto next, const auto &slots,
                                   const auto &stack, const axiom::Value *returned,
                                   const std::exception *error) {
        using O = axiom::bytecode::OpCode;
        const auto &shown = frames.empty() ? *main_program : *frames.back().program;
        const bool manual = std::exchange(running_manual, false);
        if (!verbose) {
            if (manual && error)
                std::cout << "manual instruction error: " << error->what() << '\n';
            return;
        }
        std::cout << "result " << axiom::bytecode::opcode_name(instruction.opcode) << ": ";
        if (error) {
            std::cout << "error: " << error->what() << '\n';
            return;
        }
        if (returned) {
            std::cout << "return=";
            show_value(shown, *returned);
            std::cout << '\n';
            return;
        }
        std::cout << "next=" << next << " stack=" << stack.size();
        if (!stack.empty()) {
            std::cout << " top=";
            show_value(shown, stack.back());
        }
        const auto opcode = instruction.opcode;
        std::optional<std::uint32_t> written;
        if (opcode == O::SLCL || opcode == O::pop_local || opcode == O::free_local)
            written = instruction.a;
        else if ((opcode >= O::LADD && opcode <= O::LOR) || opcode == O::LCALL ||
                 opcode == O::LBITAND || opcode == O::LBITOR || opcode == O::LBITXOR ||
                 opcode == O::LSHL || opcode == O::LSHR)
            written = opcode == O::LNEG ? instruction.b : instruction.c;
        else if (opcode == O::LBITNOT)
            written = instruction.b;
        if (written && *written < slots.size()) {
            std::cout << " slot[" << *written << "]=";
            show_value(shown, slots[*written]);
        }
        std::cout << '\n';
    };
    hooks.instruction = [&](const auto &active, auto, auto pc, auto &slots,
                            auto &stack) -> std::optional<axiom::bytecode::Instruction> {
        frames.back().pc = pc;
        reported = false;
        using O = axiom::bytecode::OpCode;
        const auto opcode = active.code.at(pc).opcode;
        if (!until.empty() && ((until == "uc" && (opcode == O::call || opcode == O::LCALL ||
                                                  opcode == O::call_indirect)) ||
                               (until == "ur" && opcode == O::RET))) {
            until.clear();
            remaining = 0;
        }
        auto show_instruction = [&](const auto &instruction, bool manual) {
            std::cout << "instruction " << (manual ? "manual" : std::to_string(pc)) << ' '
                      << axiom::bytecode::opcode_name(instruction.opcode) << ' ' << instruction.a
                      << ' ' << instruction.b << ' ' << instruction.c;
            const auto note = axiom::bytecode::instruction_annotation(active, instruction);
            if (!note.empty())
                std::cout << " ; " << note;
            std::cout << std::endl;
        };
        if (remaining == 0 && until.empty()) {
            if (!silent) {
                std::cout << "paused at ";
                location(frames.back());
            }
            for (;;) {
                if (!silent)
                    std::cout << "debug> " << std::flush;
                std::string line;
                if (!std::getline(std::cin, line))
                    throw DebugQuit{};
                std::istringstream input(line);
                std::string command, subject, index, extra;
                input >> command >> subject;
                if (command == "quit" && subject.empty())
                    throw DebugQuit{};
                if (command == "run") {
                    if ((subject == "uc" || subject == "ur") && !(input >> extra)) {
                        until = subject;
                        break;
                    }
                    std::size_t count{};
                    if (!subject.empty() &&
                        (std::isalpha(static_cast<unsigned char>(subject.front())) != 0)) {
                        const auto manual = manual_instruction(subject, input, slots.size(),
                                                               active.constants.size());
                        if (manual) {
                            running_manual = true;
                            if (verbose)
                                show_instruction(*manual, true);
                            return manual;
                        }
                        std::cout << "unsupported opcode or invalid operands\n";
                        continue;
                    }
                    remaining = 1;
                    if (subject.empty() ||
                        (parse_number(subject, count) && count > 0 && !(input >> extra))) {
                        if (!subject.empty())
                            remaining = count;
                        break;
                    }
                    remaining = 0;
                    std::cout << "expected a positive instruction count\n";
                    continue;
                }
                if (command == "set" && (subject == "slot" || subject == "stack")) {
                    std::size_t selected{};
                    auto &values = subject == "slot" ? slots : stack;
                    if (!(input >> index) || !parse_number(index, selected) ||
                        selected >= values.size()) {
                        std::cout << subject << " index out of range\n";
                        continue;
                    }
                    auto value = read_debug_value(input);
                    if (!value) {
                        std::cout << "expected int, float, bool or str followed by a value\n";
                        continue;
                    }
                    values[selected] = std::move(*value);
                    std::cout << subject << '[' << selected << "] = ";
                    show_any(active, values[selected]);
                    std::cout << '\n';
                    continue;
                }
                if (command == "push" && subject == "stack") {
                    auto value = read_debug_value(input);
                    if (!value ||
                        stack.size() >= active.functions.at(frames.back().function).max_stack) {
                        std::cout << "invalid value or stack capacity exceeded\n";
                        continue;
                    }
                    stack.push_back(std::move(*value));
                    std::cout << "track size=" << stack.size() << '\n';
                    continue;
                }
                if (command == "pop" && subject == "stack" && !(input >> extra)) {
                    if (stack.empty())
                        std::cout << "stack underflow\n";
                    else {
                        stack.pop_back();
                        std::cout << "track size=" << stack.size() << '\n';
                    }
                    continue;
                }
                if (command == "value") {
                    input >> index >> extra;
                    if (extra.empty() && (index.empty() || subject == "slot" || subject == "stack"))
                        inspect_value(active, active.functions.at(frames.back().function),
                                      slots, stack, subject, index);
                    else
                        std::cout << "usage: value name|type|slot-index, value slot|stack index\n";
                    continue;
                }
                input >> index >> extra;
                if (command == "show" && subject == "track" && index.empty()) {
                    std::cout << "track size=" << stack.size() << '\n';
                    for (std::size_t n = 0; n < stack.size(); ++n) {
                        std::cout << "track[" << n << "] = ";
                        show_value(active, stack[n]);
                        std::cout << '\n';
                    }
                } else if (command == "show" && (subject == "slot" || subject == "const") &&
                           extra.empty()) {
                    const auto dump = [&](const auto &values) {
                        std::size_t selected{};
                        if (!index.empty() &&
                            (!parse_number(index, selected) || selected >= values.size())) {
                            std::cout << subject << " index out of range\n";
                            return;
                        }
                        const auto end = index.empty() ? values.size() : selected + 1;
                        for (; selected < end; ++selected) {
                            std::cout << subject << '[' << selected << "] = ";
                            show_any(active, values[selected]);
                            std::cout << '\n';
                        }
                    };
                    if (subject == "slot")
                        dump(slots);
                    else
                        dump(active.constants);
                } else if (!command.empty()) {
                    std::cout
                        << "commands: run [counts], run uc, run ur, run opcode [operands...], "
                           "set slot|stack index type value, push stack type value, pop stack, "
                           "show track, show slot [slot], "
                           "show const [const], value name|type|slot-index, value slot|stack index, quit\n";
                }
            }
        }
        if (remaining > 0)
            --remaining;
        const auto &current = active.code.at(pc);
        if (verbose)
            show_instruction(current, false);
        return std::nullopt;
    };
    vm.set_execution_hooks(std::move(hooks));
    try {
        const auto result = vm.call("main");
        if (!silent) {
            std::cout << "finished";
            if (const auto *code = std::get_if<std::int64_t>(&result))
                std::cout << " result=" << *code;
            std::cout << '\n';
        }
    } catch (const DebugQuit &) {
        return 0;
    } catch (const std::exception &error) {
        if (!reported)
            std::cout << "error: " << error.what() << '\n';
        return 1;
    }
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    try {
        bool silent{}, verbose{};
        while (argc > 1 && (std::string_view(argv[1]) == "--silent" ||
                            std::string_view(argv[1]) == "-v")) {
            (std::string_view(argv[1]) == "-v" ? verbose : silent) = true;
            --argc;
            ++argv;
        }
        if (argc > 1 && std::string_view(argv[1]) == "--version")
            return axiom::cli::print_version("axiom-debug");
        if (argc >= 3 && std::string_view(argv[1]) == "--run") {
            int begin = 3;
            std::filesystem::path symbols;
            if (argc > begin && std::string_view(argv[begin]) == "--symbols") {
                if (argc <= begin + 1)
                    throw std::runtime_error("--symbols requires an .axdb path");
                symbols = argv[begin + 1];
                begin += 2;
                if (!std::filesystem::is_regular_file(symbols))
                    throw std::runtime_error("cannot open debug symbols: " + symbols.string());
            }
            return run_debugger(argv[2], std::vector<std::string>(argv + begin, argv + argc),
                                symbols, silent, verbose);
        }
        if ((argc != 4 && argc != 6) || std::string(argv[2]) != "--source") {
            std::cerr
                << "usage: axiom-debug [--silent] [-v] [--version] input.axbin --source source.ax [--line N]\n"
                   "       axiom-debug [--silent] [-v] [--version] --run input.axbin [--symbols file.axdb] [arguments...]\n";
            return 2;
        }
        unsigned long requested_line{};
        if (argc == 6) {
            if (std::string(argv[4]) != "--line")
                throw std::runtime_error("expected --line");
            std::size_t parsed{};
            requested_line = std::stoul(argv[5], &parsed);
            if (!requested_line || parsed != std::string(argv[5]).size())
                throw std::runtime_error("invalid line number");
        }
        const auto program = axiom::bytecode::read_file(argv[1]);
        const auto records = axiom::read_debug_file(program, argv[1]);
        const auto source = std::filesystem::weakly_canonical(argv[3]);
        std::ifstream input(source);
        if (!input)
            throw std::runtime_error("cannot read source");
        const auto source_hash = axiom::source_fingerprint(source);
        std::vector<std::string> lines;
        std::string line;
        while (std::getline(input, line))
            lines.push_back(line);
        bool matched = false;
        for (const auto &r : records) {
            if (r.annotations.starts_with("@local ") || r.annotations.starts_with("@type ") ||
                r.annotations.starts_with("@field ") || r.annotations.starts_with("@method "))
                continue;
            if (!r.path.empty() && std::filesystem::weakly_canonical(r.path) != source)
                continue;
            if (r.source_hash && r.source_hash != source_hash)
                throw std::runtime_error("source has changed since compilation");
            if (requested_line && r.line != requested_line)
                continue;
            if (!r.line || r.line > lines.size())
                throw std::runtime_error("source line is unavailable");
            matched = true;
            std::cout << source.string() << ':' << r.line << ':' << r.column << " " << r.symbol
                      << " " << r.annotations << '\n'
                      << r.line << " | " << lines[r.line - 1] << '\n';
            if (r.begin == r.end)
                std::cout << "  (no runtime instructions)\n";
            for (auto pc = r.begin; pc < r.end; ++pc) {
                const auto &i = program.code[pc];
                std::cout << "  " << pc << " " << axiom::bytecode::opcode_name(i.opcode) << " "
                          << i.a << " " << i.b << " " << i.c << '\n';
                const auto note = axiom::bytecode::instruction_annotation(program, i);
                if (!note.empty())
                    std::cout << "    ; " << note << '\n';
            }
        }
        if (!matched)
            throw std::runtime_error("no debug records for this source");
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "debug error: " << e.what() << '\n';
        return 1;
    }
}
