#include "mclang/bytecode.hpp"
#include "legacy_lbc.hpp"

#include <bit>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <ostream>
#include <string>
#include <variant>

namespace {

std::string escaped(const std::string& value) {
    std::string result;
    for (const unsigned char ch : value) {
        switch (ch) {
            case '\\': result += "\\\\"; break;
            case '"': result += "\\\""; break;
            case '\n': result += "\\n"; break;
            case '\r': result += "\\r"; break;
            case '\t': result += "\\t"; break;
            default:
                if (ch >= 0x20) result += static_cast<char>(ch);
                else {
                    constexpr char digits[] = "0123456789ABCDEF";
                    result += "\\x";
                    result += digits[ch >> 4];
                    result += digits[ch & 0x0f];
                }
        }
    }
    return result;
}

void print_constant(std::ostream& output, const mclang::bytecode::Constant& constant) {
    if (std::holds_alternative<std::monostate>(constant)) output << "null";
    else if (const auto* value = std::get_if<bool>(&constant)) output << (*value ? "true" : "false");
    else if (const auto* value = std::get_if<std::int64_t>(&constant)) output << *value;
    else if (const auto* value = std::get_if<double>(&constant)) output << std::setprecision(17) << *value;
    else output << '"' << escaped(std::get<std::string>(constant)) << '"';
}

void disassemble(const mclang::bytecode::Program& program, std::ostream& output) {
    output << "mclbc version=" << program.major << '.' << program.minor
           << " flags=" << program.flags
           << " entry=" << program.entry_function << "\n\n";

    output << "[dependencies] count=" << program.dependencies.size() << '\n';
    for (std::size_t index = 0; index < program.dependencies.size(); ++index)
        output << index << " = \"" << escaped(program.dependencies[index]) << "\"\n";

    output << "\n[strings] count=" << program.strings.size() << '\n';
    for (std::size_t index = 0; index < program.strings.size(); ++index)
        output << index << " = \"" << escaped(program.strings[index]) << "\"\n";

    output << "\n[constants] count=" << program.constants.size() << '\n';
    for (std::size_t index = 0; index < program.constants.size(); ++index) {
        output << index << " = ";
        print_constant(output, program.constants[index]);
        output << '\n';
    }

    output << "\n[functions] count=" << program.functions.size() << '\n';
    for (std::size_t index = 0; index < program.functions.size(); ++index) {
        const auto& function = program.functions[index];
        output << "function " << index
               << " name=\"" << escaped(function.name) << '"'
               << " symbol=" << function.symbol
               << " return_type=" << function.return_type
               << " parameters=" << function.parameter_count
               << " variables=" << function.local_count
               << " max_stack=" << function.max_stack
               << " address=" << function.code_offset
               << " instructions=" << function.code_count
               << " flags=" << function.flags << '\n';
    }

    output << "\n[code] count=" << program.code.size() << '\n';
    for (std::size_t address = 0; address < program.code.size(); ++address) {
        const auto& instruction = program.code[address];
        output << std::setw(8) << std::setfill('0') << address << std::setfill(' ')
               << "  " << std::left << std::setw(18)
               << mclang::bytecode::opcode_name(instruction.opcode) << std::right
               << " format=" << static_cast<unsigned>(instruction.format)
               << " flags=" << static_cast<unsigned>(instruction.flags)
               << " a=" << instruction.a
               << " b=" << instruction.b
               << " c=" << instruction.c;
        if (instruction.opcode == mclang::bytecode::OpCode::call && instruction.a < program.functions.size())
            output << " ; function=\"" << escaped(program.functions[instruction.a].name) << "\" symbol=" << program.functions[instruction.a].symbol;
        else if (instruction.opcode == mclang::bytecode::OpCode::constant && instruction.a < program.constants.size()) {
            output << " ; constant=";
            print_constant(output, program.constants[instruction.a]);
        } else if (instruction.opcode == mclang::bytecode::OpCode::new_object && instruction.a < program.strings.size())
            output << " ; type=\"" << escaped(program.strings[instruction.a]) << '"';
        output << '\n';
    }
}

void usage(const char* program) {
    std::cerr << "usage: " << program << " <input.mclbc|input.lbc> [-o output.txt]\n";
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2 && argc != 4) {
        usage(argv[0]);
        return 2;
    }
    if (argc == 4 && std::string(argv[2]) != "-o") {
        usage(argv[0]);
        return 2;
    }
    try {
        const std::filesystem::path input=argv[1];
        const bool legacy=is_legacy_lbc(input);
        if (argc == 2) {
            if(legacy)disassemble_legacy_lbc(input,std::cout);else disassemble(mclang::bytecode::read_file(input), std::cout);
        } else {
            std::ofstream file(argv[3], std::ios::binary | std::ios::trunc);
            if (!file) throw std::runtime_error("cannot open output file: " + std::string(argv[3]));
            if(legacy)disassemble_legacy_lbc(input,file);else disassemble(mclang::bytecode::read_file(input), file);
            if (!file) throw std::runtime_error("cannot finish output file: " + std::string(argv[3]));
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "mclbc-disasm: " << error.what() << '\n';
        return 1;
    }
}
