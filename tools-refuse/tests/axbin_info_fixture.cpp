#include "axiom/bytecode.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>

int main(int argc, char **argv) {
    if (argc != 2)
        return 2;
    try {
        axiom::bytecode::Program program;
        program.strings = {"add",
                           "_Faddiii",
                           "get",
                           "_CBox_____Fgeti",
                           "work",
                           "_CUtil_____Fworkii",
                           "math.axbin",
                           "crash",
                           "_N_Csample_____Fcrashv"};
        program.dependencies = {"math.axbin", "sample.dll"};
        program.functions = {
            {"add", "_Faddiii", 0, 2, 2, 2, 0, 2, 0},
            {"get", "_CBox_____Fgeti", 0, 1, 1, 1, 2, 1, 1},
            {"work", "_CUtil_____Fworkii", 0, 2, 2, 0, 3, 0, 0x40000000u},
            {"crash", "_N_Csample_____Fcrashv", 5, 0, 0, 0, 3, 0, 0x20000001u},
            {"guard", "_Fguardv", 7, 0, 0, 1, 3, 4, 0},
            {"branch", "_Fbranchv", 7, 0, 1, 1, 7, 6, 0},
        };
        program.code = {
            {axiom::bytecode::OpCode::LLCL, 0, 0, 0, 0, 0},
            {axiom::bytecode::OpCode::RET, 0, 0, 1, 0, 0},
            {axiom::bytecode::OpCode::free_local, 0, 0, 0, 0, 0},
            {axiom::bytecode::OpCode::try_begin, 0, 0, 5, 0, 0},
            {axiom::bytecode::OpCode::constant, 0, 0, 0, 0, 0},
            {axiom::bytecode::OpCode::throw_value, 0, 0, 0, 0, 0},
            {axiom::bytecode::OpCode::RET, 0, 0, 1, 0, 0},
        };
        program.code.insert(program.code.end(), {
            {axiom::bytecode::OpCode::constant, 0, 0, 1},
            {axiom::bytecode::OpCode::SLCL, 0, 0, 0},
            {axiom::bytecode::OpCode::LIFJUMP, 0, 0, 0, 10, 10},
            {axiom::bytecode::OpCode::constant, 0, 0, 1},
            {axiom::bytecode::OpCode::BR, 0, 0, 12, 12},
            {axiom::bytecode::OpCode::RET, 0, 0, 0},
        });
        const std::filesystem::path output = argv[1];
        program.constants.emplace_back(std::string("failed"));
        program.constants.emplace_back(true);
        axiom::bytecode::write_file(program, output);
        auto symbols = output;
        symbols.replace_extension(".symbol");
        std::ofstream symbol_file(symbols, std::ios::binary | std::ios::trunc);
        symbol_file << "Base|空间|_CBase|Base|\n"
                       "Base.number|override_member|_CBase_____Vnumber|int|override,0\n"
                       "Base.answer|override_method|_CBase_____Fansweri|int|\n"
                       "Child|空间|_CChild|Child|Base\n";
        if (!symbol_file)
            return 1;
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
