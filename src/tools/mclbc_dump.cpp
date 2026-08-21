#include "mclang/bytecode.hpp"
#include <iomanip>
#include <iostream>

int main(int argc, char** argv) {
    if (argc != 2) { std::cerr << "usage: mclbc-dump <file.mclbc>\n"; return 2; }
    try {
        const auto program = mclang::bytecode::read_file(argv[1]);
        std::cout << "MCLBC " << program.major << '.' << program.minor
                  << " functions=" << program.functions.size()
                  << " constants=" << program.constants.size()
                  << " dependencies=" << program.dependencies.size() << '\n';
        for(const auto& dependency:program.dependencies)std::cout<<"dependency "<<dependency<<'\n';
        for (std::size_t i=0; i<program.functions.size(); ++i) {
            const auto& fn=program.functions[i];
            std::cout << "\nfunction[" << i << "] " << fn.name << " " << fn.symbol << '\n';
            for (std::uint32_t pc=fn.code_offset; pc<fn.code_offset+fn.code_count; ++pc) {
                const auto& ins=program.code.at(pc);
                std::cout << std::setw(6) << pc << "  " << std::left << std::setw(18)
                          << mclang::bytecode::opcode_name(ins.opcode) << std::right
                          << ins.a << ' ' << ins.b << ' ' << ins.c << '\n';
            }
        }
        return 0;
    } catch (const std::exception& error) { std::cerr << "mclbc-dump: " << error.what() << '\n'; return 1; }
}
