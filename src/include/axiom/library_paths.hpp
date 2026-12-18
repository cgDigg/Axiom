/*
 * Module: Executable-relative resolution of SDK library paths.
 */

#pragma once
#include <filesystem>

namespace axiom::detail {
std::filesystem::path executable_path();
std::filesystem::path resolve_library_dependency(const std::filesystem::path &directory,
                                                 const std::filesystem::path &dependency);
}
