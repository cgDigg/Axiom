/*
 * Module: Public native code generation and toolchain configuration interface.
 */

#pragma once

#include "axiom/bytecode.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace axiom {

enum class AssemblySyntax {
    masm,
    gas
};

struct AotArtifacts {
    AssemblySyntax syntax{AssemblySyntax::masm};
    std::string assembly;
    std::vector<std::string> exported_symbols;
};

struct CppAotArtifacts {
    std::string cpp;
    std::string masm; // Windows MSVC companion; empty on other platforms.
};

[[nodiscard]] CppAotArtifacts
generate_aot_cpp(const bytecode::Program &program, bool library_mode = false,
                 const std::vector<std::string> &exported_symbols = {},
                 bool unchecked_integer = false);
void generate_aot_cpp_file(const std::filesystem::path &input,
                           const std::filesystem::path &cpp_output, bool library_mode = false,
                           bool unchecked_integer = false);

enum class AotToolchainFlavor {
    placeholder,
    system
};

struct AotToolchain {
    std::filesystem::path assembler;
    std::filesystem::path linker;
    AotToolchainFlavor flavor{AotToolchainFlavor::placeholder};
    bool show_commands{};
    bool silent{};
};

[[nodiscard]] AssemblySyntax configured_assembly_syntax() noexcept;
[[nodiscard]] std::string_view assembly_syntax_name(AssemblySyntax syntax) noexcept;
[[nodiscard]] std::string_view assembly_file_extension(AssemblySyntax syntax) noexcept;
[[nodiscard]] std::string_view object_file_extension() noexcept;

[[nodiscard]] AotArtifacts generate_aot(const bytecode::Program &program, bool library_mode = false,
                                        const std::vector<std::string> &exported_symbols = {},
                                        bool unchecked_integer = false);

void generate_aot_file(const std::filesystem::path &input,
                       const std::filesystem::path &assembly_output, bool library_mode = false,
                       bool unchecked_integer = false);

// Assemble without validating or invoking a linker or resolving link-time libraries.
void assemble_aot_file(const std::filesystem::path &assembly_input,
                       const std::filesystem::path &object_output, const AotToolchain &toolchain);

void run_aot_toolchain(const std::filesystem::path &assembly_input,
                       const std::filesystem::path &object_output,
                       const std::filesystem::path &linked_output, const AotToolchain &toolchain,
                       bool library_mode = false);

void build_aot(const std::filesystem::path &input, const std::filesystem::path &assembly_output,
               const std::filesystem::path &object_output,
               const std::filesystem::path &linked_output, const AotToolchain &toolchain,
               bool library_mode = false, bool unchecked_integer = false);

} // namespace axiom
