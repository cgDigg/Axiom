#include "axiom/aot.hpp"

#include "axiom/language.hpp"
#include "aot_native.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <unordered_set>

namespace axiom {
namespace {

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
#if defined(_WIN32)
        if (static_cast<std::uint32_t>(result) == 0xc000007bu) {
            throw SourceError(std::string(name) +
                " could not start (Windows status 0xC000007B); use the x64 tool and keep "
                "its required DLLs, including mspdbcore.dll, beside a copied MSVC linker");
        }
#endif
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
    return lower_native_aot(program, library_mode, exported_symbols);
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
                {"--64", assembly_input.string(), "-o", object_output.string()},
                "system assembler");
        }
#else
#if defined(__APPLE__)
        run_tool(toolchain.assembler,
            {"-arch", "x86_64", assembly_input.string(), "-o", object_output.string()},
            "system assembler");
#else
        run_tool(toolchain.assembler,
            {"--64", assembly_input.string(), "-o", object_output.string()},
            "system assembler");
#endif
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
            std::vector<std::string> arguments{"/NOLOGO", "/NODEFAULTLIB"};
            if (library_mode) {
                arguments.emplace_back("/DLL");
                arguments.emplace_back("/NOENTRY");
                arguments.emplace_back("/EXPORT:axiom_aot_library_entry");
                std::ifstream assembly(assembly_input);
                constexpr std::string_view prefix = "; axiom-export: ";
                for (std::string line; std::getline(assembly, line);) {
                    if (line.starts_with(prefix)) {
                        if (!line.empty() && line.back() == '\r') {
                            line.pop_back();
                        }
                        arguments.push_back("/EXPORT:" + line.substr(prefix.size()));
                    }
                }
            } else {
                arguments.emplace_back("/SUBSYSTEM:CONSOLE");
                arguments.emplace_back("/ENTRY:axiom_aot_entry");
            }
            arguments.push_back("/OUT:" + linked_output.string());
            arguments.push_back(object_output.string());
            if (!library_mode) {
                const auto import_library = toolchain.linker.parent_path() / "kernel32.lib";
                arguments.push_back(std::filesystem::is_regular_file(import_library) ?
                    import_library.string() : "kernel32.lib");
            }
            run_tool(toolchain.linker, arguments, "MSVC linker");
        } else {
            std::vector<std::string> arguments{object_output.string(), "-o", linked_output.string()};
            if (library_mode) {
                arguments.insert(arguments.end(), {"--dll", "--export-all-symbols"});
            } else {
                arguments.insert(arguments.end(), {"--entry", "axiom_aot_entry", "--subsystem", "console",
                    "-L" + toolchain.linker.parent_path().string(), "-lkernel32"});
            }
            run_tool(toolchain.linker, arguments, "system linker");
        }
#else
        std::vector<std::string> arguments{object_output.string(), "-o", linked_output.string()};
#if defined(__APPLE__)
        arguments.insert(arguments.end(), {"-arch", "x86_64", "-platform_version", "macos", "10.13", "10.13"});
        if (library_mode) {
            arguments.emplace_back("-dylib");
        } else {
            arguments.insert(arguments.end(), {"-e", "axiom_aot_entry"});
        }
#else
        if (library_mode) {
            arguments.emplace_back("-shared");
        } else {
            arguments.insert(arguments.end(), {"-e", "axiom_aot_entry"});
        }
#endif
        run_tool(toolchain.linker, arguments, "system linker");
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
