#include "axiom/cli.hpp"
#include "axiom/aot.hpp"
#include "axiom/language.hpp"

#include <filesystem>
#include <iostream>
#include <sstream>
#include <string>
#include <chrono>
#include <memory>

namespace {
struct TemporaryAssembly {
    std::filesystem::path directory;

    TemporaryAssembly() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned attempt = 0; attempt < 100; ++attempt) {
            auto candidate =
                std::filesystem::temp_directory_path() /
                ("axiom-aot-object-" + std::to_string(stamp) + "-" + std::to_string(attempt));
            if (std::filesystem::create_directory(candidate)) {
                directory = std::move(candidate);
                return;
            }
        }
        throw axiom::SourceError("cannot create temporary AOT assembly directory");
    }

    ~TemporaryAssembly() {
        std::error_code error;
        std::filesystem::remove_all(directory, error);
    }
};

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
        std::cerr
            << "usage: axiom-aot <input.axbin> [--library|-LIB] [-o linked-output] "
               "[-O] [--asm|--object|-obj|--cpp-allow] [--assembly path] [--object-output path] "
               "[--assembler path] [--linker path] [--system-tools|--placeholder-tools] [--cmd] [--silent] [--version]\n"
               "       [--asm-outdir directory] [--obj-outdir directory] [--exe-outdir directory]\n";
        return 2;
    }
    try {
        std::filesystem::path input;
        std::filesystem::path linked_output;
        std::filesystem::path assembly_output;
        std::filesystem::path object_output;
        std::filesystem::path asm_outdir;
        std::filesystem::path obj_outdir;
        std::filesystem::path exe_outdir;
        auto toolchain = default_toolchain(argv[0]);
        bool library_mode = false;
        bool unchecked_integer = false;
        enum class Stage {
            linked,
            assembly,
            object,
            cpp_source
        };
        auto stage = Stage::linked;
        const auto select_stage = [&](Stage requested) {
            if (stage != Stage::linked && stage != requested)
                throw axiom::SourceError(
                    "--asm and --object/-obj cannot be combined; --cpp-allow is also exclusive");
            stage = requested;
        };
        for (int index = 1; index < argc; ++index) {
            const std::string argument = argv[index];
            if (argument == "--version")
                return axiom::cli::print_version("axiom-aot");
            if (argument == "--silent") {
                toolchain.silent = true;
            } else if (argument == "-O") {
                unchecked_integer = true;
            } else if (argument == "--cmd") {
                toolchain.show_commands = true;
            } else if (argument == "--library" || argument == "-LIB") {
                library_mode = true;
            } else if (argument == "-o") {
                if (++index >= argc) {
                    throw axiom::SourceError("-o requires an output path");
                }
                linked_output = argv[index];
            } else if (argument == "--assembly") {
                if (++index >= argc) {
                    throw axiom::SourceError("--assembly requires a path");
                }
                assembly_output = argv[index];
            } else if (argument == "--asm") {
                select_stage(Stage::assembly);
            } else if (argument == "--cpp-allow") {
                select_stage(Stage::cpp_source);
            } else if (argument == "--object" || argument == "-obj") {
                select_stage(Stage::object);
                // Accept the former --object <path> spelling as an object-only request.
                if (index + 1 < argc) {
                    const auto extension = std::filesystem::path(argv[index + 1]).extension();
                    if (extension == ".obj" || extension == ".o")
                        object_output = argv[++index];
                }
            } else if (argument == "--object-output") {
                if (++index >= argc) {
                    throw axiom::SourceError("--object-output requires a path");
                }
                object_output = argv[index];
            } else if (argument == "--asm-outdir" || argument == "--obj-outdir" ||
                       argument == "--exe-outdir") {
                if (++index >= argc || std::string_view(argv[index]).empty() ||
                    std::string_view(argv[index]).starts_with('-')) {
                    throw axiom::SourceError(argument + " requires a directory");
                }
                auto &directory = argument == "--asm-outdir"   ? asm_outdir
                                  : argument == "--obj-outdir" ? obj_outdir
                                                               : exe_outdir;
                directory = argv[index];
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

        std::ostringstream quiet_output;
        std::ostream &status = toolchain.silent ? quiet_output : std::cout;
        if (input.empty()) {
            throw axiom::SourceError("missing input bytecode file");
        }
        if (input.extension() != ".axbin") {
            throw axiom::SourceError(
                "Axiom-AOT accepts precompiled .axbin files; compile source with axiomc first");
        }
        if (stage == Stage::cpp_source) {
            if (!assembly_output.empty() || !object_output.empty())
                throw axiom::SourceError(
                    "--assembly/--object-output are not used with --cpp-allow");
            if (!asm_outdir.empty() || !obj_outdir.empty() || !exe_outdir.empty())
                throw axiom::SourceError(
                    "assembly, object and linked output directories are not used with --cpp-allow");
            if (linked_output.empty()) {
                linked_output = input;
                linked_output.replace_extension(".cpp");
            }
            axiom::generate_aot_cpp_file(input, linked_output, library_mode, unchecked_integer);
            status << "generated " << linked_output.string() << " (C++ native AOT source)\n";
#if defined(_WIN32)
            auto companion = linked_output;
            companion.replace_extension(".asm");
            status << "generated " << companion.string() << " (MSVC x64 companion)\n";
#endif
            return 0;
        }
        if (stage == Stage::assembly && !linked_output.empty()) {
            if (!assembly_output.empty())
                throw axiom::SourceError("use either -o or --assembly for assembly-only output");
            assembly_output = linked_output;
        }
        if (stage == Stage::object && !linked_output.empty()) {
            if (!object_output.empty())
                throw axiom::SourceError("use either -o or an explicit object output path");
            object_output = linked_output;
        }
        if (stage == Stage::assembly && (!object_output.empty() || !obj_outdir.empty()))
            throw axiom::SourceError("object output is not used with --asm");
        if (stage != Stage::linked && !exe_outdir.empty())
            throw axiom::SourceError("--exe-outdir requires the link stage");
        if (linked_output.empty()) {
            linked_output = default_linked_output(input, library_mode);
        }
        const bool keep_assembly = !assembly_output.empty() || !asm_outdir.empty();
        if (assembly_output.empty()) {
            assembly_output =
                stage == Stage::object && !object_output.empty() ? object_output : input;
            assembly_output.replace_extension(
                axiom::assembly_file_extension(axiom::configured_assembly_syntax()));
        }
        if (object_output.empty()) {
            object_output = input;
            object_output.replace_extension(axiom::object_file_extension());
        }
        if (!asm_outdir.empty())
            assembly_output = asm_outdir / assembly_output.filename();
        if (!obj_outdir.empty())
            object_output = obj_outdir / object_output.filename();
        if (!exe_outdir.empty())
            linked_output = exe_outdir / linked_output.filename();

        const auto source_path = std::filesystem::absolute(input).lexically_normal();
        const auto protects_input = [&](const std::filesystem::path &path) {
            if (std::filesystem::absolute(path).lexically_normal() == source_path)
                throw axiom::SourceError("AOT output must not overwrite input bytecode");
        };
        protects_input(assembly_output);
        if (stage != Stage::assembly)
            protects_input(object_output);
        if (stage == Stage::linked)
            protects_input(linked_output);
        if (stage == Stage::assembly) {
            axiom::generate_aot_file(input, assembly_output, library_mode, unchecked_integer);
            status << "generated " << assembly_output.string() << " (assembly only)\n";
            return 0;
        }
        if (stage == Stage::object) {
            std::unique_ptr<TemporaryAssembly> temporary;
            if (!keep_assembly) {
                temporary = std::make_unique<TemporaryAssembly>();
                assembly_output = temporary->directory / "program";
                assembly_output.replace_extension(
                    axiom::assembly_file_extension(axiom::configured_assembly_syntax()));
            }
            if (std::filesystem::absolute(assembly_output).lexically_normal() ==
                std::filesystem::absolute(object_output).lexically_normal())
                throw axiom::SourceError("AOT assembly and object output paths must be different");
            axiom::generate_aot_file(input, assembly_output, library_mode, unchecked_integer);
            axiom::assemble_aot_file(assembly_output, object_output, toolchain);
            status << "generated " << object_output.string() << " (object only)";
            if (keep_assembly)
                status << "; assembly retained at " << assembly_output.string();
            status << '\n';
            return 0;
        }

        axiom::build_aot(input, assembly_output, object_output, linked_output, toolchain,
                         library_mode, unchecked_integer);
        status << "generated " << assembly_output.string() << ", " << object_output.string()
               << " and " << linked_output.string() << " using "
               << axiom::assembly_syntax_name(axiom::configured_assembly_syntax())
               << (library_mode ? " (library)" : "") << '\n';
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "AOT error: " << error.what() << '\n';
        return 1;
    }
}
