#include "axiom/aot.hpp"

#include "axiom/language.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <unordered_set>

namespace axiom {
namespace {

constexpr std::string_view masm_marker = "; axiom-aot-syntax: masm";
constexpr std::string_view gas_marker = "# axiom-aot-syntax: gas";

std::string comment_text(std::string_view value) {
    std::ostringstream output;
    for (const unsigned char byte : value) {
        if (byte >= 0x20 && byte < 0x7f) {
            output << static_cast<char>(byte);
        } else {
            output << "\\x" << std::hex << std::setw(2) << std::setfill('0')
                   << static_cast<unsigned>(byte) << std::dec;
        }
    }
    return output.str();
}

std::string quote_argument(const std::filesystem::path& path) {
    const auto value = path.string();
    if (value.find('\0') != std::string::npos || value.find('"') != std::string::npos) {
        throw SourceError("tool path contains an unsupported character: " + value);
    }
#if defined(_WIN32)
    return '"' + value + '"';
#else
    std::string result = "'";
    for (const char item : value) {
        if (item == '\'') {
            result += "'\\''";
        } else {
            result += item;
        }
    }
    return result + "'";
#endif
}

std::string quote_tool_argument(std::string_view value, std::string_view name) {
    if (value.find('\0') != std::string_view::npos) {
        throw SourceError(std::string(name) + " argument contains a null byte");
    }
#if defined(_WIN32)
    if (value.find('"') != std::string_view::npos) {
        throw SourceError(std::string(name) + " argument contains a quote");
    }
    return '"' + std::string(value) + '"';
#else
    std::string result = "'";
    for (const char item : value) {
        if (item == '\'') {
            result += "'\\''";
        } else {
            result += item;
        }
    }
    return result + "'";
#endif
}

void require_tool(const std::filesystem::path& path, std::string_view name) {
    if (path.empty()) {
        throw SourceError(std::string(name) + " path is empty");
    }
    if ((path.is_absolute() || path.has_parent_path()) && !std::filesystem::is_regular_file(path)) {
        throw SourceError(std::string(name) + " does not exist: " + path.string());
    }
}

void run_tool(const std::filesystem::path& executable,
    const std::vector<std::string>& arguments,
    std::string_view name) {
    std::string command = quote_argument(executable);
    for (const auto& argument : arguments) {
        command += ' ';
        command += quote_tool_argument(argument, name);
    }
#if defined(_WIN32)
    command.insert(command.begin(), '"');
    command += '"';
#endif
    const auto result = std::system(command.c_str());
    if (result != 0) {
        throw SourceError(std::string(name) + " failed with exit code " + std::to_string(result));
    }
}

std::vector<std::string> read_exported_symbols(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw SourceError("AOT library mode requires symbol file: " + path.string());
    }
    std::vector<std::string> result;
    std::unordered_set<std::string> seen;
    for (std::string line; std::getline(input, line);) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const auto first = line.find('|');
        const auto second = first == std::string::npos ? first : line.find('|', first + 1);
        const auto third = second == std::string::npos ? second : line.find('|', second + 1);
        if (second == std::string::npos || third == std::string::npos) {
            continue;
        }
        auto symbol = line.substr(second + 1, third - second - 1);
        if (!symbol.empty() && seen.insert(symbol).second) {
            result.push_back(std::move(symbol));
        }
    }
    return result;
}

void emit_bytes(std::ostringstream& output,
    AssemblySyntax syntax,
    std::string_view label,
    const std::vector<std::uint8_t>& bytes) {
    output << label << ":\n";
    constexpr std::size_t bytes_per_line = 16;
    for (std::size_t offset = 0; offset < bytes.size(); offset += bytes_per_line) {
        output << (syntax == AssemblySyntax::masm ? "    DB " : "    .byte ");
        const auto end = std::min(bytes.size(), offset + bytes_per_line);
        for (std::size_t index = offset; index < end; ++index) {
            if (index != offset) {
                output << ", ";
            }
            output << (syntax == AssemblySyntax::masm ? "0" : "0x")
                   << std::hex << std::setw(2) << std::setfill('0')
                   << static_cast<unsigned>(bytes[index]);
            if (syntax == AssemblySyntax::masm) {
                output << 'h';
            }
            output << std::dec;
        }
        output << '\n';
    }
}

void emit_text(std::ostringstream& output,
    AssemblySyntax syntax,
    std::string_view label,
    std::string_view text) {
    std::vector<std::uint8_t> bytes(text.begin(), text.end());
    bytes.push_back(0);
    emit_bytes(output, syntax, label, bytes);
}

void emit_program_comments(std::ostringstream& output,
    const bytecode::Program& program,
    AssemblySyntax syntax) {
    const auto comment = syntax == AssemblySyntax::masm ? "; " : "# ";
    output << "\n" << comment << "Functions and lowered AXBIN instructions\n";
    for (std::size_t function_index = 0; function_index < program.functions.size(); ++function_index) {
        const auto& function = program.functions[function_index];
        output << comment << "function[" << function_index << "] "
               << comment_text(function.name) << ' ' << comment_text(function.symbol) << '\n';
        const auto end = static_cast<std::size_t>(function.code_offset) + function.code_count;
        for (std::size_t instruction_index = function.code_offset; instruction_index < end; ++instruction_index) {
            const auto& instruction = program.code[instruction_index];
            output << comment << "  " << instruction_index << ' '
                   << bytecode::opcode_name(instruction.opcode) << ' '
                   << instruction.a << ' ' << instruction.b << ' ' << instruction.c;
            const auto annotation = bytecode::instruction_annotation(program, instruction);
            if (!annotation.empty()) {
                output << " ; " << comment_text(annotation);
            }
            output << '\n';
        }
    }
}

void validate_output_paths(const std::filesystem::path& assembly_input,
    const std::filesystem::path& object_output,
    const std::filesystem::path& linked_output) {
    const auto assembly = std::filesystem::absolute(assembly_input).lexically_normal();
    const auto object = std::filesystem::absolute(object_output).lexically_normal();
    const auto linked = std::filesystem::absolute(linked_output).lexically_normal();
    if (assembly == object || assembly == linked || object == linked) {
        throw SourceError("AOT assembly, object, and linked output paths must be different");
    }
}

} // namespace

AssemblySyntax configured_assembly_syntax() noexcept {
#if defined(AXIOM_AOT_ASSEMBLY_MASM)
    return AssemblySyntax::masm;
#elif defined(AXIOM_AOT_ASSEMBLY_GAS)
    return AssemblySyntax::gas;
#else
#error "Axiom AOT assembly syntax macro is not configured"
#endif
}

std::string_view assembly_syntax_name(AssemblySyntax syntax) noexcept {
    return syntax == AssemblySyntax::masm ? "masm" : "gas";
}

std::string_view assembly_file_extension(AssemblySyntax syntax) noexcept {
    return syntax == AssemblySyntax::masm ? ".asm" : ".s";
}

std::string_view object_file_extension() noexcept {
#if defined(_WIN32)
    return ".obj";
#else
    return ".o";
#endif
}

AotArtifacts generate_aot(const bytecode::Program& program,
    bool library_mode,
    const std::vector<std::string>& exported_symbols) {
    const auto encoded = bytecode::encode(program);
    const auto syntax = configured_assembly_syntax();
    const auto marker = syntax == AssemblySyntax::masm ? masm_marker : gas_marker;
    const auto entry = library_mode ? "axiom_aot_library_entry" : "axiom_aot_entry";
    const auto runtime = library_mode ? "axiom_aot_load_library" : "axiom_aot_execute";

    std::ostringstream output;
    output << marker << '\n';
    output << (syntax == AssemblySyntax::masm ? "; " : "# ")
           << "generated from AXBIN 1.2; link the matching Axiom AOT runtime entry\n";
    if (syntax == AssemblySyntax::masm) {
        output << "OPTION CASEMAP:NONE\n"
               << "EXTERN " << runtime << ":PROC\n"
               << ".const\n"
               << "ALIGN 8\n";
    } else {
#if defined(__APPLE__)
        output << ".section __TEXT,__const\n"
               << ".p2align 3\n";
#else
        output << ".section .rodata\n"
               << ".balign 8\n";
#endif
    }

    emit_bytes(output, syntax, "axiom_program", encoded);
    if (syntax == AssemblySyntax::masm) {
        output << "axiom_program_size DQ " << encoded.size() << '\n';
        output << "axiom_export_count DQ " << exported_symbols.size() << '\n';
    } else {
        output << "axiom_program_size:\n    .quad " << encoded.size() << '\n';
        output << "axiom_export_count:\n    .quad " << exported_symbols.size() << '\n';
    }

    for (std::size_t index = 0; index < exported_symbols.size(); ++index) {
        output << (syntax == AssemblySyntax::masm ? "; " : "# ")
               << "export[" << index << "] " << comment_text(exported_symbols[index]) << '\n';
        emit_text(output, syntax, "axiom_export_" + std::to_string(index), exported_symbols[index]);
    }
    if (!exported_symbols.empty()) {
        output << "axiom_export_table:\n";
        for (std::size_t index = 0; index < exported_symbols.size(); ++index) {
            if (syntax == AssemblySyntax::masm) {
                output << "    DQ OFFSET axiom_export_" << index << '\n';
            } else {
                output << "    .quad axiom_export_" << index << '\n';
            }
        }
    }

    emit_program_comments(output, program, syntax);
    output << '\n';
    if (syntax == AssemblySyntax::masm) {
        output << ".code\n"
               << "PUBLIC " << entry << '\n'
               << entry << " PROC\n"
               << "    LEA rcx, axiom_program\n"
               << "    MOV edx, " << encoded.size() << '\n'
               << "    JMP " << runtime << '\n'
               << entry << " ENDP\n"
               << "END\n";
    } else {
#if defined(__APPLE__)
        const auto native_entry = "_" + std::string(entry);
        const auto native_runtime = "_" + std::string(runtime);
        output << ".section __TEXT,__text,regular,pure_instructions\n"
               << ".globl " << native_entry << '\n'
               << ".p2align 2\n"
               << native_entry << ":\n";
#if defined(__aarch64__) || defined(_M_ARM64)
        output << "    adrp x0, axiom_program@PAGE\n"
               << "    add x0, x0, axiom_program@PAGEOFF\n"
               << "    adrp x1, axiom_program_size@PAGE\n"
               << "    ldr x1, [x1, axiom_program_size@PAGEOFF]\n"
               << "    b " << native_runtime << '\n';
#else
        output << "    leaq axiom_program(%rip), %rdi\n"
               << "    movl $" << encoded.size() << ", %esi\n"
               << "    jmp " << native_runtime << '\n';
#endif
#else
        output << ".text\n"
               << ".globl " << entry << '\n'
               << ".type " << entry << ", @function\n"
               << entry << ":\n";
#if defined(__aarch64__) || defined(_M_ARM64)
        output << "    adrp x0, axiom_program\n"
               << "    add x0, x0, :lo12:axiom_program\n"
               << "    adrp x1, axiom_program_size\n"
               << "    ldr x1, [x1, :lo12:axiom_program_size]\n"
               << "    b " << runtime << '\n';
#else
        output << "    leaq axiom_program(%rip), %rdi\n"
               << "    movl $" << encoded.size() << ", %esi\n"
               << "    jmp " << runtime << '\n';
#endif
        output << ".size " << entry << ", .-" << entry << '\n'
               << ".section .note.GNU-stack,\"\",@progbits\n";
#endif
    }

    return {syntax, output.str(), exported_symbols};
}

void generate_aot_file(const std::filesystem::path& input,
    const std::filesystem::path& assembly_output,
    bool library_mode) {
    if (input.extension() != ".axbin") {
        throw SourceError("Axiom-AOT input must use the .axbin extension");
    }
    const auto expected_extension = assembly_file_extension(configured_assembly_syntax());
    if (assembly_output.extension() != expected_extension) {
        throw SourceError("Axiom-AOT assembly output must use " + std::string(expected_extension));
    }

    auto symbol_path = input;
    symbol_path.replace_extension(".symbol");
    if (!library_mode && std::filesystem::is_regular_file(symbol_path)) {
        throw SourceError("symbol file found beside AXBIN; generate this library with --library or -LIB: " +
            symbol_path.string());
    }
    auto exported_symbols = library_mode ? read_exported_symbols(symbol_path) : std::vector<std::string>{};
    auto artifacts = generate_aot(bytecode::read_file(input), library_mode, exported_symbols);

    if (!assembly_output.parent_path().empty()) {
        std::filesystem::create_directories(assembly_output.parent_path());
    }
    std::ofstream output(assembly_output, std::ios::binary | std::ios::trunc);
    if (!output) {
        throw SourceError("cannot write AOT assembly: " + assembly_output.string());
    }
    output << artifacts.assembly;
    if (!output) {
        throw SourceError("cannot finish AOT assembly: " + assembly_output.string());
    }
}

void run_aot_toolchain(const std::filesystem::path& assembly_input,
    const std::filesystem::path& object_output,
    const std::filesystem::path& linked_output,
    const AotToolchain& toolchain,
    bool library_mode) {
    require_tool(toolchain.assembler, "AOT assembler");
    require_tool(toolchain.linker, "AOT linker");
    if (!std::filesystem::is_regular_file(assembly_input)) {
        throw SourceError("AOT assembly input does not exist: " + assembly_input.string());
    }
    if (object_output.extension() != object_file_extension()) {
        throw SourceError("AOT object output must use " + std::string(object_file_extension()));
    }
    validate_output_paths(assembly_input, object_output, linked_output);
    if (!object_output.parent_path().empty()) {
        std::filesystem::create_directories(object_output.parent_path());
    }
    if (!linked_output.parent_path().empty()) {
        std::filesystem::create_directories(linked_output.parent_path());
    }

    if (toolchain.flavor == AotToolchainFlavor::system) {
#if defined(_WIN32)
        if (configured_assembly_syntax() == AssemblySyntax::masm) {
            run_tool(toolchain.assembler,
                {"/nologo", "/c", "/Fo" + object_output.string(), assembly_input.string()},
                "MASM assembler");
        } else {
            run_tool(toolchain.assembler,
                {assembly_input.string(), "-o", object_output.string()},
                "system assembler");
        }
#else
        run_tool(toolchain.assembler,
            {assembly_input.string(), "-o", object_output.string()},
            "system assembler");
#endif
    } else {
        run_tool(toolchain.assembler,
            {assembly_input.string(), "-o", object_output.string(), "--syntax",
                std::string(assembly_syntax_name(configured_assembly_syntax()))},
            "AOT assembler");
    }
    if (!std::filesystem::is_regular_file(object_output)) {
        throw SourceError("AOT assembler did not create object file: " + object_output.string());
    }

    if (toolchain.flavor == AotToolchainFlavor::system) {
#if defined(_WIN32)
        if (configured_assembly_syntax() == AssemblySyntax::masm) {
            std::vector<std::string> arguments{"/NOLOGO"};
            if (library_mode) {
                arguments.emplace_back("/DLL");
                arguments.emplace_back("/EXPORT:axiom_aot_library_entry");
            } else {
                arguments.emplace_back("/SUBSYSTEM:CONSOLE");
                arguments.emplace_back("/ENTRY:axiom_aot_entry");
            }
            arguments.push_back("/OUT:" + linked_output.string());
            arguments.push_back(object_output.string());
            run_tool(toolchain.linker, arguments, "MSVC linker");
        } else {
            run_tool(toolchain.linker,
                {"-r", object_output.string(), "-o", linked_output.string()},
                "system linker");
        }
#else
        run_tool(toolchain.linker,
            {"-r", object_output.string(), "-o", linked_output.string()},
            "system linker");
#endif
    } else {
        run_tool(toolchain.linker,
            {object_output.string(), "-o", linked_output.string(), "--kind",
                library_mode ? "library" : "executable"},
            "AOT linker");
    }
    if (!std::filesystem::is_regular_file(linked_output)) {
        throw SourceError("AOT linker did not create output: " + linked_output.string());
    }
}

void build_aot(const std::filesystem::path& input,
    const std::filesystem::path& assembly_output,
    const std::filesystem::path& object_output,
    const std::filesystem::path& linked_output,
    const AotToolchain& toolchain,
    bool library_mode) {
    generate_aot_file(input, assembly_output, library_mode);
    run_aot_toolchain(assembly_output, object_output, linked_output, toolchain, library_mode);
}

} // namespace axiom
