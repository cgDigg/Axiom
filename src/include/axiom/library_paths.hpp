#pragma once
#include <filesystem>

namespace axiom::detail {
std::filesystem::path resolve_library_dependency(const std::filesystem::path &directory,
                                                 const std::filesystem::path &dependency);
}
