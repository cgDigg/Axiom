#pragma once
#include "axiom/language.hpp"
#include <filesystem>
#include <string>
#include <vector>

namespace axiom {
struct AotOptions {
    std::vector<std::filesystem::path> library_paths;
    std::vector<std::filesystem::path> header_directories;
};
struct AotArtifacts { std::string header; std::string source; };

[[nodiscard]] std::string generate_cpp(ModuleAst& module,
    const std::vector<std::filesystem::path>& headers={});
void generate_cpp_file(const std::filesystem::path& source,
    const std::filesystem::path& output, const AotOptions& options={});
[[nodiscard]] AotArtifacts generate_aot(const bytecode::Program& program,
    std::string_view header_name,
    const std::vector<std::filesystem::path>& imported_headers={},
    bool library_mode=false,
    const std::vector<std::string>& exported_symbols={});
void generate_aot_files(const std::filesystem::path& input,
    const std::filesystem::path& cpp_output,
    const std::filesystem::path& header_output,
    const std::vector<std::filesystem::path>& header_directories={},
    bool library_mode=false);
} // namespace axiom
