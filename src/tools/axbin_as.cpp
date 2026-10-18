#include "axiom/assembler.hpp"
#include <fstream>
#include <iostream>
#include <iterator>

int main(int argc, char **argv) {
    try {
        if (argc != 4 || std::string_view(argv[2]) != "-o")
            throw std::runtime_error("usage: axbin-as input.axasm -o output.axbin");
        std::ifstream input(argv[1], std::ios::binary);
        if (!input)
            throw std::runtime_error("cannot open assembly source");
        const std::string source{std::istreambuf_iterator<char>(input),
                                 std::istreambuf_iterator<char>()};
        std::map<std::string, axiom::bytecode::AssemblyLocal> locals;
        for (std::uint32_t slot = 0; slot < 16; ++slot)
            locals.emplace(std::to_string(slot), axiom::bytecode::AssemblyLocal{slot});
        const auto first = source.find_first_not_of(" \t\r\n");
        if (first == std::string::npos ||
            !std::string_view(source).substr(first).starts_with(".axasm")) {
            const auto checked = axiom::bytecode::assemble_block(source, locals, false);
            for (const auto &diagnostic : checked.diagnostics)
                std::cerr << argv[1] << ": warning: " << diagnostic << '\n';
        }
        axiom::bytecode::write_file(axiom::bytecode::assemble_program(source), argv[3]);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "assembly error: " << error.what() << '\n';
        return 1;
    }
}
