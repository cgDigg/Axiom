#include "mclang/bytecode.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try {
        mclang::bytecode::Program program;
        program.strings = {"add", "_Faddiii", "get", "_CBox@_Fgeti", "work", "_CUtil@_Fworkii", "math.lbc"};
        program.dependencies = {"math.lbc"};
        program.functions = {
            {"add", "_Faddiii", 0, 2, 2, 2, 0, 2, 0},
            {"get", "_CBox@_Fgeti", 0, 1, 1, 1, 2, 1, 1},
            {"work", "_CUtil@_Fworkii", 0, 2, 2, 0, 3, 0, 0x40000000u},
        };
        program.code = {
            {mclang::bytecode::OpCode::load_local, 0, 0, 0, 0, 0},
            {mclang::bytecode::OpCode::return_value, 0, 0, 0, 0, 0},
            {mclang::bytecode::OpCode::return_value, 0, 0, 0, 0, 0},
        };
        const std::filesystem::path output = argv[1];
        mclang::bytecode::write_file(program, output);
        auto symbols = output;
        symbols.replace_extension(".symbol");
        std::ofstream symbol_file(symbols, std::ios::binary | std::ios::trunc);
        symbol_file << "Base|空间|_CBase|Base|\n"
                       "Base.number|override_member|_CBase@_Vnumber|int|override,0\n"
                       "Base.answer|override_method|_CBase@_Fansweri|int|\n"
                       "Child|空间|_CChild|Child|Base\n";
        if (!symbol_file) return 1;
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
