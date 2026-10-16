#include "axiom/bytecode.hpp"
#include "legacy_lbc.hpp"

#include <bit>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <ostream>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

namespace {

std::string escaped(const std::string &value) {
    std::string result;
    for (const unsigned char ch : value) {
        switch (ch) {
        case '\\':
            result += "\\\\";
            break;
        case '"':
            result += "\\\"";
            break;
        case '\n':
            result += "\\n";
            break;
        case '\r':
            result += "\\r";
            break;
        case '\t':
            result += "\\t";
            break;
        default:
            if (ch >= 0x20)
                result += static_cast<char>(ch);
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

void print_constant(std::ostream &output, const axiom::bytecode::Constant &constant) {
    if (std::holds_alternative<std::monostate>(constant))
        output << "null";
    else if (const auto *boolean = std::get_if<bool>(&constant))
        output << (*boolean ? "true" : "false");
    else if (const auto *integer = std::get_if<std::int64_t>(&constant))
        output << *integer;
    else if (const auto *floating = std::get_if<double>(&constant))
        output << std::setprecision(17) << *floating;
    else
        output << '"' << escaped(std::get<std::string>(constant)) << '"';
}

struct SymbolRecord {
    std::string name, kind, symbol, type, metadata;
};

std::vector<std::string> split(const std::string &text, char delimiter) {
    std::vector<std::string> fields;
    std::size_t begin = 0;
    while (true) {
        const auto end = text.find(delimiter, begin);
        fields.push_back(text.substr(begin, end == std::string::npos ? end : end - begin));
        if (end == std::string::npos)
            return fields;
        begin = end + 1;
    }
}

std::vector<SymbolRecord> read_symbols(const std::filesystem::path &path) {
    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw std::runtime_error("cannot open symbol file: " + path.string());
    std::vector<SymbolRecord> records;
    std::string line;
    std::size_t line_number = 0;
    while (std::getline(input, line)) {
        ++line_number;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty())
            continue;
        auto fields = split(line, '|');
        if (fields.size() != 5)
            throw std::runtime_error("invalid symbol record at " + path.string() + ':' +
                                     std::to_string(line_number));
        records.push_back({std::move(fields[0]), std::move(fields[1]), std::move(fields[2]),
                           std::move(fields[3]), std::move(fields[4])});
    }
    return records;
}

void print_symbols(const std::vector<SymbolRecord> &records, std::ostream &output) {
    output << "[symbols] count=" << records.size() << '\n';
    for (const auto &record : records) {
        output << "symbol name=\"" << escaped(record.name) << "\" kind=\"" << escaped(record.kind)
               << "\" mangled=" << record.symbol << " type=\"" << escaped(record.type) << '"';
        if (record.kind == "空间")
            output << " base="
                   << (record.metadata.empty() ? "<none>" : ('"' + escaped(record.metadata) + '"'));
        else
            output << " metadata=\"" << escaped(record.metadata) << '"';
        output << '\n';
    }
    output << '\n';
}

void disassemble(const axiom::bytecode::Program &program, std::ostream &output) {
    constexpr std::uint32_t native_flag = 0x80000000u;
    constexpr std::uint32_t external_flag = 0x40000000u;
    constexpr std::uint32_t c_external_flag = 0x20000000u;
    constexpr std::uint32_t dependency_mask = 0x1fffffffu;
    output << "axbin version=" << program.major << '.' << program.minor
           << " flags=" << program.flags << " entry=" << program.entry_function << "\n\n";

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
    auto print_instruction = [&](std::size_t address) {
        const auto &instruction = program.code[address];
        output << "  " << std::setw(8) << std::setfill('0') << address << std::setfill(' ') << "  "
               << std::left << std::setw(18) << axiom::bytecode::opcode_name(instruction.opcode)
               << std::right << " format=" << static_cast<unsigned>(instruction.format)
               << " flags=" << static_cast<unsigned>(instruction.flags) << " a=" << instruction.a
               << " b=" << instruction.b << " c=" << instruction.c;
        if (instruction.opcode == axiom::bytecode::OpCode::call &&
            instruction.a < program.functions.size())
            output << " ; function=\"" << escaped(program.functions[instruction.a].name)
                   << "\" symbol=" << program.functions[instruction.a].symbol;
        else if (instruction.opcode == axiom::bytecode::OpCode::constant &&
                 instruction.a < program.constants.size()) {
            output << " ; constant=";
            print_constant(output, program.constants[instruction.a]);
        } else if (instruction.opcode == axiom::bytecode::OpCode::new_object &&
                   instruction.a < program.strings.size())
            output << " ; type=\"" << escaped(program.strings[instruction.a]) << '"';
        else if (instruction.opcode == axiom::bytecode::OpCode::try_begin)
            output << " ; catch_address=" << instruction.a;
        else if (instruction.opcode == axiom::bytecode::OpCode::try_end)
            output << " ; end protected region";
        else if (instruction.opcode == axiom::bytecode::OpCode::throw_value)
            output << " ; throw string from stack";
        else if (instruction.opcode == axiom::bytecode::OpCode::free_local)
            output << " ; local_slot=" << instruction.a << " lifetime=end";
        else if (instruction.opcode == axiom::bytecode::OpCode::jump)
            output << " ; target=" << instruction.a;
        else if (instruction.opcode == axiom::bytecode::OpCode::BR)
            output << " ; true_target=" << instruction.a << " false_target=" << instruction.b;
        else if (instruction.opcode == axiom::bytecode::OpCode::LIFJUMP)
            output << " ; condition_slot=" << instruction.a << " true_target=" << instruction.b
                   << " false_target=" << instruction.c;
        output << '\n';
    };
    for (std::size_t index = 0; index < program.functions.size(); ++index) {
        const auto &function = program.functions[index];
        output << "function " << index << " name=\"" << escaped(function.name) << '"'
               << " symbol=" << function.symbol << " return_type=" << function.return_type
               << " parameters=" << function.parameter_count
               << " variables=" << function.local_count << " max_stack=" << function.max_stack
               << " address=" << function.code_offset << " instructions=" << function.code_count
               << " flags=" << function.flags;
        if ((function.flags & native_flag) != 0)
            output << " kind=native native_id=" << (function.flags & ~native_flag);
        else if ((function.flags & external_flag) != 0)
            output << " kind=axiom-library dependency=" << (function.flags & dependency_mask);
        else if ((function.flags & c_external_flag) != 0)
            output << " kind=c-extension dependency=" << (function.flags & dependency_mask);
        else
            output << " kind=local";
        output << ":\n";
        const auto end = static_cast<std::size_t>(function.code_offset) + function.code_count;
        for (std::size_t address = function.code_offset; address < end; ++address)
            print_instruction(address);
        if (function.code_count == 0)
            output << "  <no bytecode>\n";
        output << '\n';
    }
}

void usage(const char *program) {
    std::cerr << "usage: " << program << " <input.axbin> [-s symbols.symbol] [-o output.txt]\n";
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        usage(argv[0]);
        return 2;
    }
    std::filesystem::path output_path, symbol_path;
    for (int index = 2; index < argc; ++index) {
        const std::string option = argv[index];
        if ((option == "-o" || option == "-s" || option == "--symbols") && index + 1 < argc) {
            auto &destination = option == "-o" ? output_path : symbol_path;
            destination = argv[++index];
        } else {
            usage(argv[0]);
            return 2;
        }
    }
    try {
        const std::filesystem::path input = argv[1];
        if (!std::filesystem::is_regular_file(input))
            throw std::runtime_error("input file does not exist: " + input.string());
        if (input.extension() == ".ax") {
            auto expected = input;
            expected.replace_extension(".axbin");
            throw std::runtime_error(
                "input is Axiom source, not AXBIN bytecode; compile it first with: axiomc.exe \"" +
                input.string() + "\" -o \"" + expected.string() + "\"");
        }
        const bool legacy = is_legacy_lbc(input);
        if (symbol_path.empty()) {
            symbol_path = input;
            symbol_path.replace_extension(".symbol");
        }
        const bool have_symbols = std::filesystem::is_regular_file(symbol_path);
        std::ofstream file;
        std::ostream *output = &std::cout;
        if (!output_path.empty()) {
            file.open(output_path, std::ios::binary | std::ios::trunc);
            if (!file)
                throw std::runtime_error("cannot open output file: " + output_path.string());
            output = &file;
        }
        if (have_symbols)
            print_symbols(read_symbols(symbol_path), *output);
        if (legacy)
            disassemble_legacy_lbc(input, *output);
        else
            disassemble(axiom::bytecode::read_file(input), *output);
        if (!*output)
            throw std::runtime_error("cannot finish disassembly output");
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "axbin-disasm: " << error.what() << '\n';
        return 1;
    }
}
