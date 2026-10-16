#include "axiom/debug.hpp"
#include <fstream>
#include <iostream>
#include <map>

int main(int argc, char **argv) {
    try {
        if ((argc != 4 && argc != 6) || std::string(argv[2]) != "--source") {
            std::cerr << "usage: axiom-debug input.axbin --source source.ax [--line N]\n";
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
