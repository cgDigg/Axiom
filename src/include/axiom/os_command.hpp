/*
 * Module: Host command execution support for the OS built-in library.
 */

#pragma once

#include <cstdint>
#include <cstdlib>
#include <string>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/wait.h>
#endif

namespace axiom::detail {
// Shared by the VM and entity AOT runtime. Validate before calling a C-string
// API so an embedded NUL cannot silently execute only the command's prefix.
inline std::int64_t os_command(const std::string &command) {
    if (command.empty() || command.find('\0') != std::string::npos) {
        return -1;
    }
#ifdef _WIN32
    const auto size =
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, command.c_str(), -1, nullptr, 0);
    if (size == 0) {
        return -1;
    }
    std::wstring wide(static_cast<std::size_t>(size), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, command.c_str(), -1, wide.data(),
                            size) == 0) {
        return -1;
    }
    return _wsystem(wide.c_str());
#else
    const auto status = std::system(command.c_str());
    if (status == -1) {
        return -1;
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) {
        return 128 + WTERMSIG(status);
    }
    return -1;
#endif
}
} // namespace axiom::detail
