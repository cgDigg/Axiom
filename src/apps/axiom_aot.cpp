#include "axiom/aot.hpp"
#include "axiom/language.hpp"

#include <filesystem>
#include <iostream>
#include <string>

namespace {

std::string executable_suffix() {
#if defined(_WIN32)
    return ".exe";
#else
    return {};
#endif
}

std::string library_suffix() {
#if defined(_WIN32)
    return ".dll";
#elif defined(__APPLE__)
    return ".dylib";
#else
    return ".so";
#endif
}

std::filesystem::path default_linked_output(const std::filesystem::path &input, bool library_mode) {
    auto result = input;
    result.replace_extension(library_mode ? library_suffix() : executable_suffix());
    return result;
}

axiom::AotToolchain default_toolchain(const std::filesystem::path &executable) {
#if defined(_WIN32)
    const auto tools = std::filesystem::absolute(executable).parent_path() / "tools";
    return {tools / "axiom-as.exe", tools / "axiom-ld.exe", axiom::AotToolchainFlavor::system};
#else
    (void)executable;
    return {"as", "ld", axiom::AotToolchainFlavor::system};
#endif
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        std::cerr << "usage: axiom-aot <input.axbin> [--library|-LIB] [-o linked-output] "
                     "[--assembly output.asm|output.s] [--object output.obj|output.o] "
                     "[--assembler path] [--linker path] [--system-tools|--placeholder-tools]\n";
        return 2;
    }
    try {
        std::filesystem::path input;
        std::filesystem::path linked_output;
        std::filesystem::path assembly_output;
        std::filesystem::path object_output;
        auto toolchain = default_toolchain(argv[0]);
        bool library_mode = false;
        for (int index = 1; index < argc; ++index) {
            const std::string argument = argv[index];
            if (argument == "--library" || argument == "-LIB") {
                library_mode = true;
            } else if (argument == "-o") {
                if (++index >= argc) {
                    throw axiom::SourceError("-o requires a linked output path");
                }
                linked_output = argv[index];
            } else if (argument == "--assembly") {
                if (++index >= argc) {
                    throw axiom::SourceError("--assembly requires a path");
                }
                assembly_output = argv[index];
            } else if (argument == "--object") {
                if (++index >= argc) {
                    throw axiom::SourceError("--object requires a path");
                }
                object_output = argv[index];
            } else if (argument == "--assembler") {
                if (++index >= argc) {
                    throw axiom::SourceError("--assembler requires a path or command name");
                }
                toolchain.assembler = argv[index];
            } else if (argument == "--linker") {
                if (++index >= argc) {
                    throw axiom::SourceError("--linker requires a path or command name");
                }
                toolchain.linker = argv[index];
            } else if (argument == "--system-tools") {
                toolchain.flavor = axiom::AotToolchainFlavor::system;
            } else if (argument == "--placeholder-tools") {
                toolchain.flavor = axiom::AotToolchainFlavor::placeholder;
            } else if (input.empty()) {
                input = argument;
            } else {
                throw axiom::SourceError("unexpected argument: " + argument);
            }
        }

        if (input.empty()) {
            throw axiom::SourceError("missing input bytecode file");
        }
        if (input.extension() != ".axbin") {
            throw axiom::SourceError(
                "Axiom-AOT accepts precompiled .axbin files; compile source with axiomc first");
        }
        if (linked_output.empty()) {
            linked_output = default_linked_output(input, library_mode);
        }
        if (assembly_output.empty()) {
            assembly_output = input;
            assembly_output.replace_extension(
                axiom::assembly_file_extension(axiom::configured_assembly_syntax()));
        }
        if (object_output.empty()) {
            object_output = input;
            object_output.replace_extension(axiom::object_file_extension());
        }

        axiom::build_aot(input, assembly_output, object_output, linked_output, toolchain,
                         library_mode);
        std::cout << "generated " << assembly_output.string() << ", " << object_output.string()
                  << " and " << linked_output.string() << " using "
                  << axiom::assembly_syntax_name(axiom::configured_assembly_syntax())
                  << (library_mode ? " (library)" : "") << '\n';
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "AOT error: " << error.what() << '\n';
        return 1;
    }
}
