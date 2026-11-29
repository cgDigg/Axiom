#include "axiom/cli.hpp"
#include "axiom/bytecode.hpp"
#include <iomanip>
#include <iostream>
#include <fstream>
#include <filesystem>
#include <iterator>
#include <string>

int main(int argc, char **argv) {
    try {
        bool list = false;
        std::filesystem::path input, output;
        for (int index = 1; index < argc; ++index) {
            const std::string option = argv[index];
            if (option == "--version")
                return axiom::cli::print_version("axbin-dump");
            if (option == "--silent")
                continue;
            else if (option == "--list" || option == "-list")
                list = true;
            else if (option == "-o" || option == "--file") {
                if (index + 1 >= argc || std::string(argv[index + 1]).empty() ||
                    std::string(argv[index + 1]).starts_with('-'))
                    throw std::runtime_error(option + " requires an output filename");
                if (!output.empty())
                    throw std::runtime_error("output filename specified more than once");
                output = argv[++index];
            } else if (!option.empty() && option[0] == '-')
                throw std::runtime_error("unknown option: " + option);
            else if (input.empty())
                input = option;
            else
                throw std::runtime_error("unexpected argument: " + option);
        }
        if (input.empty() || (!list && !output.empty()))
            throw std::runtime_error(
                "usage: axbin-dump [--silent] [--version] [--list] <file.axbin> [--file program.h|-o program.h]");
        const auto program = axiom::bytecode::read_file(input);
        if (list) {
            if (!output.empty() &&
                (std::filesystem::weakly_canonical(input) ==
                     std::filesystem::weakly_canonical(output) ||
                 (std::filesystem::exists(output) && std::filesystem::equivalent(input, output))))
                throw std::runtime_error("output must not overwrite input");
            std::ifstream stream(input, std::ios::binary);
            const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(stream)), {});
            if (stream.bad() || bytes.empty())
                throw std::runtime_error("cannot read bytecode bytes");
            std::ofstream file;
            if (!output.empty()) {
                file.open(output, std::ios::binary);
                if (!file)
                    throw std::runtime_error("cannot open list output");
            }
            auto &out = output.empty() ? std::cout : file;
            out << "/* Complete serialized AXBIN; pass to axiom_core_run_list. */\n#include <stddef.h>\nstatic const int axiom_program[] = {\n";
            for (std::size_t index = 0; index < bytes.size(); ++index) {
                if (index % 16 == 0)
                    out << "    ";
                out << static_cast<unsigned>(bytes[index]) << ',';
                out << (index % 16 == 15 || index + 1 == bytes.size() ? '\n' : ' ');
            }
            out << "};\nstatic const size_t axiom_program_count = sizeof(axiom_program) / sizeof(axiom_program[0]);\n";
            out.flush();
            if (!out)
                throw std::runtime_error("cannot write list output");
            return 0;
        }
        std::cout << "AXBIN " << program.major << '.' << program.minor
                  << " functions=" << program.functions.size()
                  << " constants=" << program.constants.size()
                  << " dependencies=" << program.dependencies.size() << '\n';
        for (const auto &dependency : program.dependencies)
            std::cout << "dependency " << dependency << '\n';
        for (std::size_t i = 0; i < program.functions.size(); ++i) {
            const auto &fn = program.functions[i];
            std::cout << "\nfunction[" << i << "] "
                      << ((program.flags & axiom::bytecode::stripped_symbols_flag)
                              ? "??"
                              : fn.name + " " + fn.symbol)
                      << '\n';
            for (std::uint32_t pc = fn.code_offset; pc < fn.code_offset + fn.code_count; ++pc) {
                const auto &ins = program.code.at(pc);
                std::cout << std::setw(6) << pc << "  " << std::left << std::setw(18)
                          << axiom::bytecode::opcode_name(ins.opcode) << std::right << ins.a << ' '
                          << ins.b << ' ' << ins.c;
                const auto annotation = axiom::bytecode::instruction_annotation(program, ins);
                if (!annotation.empty())
                    std::cout << "  ; " << annotation;
                std::cout << '\n';
            }
        }
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "axbin-dump: " << error.what() << '\n';
        return 1;
    }
}
