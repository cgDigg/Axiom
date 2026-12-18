/*
 * Module: Finds the actual running executable and derives installation-
 * relative library search paths.
 */

#include "axiom/library_paths.hpp"
#include <vector>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace axiom::detail {
std::filesystem::path executable_path() {
    std::filesystem::path executable;
#ifdef _WIN32
    std::vector<wchar_t> buffer(32768);
    const auto size = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (size && size < buffer.size())
        executable = std::wstring(buffer.data(), size);
#elif defined(__APPLE__)
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::vector<char> buffer(size);
    if (_NSGetExecutablePath(buffer.data(), &size) == 0)
        executable = buffer.data();
#else
    std::error_code error;
    executable = std::filesystem::read_symlink("/proc/self/exe", error);
#endif
    return executable;
}

std::filesystem::path resolve_library_dependency(const std::filesystem::path &directory,
                                                 const std::filesystem::path &dependency) {
    const auto direct = directory / dependency;
    if (std::filesystem::is_regular_file(direct) || dependency.has_parent_path())
        return direct;
    const auto executable = executable_path();
    std::vector<std::filesystem::path> roots{directory / "std"};
    if (directory.filename() == "std")
        roots.push_back(directory.parent_path());
    if (!executable.empty()) {
        roots.push_back(executable.parent_path() / "std");
        roots.push_back(executable.parent_path());
    }
    for (const auto &root : roots)
        if (std::filesystem::is_regular_file(root / dependency))
            return root / dependency;
    return direct;
}
} // namespace axiom::detail
