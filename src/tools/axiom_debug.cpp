#include "axiom/debug.hpp"
#include "axiom/language.hpp"
#include <bit>
#include <bitset>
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
    hooks.instruction = [&](const auto &active, auto, auto pc, const auto &slots, const auto &stack) {
        frames.back().pc = pc;
        reported = false;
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
                input >> command >> subject >> index >> extra;
                if (command == "quit" && subject.empty())
                    throw DebugQuit{};
                if (command == "run" && index.empty()) {
                    remaining = 1;
                    if (subject.empty() || (parse_number(subject, remaining) && remaining > 0))
                        break;
                    remaining = 0;
                    std::cout << "expected a positive instruction count\n";
                } else if (command == "show" && subject == "track" && index.empty()) {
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
                    std::cout << "commands: run [counts], show track, show slot [slot], "
                                 "show const [const], quit\n";
                }
            }
        }
        --remaining;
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
