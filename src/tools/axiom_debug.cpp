#include "axiom/debug.hpp"
#include "axiom/language.hpp"
#include <bit>
#include <bitset>
#include <cctype>
#include <charconv>
#include <fstream>
#include <iostream>
#include <sstream>
#include <type_traits>

namespace {

struct DebugQuit {};

struct Frame {
    const axiom::bytecode::Program *program;
    std::uint32_t function;
    std::uint32_t pc;
};

template <class Variant> void show_binary(const Variant &value) {
    std::visit([](const auto &item) {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, std::monostate>)
            std::cout << "<empty>";
        else if constexpr (std::is_same_v<T, bool>)
            std::cout << std::bitset<8>(item);
        else if constexpr (std::is_same_v<T, std::int64_t> || std::is_same_v<T, double>)
            std::cout << std::bitset<64>(std::bit_cast<std::uint64_t>(item));
        else if constexpr (std::is_same_v<T, std::string>) {
            std::cout << "bytes(" << item.size() << ')';
            for (unsigned char byte : item)
                std::cout << ' ' << std::bitset<8>(byte);
        } else if constexpr (std::is_same_v<T, axiom::FunctionValue>)
            std::cout << "function " << std::bitset<32>(item.index);
        else if constexpr (std::is_same_v<T, std::shared_ptr<axiom::ArrayValue>>)
            std::cout << "<array reference>";
        else
            std::cout << "<object reference>";
    }, value);
}

bool parse_number(const std::string &text, std::size_t &value) {
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, value);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

std::optional<axiom::bytecode::Instruction>
manual_instruction(std::string name, std::istringstream &input, std::size_t slots,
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
        {"nop", O::nop, 0}, {"constant", O::constant, 1}, {"llcl", O::LLCL, 1},
        {"slcl", O::SLCL, 1}, {"pop", O::pop, 0}, {"add", O::ADD, 0},
        {"multiply", O::multiply, 0}, {"divide", O::divide, 0}, {"modulo", O::modulo, 0},
        {"negate", O::negate, 0}, {"equal", O::equal, 0}, {"not_equal", O::not_equal, 0},
        {"less", O::less, 0}, {"less_equal", O::less_equal, 0}, {"greater", O::greater, 0},
        {"greater_equal", O::greater_equal, 0}, {"ladd", O::LADD, 3}, {"lsub", O::LSUB, 3},
        {"lmul", O::LMUL, 3}, {"ldiv", O::LDIV, 3}, {"lmod", O::LMOD, 3},
        {"leq", O::LEQ, 3}, {"lne", O::LNE, 3}, {"llt", O::LLT, 3},
        {"lle", O::LLE, 3}, {"lgt", O::LGT, 3}, {"lge", O::LGE, 3},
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

int run_debugger(const std::filesystem::path &path, std::vector<std::string> args) {
    auto program = axiom::bytecode::read_file(path);
    std::vector<axiom::bytecode::Program::DebugRecord> records;
    auto debug_path = path;
    debug_path.replace_extension(".axdb");
    if (std::filesystem::exists(debug_path)) {
        try {
            records = axiom::read_debug_file(program, path);
        } catch (const std::exception &error) {
            std::cout << "debug symbols: " << error.what() << '\n';
        }
    }
    axiom::VirtualMachine vm(std::move(program), std::filesystem::absolute(path).parent_path(),
                             std::move(args));
    std::vector<Frame> frames;
    const axiom::bytecode::Program *main_program{};
    std::size_t remaining{};
    bool reported{};
    auto location = [&](const Frame &frame) {
        const auto &function = frame.program->functions.at(frame.function);
        std::cout << function.name << " [" << function.symbol << "] pc=" << frame.pc;
        const axiom::bytecode::Program::DebugRecord *best{};
        if (frame.program == main_program) {
            for (const auto &record : records)
                if (record.symbol == function.symbol && record.begin <= frame.pc &&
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
    hooks.instruction_result = [](const auto &instruction, auto next, const auto &slots,
                                  const auto &stack, const axiom::Value *returned,
                                  const std::exception *error) {
        using O = axiom::bytecode::OpCode;
        std::cout << "result " << axiom::bytecode::opcode_name(instruction.opcode) << ": ";
        if (error) {
            std::cout << "error: " << error->what() << '\n';
            return;
        }
        if (returned) {
            std::cout << "return=";
            show_binary(*returned);
            std::cout << '\n';
            return;
        }
        std::cout << "next=" << next << " stack=" << stack.size();
        if (!stack.empty()) {
            std::cout << " top=";
            show_binary(stack.back());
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
            show_binary(slots[*written]);
        }
        std::cout << '\n';
    };
    hooks.instruction = [&](const auto &active, auto, auto pc, const auto &slots, const auto &stack)
        -> std::optional<axiom::bytecode::Instruction> {
        frames.back().pc = pc;
        reported = false;
        auto show_instruction = [&](const auto &instruction, bool manual) {
            std::cout << "instruction " << (manual ? "manual" : std::to_string(pc)) << ' '
                      << axiom::bytecode::opcode_name(instruction.opcode) << ' '
                      << instruction.a << ' ' << instruction.b << ' ' << instruction.c;
            const auto note = axiom::bytecode::instruction_annotation(active, instruction);
            if (!note.empty())
                std::cout << " ; " << note;
            std::cout << std::endl;
        };
        if (remaining == 0) {
            std::cout << "paused at ";
            location(frames.back());
            for (;;) {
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
                    std::size_t count{};
                    if (!subject.empty() &&
                        (std::isalpha(static_cast<unsigned char>(subject.front())) != 0)) {
                        const auto manual = manual_instruction(subject, input, slots.size(),
                                                               active.constants.size());
                        if (manual) {
                            show_instruction(*manual, true);
                            return manual;
                        }
                        std::cout << "unsupported opcode or invalid operands\n";
                        continue;
                    }
                    remaining = 1;
                    if (subject.empty() || (parse_number(subject, count) && count > 0 &&
                                            !(input >> extra))) {
                        if (!subject.empty())
                            remaining = count;
                        break;
                    }
                    remaining = 0;
                    std::cout << "expected a positive instruction count\n";
                    continue;
                }
                input >> index >> extra;
                if (command == "show" && subject == "track" && index.empty()) {
                    std::cout << "track size=" << stack.size() << '\n';
                    for (std::size_t n = 0; n < stack.size(); ++n) {
                        std::cout << "track[" << n << "] = ";
                        show_binary(stack[n]);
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
                            show_binary(values[selected]);
                            std::cout << '\n';
                        }
                    };
                    if (subject == "slot")
                        dump(slots);
                    else
                        dump(active.constants);
                } else if (!command.empty()) {
                    std::cout << "commands: run [counts], run opcode [operands...], "
                                 "show track, show slot [slot], "
                                 "show const [const], quit\n";
                }
            }
        }
        --remaining;
        show_instruction(active.code.at(pc), false);
        return std::nullopt;
    };
    vm.set_execution_hooks(std::move(hooks));
    try {
        const auto result = vm.call("main");
        std::cout << "finished";
        if (const auto *code = std::get_if<std::int64_t>(&result))
            std::cout << " result=" << *code;
        std::cout << '\n';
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
        if (argc >= 3 && std::string_view(argv[1]) == "--run")
            return run_debugger(argv[2], std::vector<std::string>(argv + 3, argv + argc));
        if ((argc != 4 && argc != 6) || std::string(argv[2]) != "--source") {
            std::cerr << "usage: axiom-debug input.axbin --source source.ax [--line N]\n"
                         "       axiom-debug --run input.axbin [arguments...]\n";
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
