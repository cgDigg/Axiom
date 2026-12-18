/*
 * Module: Coordinates native assembly emission, assembler invocation, linker
 * invocation and output artifact selection.
 */

#include "axiom/aot.hpp"
#include "axiom/symbol_fields.hpp"

#include "axiom/language.hpp"
#include "aot_native.hpp"
#include "aot_link.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <unordered_set>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace axiom {
namespace {

std::string quote_argument(const std::filesystem::path &path) {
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

void require_tool(const std::filesystem::path &path, std::string_view name) {
    if (path.empty()) {
        throw SourceError(std::string(name) + " path is empty");
    }
    if ((path.is_absolute() || path.has_parent_path()) && !std::filesystem::is_regular_file(path)) {
        throw SourceError(std::string(name) + " does not exist: " + path.string());
    }
}

/*
 * Captures external tool output so silent mode can suppress successful output
 * while retaining failure diagnostics.
 */
class ToolOutput {
  public:
    explicit ToolOutput(bool silent) {
        if (!silent)
            return;
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned attempt = 0; attempt < 100; ++attempt) {
            auto candidate =
                std::filesystem::temp_directory_path() /
                ("axiom-tool-output-" + std::to_string(stamp) + "-" + std::to_string(attempt));
            if (std::filesystem::create_directory(candidate)) {
                directory_ = std::move(candidate);
                return;
            }
        }
        throw SourceError("cannot create temporary AOT tool output directory");
    }

    ~ToolOutput() {
        if (!directory_.empty()) {
            std::error_code error;
            std::filesystem::remove_all(directory_, error);
        }
    }

    std::filesystem::path path() const {
        return directory_.empty() ? std::filesystem::path{} : directory_ / "stdout.txt";
    }

    void report_failure() const {
        if (!directory_.empty()) {
            std::ifstream output(path(), std::ios::binary);
            if (output.peek() != std::char_traits<char>::eof())
                std::cerr << output.rdbuf();
        }
    }

  private:
    std::filesystem::path directory_;
};

void run_tool(const std::filesystem::path &executable, const std::vector<std::string> &arguments,
              std::string_view name, bool show_command, bool silent) {
    std::string command = quote_argument(executable);
    for (const auto &argument : arguments) {
        command += ' ';
        command += quote_tool_argument(argument, name);
    }
    if (show_command)
        std::cout << "AOT command: " << command << std::endl;
    ToolOutput output(silent);
    if (silent)
        command += " > " + quote_argument(output.path());
#if defined(_WIN32)
    command.insert(command.begin(), '"');
    command += '"';
#endif
    const auto result = std::system(command.c_str());
    if (result != 0) {
        output.report_failure();
#if defined(_WIN32)
        if (static_cast<std::uint32_t>(result) == 0xc000007bu) {
            throw SourceError(
                std::string(name) +
                " could not start (Windows status 0xC000007B); use the x64 tool and keep "
                "its required DLLs, including mspdbcore.dll, beside a copied MSVC linker");
        }
#endif
        throw SourceError(std::string(name) + " failed with exit code " + std::to_string(result));
    }
}

std::vector<std::string> read_exported_symbols(const std::filesystem::path &path) {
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
        auto symbol = detail::decode_symbol_field(line.substr(second + 1, third - second - 1));
        if (!symbol.empty() && seen.insert(symbol).second) {
            result.push_back(std::move(symbol));
        }
    }
    return result;
}

void validate_output_paths(const std::filesystem::path &assembly_input,
                           const std::filesystem::path &object_output,
                           const std::filesystem::path &linked_output) {
    const auto assembly = std::filesystem::absolute(assembly_input).lexically_normal();
    const auto object = std::filesystem::absolute(object_output).lexically_normal();
    const auto linked = linked_output.empty()
                            ? std::filesystem::path{}
                            : std::filesystem::absolute(linked_output).lexically_normal();
    if (assembly == object || (!linked.empty() && (assembly == linked || object == linked))) {
        throw SourceError("AOT assembly, object, and linked output paths must be different");
    }
}

struct NativeRuntime {
    std::filesystem::path library;
    std::filesystem::path link;
};

/*
 * Resolve the native runtime next to the toolchain or configured build
 * artifacts before linking.
 */
NativeRuntime find_native_runtime(const std::filesystem::path &assembly) {
    std::vector<std::filesystem::path> directories{
        std::filesystem::absolute(assembly).parent_path()};
#ifdef _WIN32
    std::vector<wchar_t> buffer(32768);
    const auto size = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (size != 0 && size < buffer.size()) {
        directories.push_back(
            std::filesystem::path(std::wstring(buffer.data(), size)).parent_path());
    }
#elif defined(__APPLE__)
    std::vector<char> buffer(4096);
    auto size = static_cast<std::uint32_t>(buffer.size());
    if (_NSGetExecutablePath(buffer.data(), &size) == 0) {
        directories.push_back(std::filesystem::absolute(buffer.data()).parent_path());
    }
#else
    std::error_code error;
    const auto executable = std::filesystem::read_symlink("/proc/self/exe", error);
    if (!error) {
        directories.push_back(executable.parent_path());
    }
#endif
    const std::filesystem::path built_library{AXIOM_NATIVE_STDLIB_PATH};
    const std::filesystem::path built_link{AXIOM_NATIVE_STDLIB_LINK};
    directories.push_back(built_library.parent_path());
    for (const auto &directory : directories) {
        auto library = directory / built_library.filename();
        auto link = directory / built_link.filename();
        if (std::filesystem::is_regular_file(library) && std::filesystem::is_regular_file(link)) {
            return {std::move(library), std::move(link)};
        }
    }
    throw SourceError("native standard library is missing: deploy " +
                      built_library.filename().string() + " and " + built_link.filename().string() +
                      " beside axiom-aot");
}

bool needs_native_runtime(const std::filesystem::path &assembly) {
    std::ifstream input(assembly);
    for (std::string line; std::getline(input, line);) {
        if (line.find("axiom-native-runtime: required") != std::string::npos) {
            return true;
        }
    }
    return false;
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

AotArtifacts generate_aot(const bytecode::Program &program, bool library_mode,
                          const std::vector<std::string> &exported_symbols,
                          bool unchecked_integer) {
    return lower_native_aot(program, library_mode, exported_symbols, unchecked_integer);
}

void generate_aot_file(const std::filesystem::path &input,
                       const std::filesystem::path &assembly_output, bool library_mode,
                       bool unchecked_integer) {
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
        throw SourceError(
            "symbol file found beside AXBIN; generate this library with --library or -LIB: " +
            symbol_path.string());
    }
    auto exported_symbols =
        library_mode ? read_exported_symbols(symbol_path) : std::vector<std::string>{};
    auto program = link_aot_dependencies(bytecode::read_file(input),
                                         std::filesystem::absolute(input).parent_path());
    auto artifacts = generate_aot(program, library_mode, exported_symbols, unchecked_integer);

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

void generate_aot_cpp_file(const std::filesystem::path &input,
                           const std::filesystem::path &cpp_output, bool library_mode,
                           bool unchecked_integer) {
    if (input.extension() != ".axbin" || cpp_output.extension() != ".cpp")
        throw SourceError("C++ AOT requires .axbin input and .cpp output");
    const auto source = std::filesystem::absolute(input).lexically_normal();
    auto companion = cpp_output;
    companion.replace_extension(".asm");
    for (const auto &path : {cpp_output, companion}) {
        if (std::filesystem::absolute(path).lexically_normal() == source ||
            (std::filesystem::exists(path) && std::filesystem::equivalent(path, input)))
            throw SourceError("AOT output must not overwrite input bytecode");
    }
    auto symbols = input;
    symbols.replace_extension(".symbol");
    if (!library_mode && std::filesystem::is_regular_file(symbols))
        throw SourceError("symbol file found beside AXBIN; use --library or -LIB");
    const auto exports = library_mode ? read_exported_symbols(symbols) : std::vector<std::string>{};
    auto program = link_aot_dependencies(bytecode::read_file(input), source.parent_path());
    const auto artifacts = generate_aot_cpp(program, library_mode, exports, unchecked_integer);
    const auto write = [](const std::filesystem::path &path, const std::string &text) {
        if (!path.parent_path().empty())
            std::filesystem::create_directories(path.parent_path());
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        if (!stream || !(stream << text))
            throw SourceError("cannot write C++ AOT artifact: " + path.string());
    };
    if (!artifacts.masm.empty())
        write(companion, artifacts.masm);
    write(cpp_output, artifacts.cpp);
}

void assemble_aot_file(const std::filesystem::path &assembly_input,
                       const std::filesystem::path &object_output, const AotToolchain &toolchain) {
    require_tool(toolchain.assembler, "AOT assembler");
    if (!std::filesystem::is_regular_file(assembly_input)) {
        throw SourceError("AOT assembly input does not exist: " + assembly_input.string());
    }
    if (object_output.extension() != object_file_extension()) {
        throw SourceError("AOT object output must use " + std::string(object_file_extension()));
    }
    validate_output_paths(assembly_input, object_output, {});
    if (!object_output.parent_path().empty()) {
        std::filesystem::create_directories(object_output.parent_path());
    }
    if (toolchain.flavor == AotToolchainFlavor::system) {
#if defined(_WIN32)
        if (configured_assembly_syntax() == AssemblySyntax::masm) {
            run_tool(toolchain.assembler,
                     {"/nologo", "/c", "/Fo" + object_output.string(), assembly_input.string()},
                     "MASM assembler", toolchain.show_commands, toolchain.silent);
        } else {
            run_tool(toolchain.assembler,
                     {"--64", assembly_input.string(), "-o", object_output.string()},
                     "system assembler", toolchain.show_commands, toolchain.silent);
        }
#else
#if defined(__APPLE__)
        run_tool(toolchain.assembler,
                 {"-arch", "x86_64", assembly_input.string(), "-o", object_output.string()},
                 "system assembler", toolchain.show_commands, toolchain.silent);
#else
        run_tool(toolchain.assembler,
                 {"--64", assembly_input.string(), "-o", object_output.string()},
                 "system assembler", toolchain.show_commands, toolchain.silent);
#endif
#endif
    } else {
        run_tool(toolchain.assembler,
                 {assembly_input.string(), "-o", object_output.string(), "--syntax",
                  std::string(assembly_syntax_name(configured_assembly_syntax()))},
                 "AOT assembler", toolchain.show_commands, toolchain.silent);
    }
    if (!std::filesystem::is_regular_file(object_output)) {
        throw SourceError("AOT assembler did not create object file: " + object_output.string());
    }
}

void run_aot_toolchain(const std::filesystem::path &assembly_input,
                       const std::filesystem::path &object_output,
                       const std::filesystem::path &linked_output, const AotToolchain &toolchain,
                       bool library_mode) {
    require_tool(toolchain.linker, "AOT linker");
    validate_output_paths(assembly_input, object_output, linked_output);
    if (!linked_output.parent_path().empty())
        std::filesystem::create_directories(linked_output.parent_path());
    const auto native =
        toolchain.flavor == AotToolchainFlavor::system && needs_native_runtime(assembly_input)
            ? find_native_runtime(assembly_input)
            : NativeRuntime{};
    assemble_aot_file(assembly_input, object_output, toolchain);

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
            if (!native.link.empty()) {
                arguments.push_back(native.link.string());
            }
            if (!library_mode) {
                const auto import_library = toolchain.linker.parent_path() / "kernel32.lib";
                arguments.push_back(std::filesystem::is_regular_file(import_library)
                                        ? import_library.string()
                                        : "kernel32.lib");
            }
            run_tool(toolchain.linker, arguments, "MSVC linker", toolchain.show_commands,
                     toolchain.silent);
        } else {
            std::vector<std::string> arguments{object_output.string(), "-o",
                                               linked_output.string()};
            if (!native.link.empty()) {
                arguments.push_back(native.link.string());
            }
            if (library_mode) {
                arguments.insert(arguments.end(), {"--dll", "--export-all-symbols"});
            } else {
                arguments.insert(arguments.end(),
                                 {"--entry", "axiom_aot_entry", "--subsystem", "console",
                                  "-L" + toolchain.linker.parent_path().string(), "-lkernel32"});
            }
            run_tool(toolchain.linker, arguments, "system linker", toolchain.show_commands,
                     toolchain.silent);
        }
#else
        std::vector<std::string> arguments{object_output.string(), "-o", linked_output.string()};
        if (!native.link.empty()) {
            arguments.push_back(native.link.string());
#if defined(__APPLE__)
            arguments.insert(arguments.end(), {"-rpath", "@loader_path"});
#else
            arguments.insert(arguments.end(), {"-rpath", "$ORIGIN"});
            if (!library_mode) {
                const std::filesystem::path loaders[]{"/lib64/ld-linux-x86-64.so.2",
                                                      "/lib/x86_64-linux-gnu/ld-linux-x86-64.so.2",
                                                      "/lib/ld-musl-x86_64.so.1"};
                const auto loader =
                    std::find_if(std::begin(loaders), std::end(loaders), [](const auto &path) {
                        return std::filesystem::is_regular_file(path);
                    });
                if (loader == std::end(loaders)) {
                    throw SourceError(
                        "cannot find the x86-64 system ELF interpreter for native libraries");
                }
                arguments.insert(arguments.end(), {"-dynamic-linker", loader->string()});
            }
#endif
        }
#if defined(__APPLE__)
        arguments.insert(arguments.end(),
                         {"-arch", "x86_64", "-platform_version", "macos", "10.13", "10.13"});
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
        run_tool(toolchain.linker, arguments, "system linker", toolchain.show_commands,
                 toolchain.silent);
#endif
        if (!native.library.empty()) {
            const auto target =
                std::filesystem::absolute(linked_output).parent_path() / native.library.filename();
            if (std::filesystem::weakly_canonical(target) !=
                std::filesystem::weakly_canonical(native.library)) {
                std::filesystem::copy_file(native.library, target,
                                           std::filesystem::copy_options::overwrite_existing);
            }
        }
    } else {
        run_tool(toolchain.linker,
                 {object_output.string(), "-o", linked_output.string(), "--kind",
                  library_mode ? "library" : "executable"},
                 "AOT linker", toolchain.show_commands, toolchain.silent);
    }
    if (!std::filesystem::is_regular_file(linked_output)) {
        throw SourceError("AOT linker did not create output: " + linked_output.string());
    }
}

void build_aot(const std::filesystem::path &input, const std::filesystem::path &assembly_output,
               const std::filesystem::path &object_output,
               const std::filesystem::path &linked_output, const AotToolchain &toolchain,
               bool library_mode, bool unchecked_integer) {
    generate_aot_file(input, assembly_output, library_mode, unchecked_integer);
    run_aot_toolchain(assembly_output, object_output, linked_output, toolchain, library_mode);
}

} // namespace axiom
