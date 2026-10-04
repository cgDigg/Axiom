#include "axiom_process.hpp"

#include <cstdlib>
#include <string>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {
#ifdef _WIN32
std::wstring wide(const char* text) {
    const auto count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, nullptr, 0);
    if (count == 0) {
        return {};
    }
    std::wstring result(static_cast<std::size_t>(count), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, result.data(), count) == 0) {
        return {};
    }
    result.pop_back();
    return result;
}

bool launch(const std::wstring& executable, std::wstring arguments, PROCESS_INFORMATION& process) {
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    return CreateProcessW(executable.c_str(), arguments.data(), nullptr, nullptr, FALSE,
        CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process) != FALSE;
}
#else
void report_failure(int descriptor, int reason) {
    const auto* bytes = reinterpret_cast<const char*>(&reason);
    std::size_t written{};
    while (written < sizeof(reason)) {
        const auto count = write(descriptor, bytes + written, sizeof(reason) - written);
        if (count > 0) {
            written += static_cast<std::size_t>(count);
        } else if (count < 0 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
    _exit(127);
}
#endif
}

Axiom::Int run(Axiom::Str command) {
    if (command == nullptr || *command == '\0') {
        return -1;
    }
#ifdef _WIN32
    const auto input = wide(command);
    if (input.empty()) {
        return -1;
    }
    wchar_t directory[MAX_PATH + 1]{};
    const auto length = GetSystemDirectoryW(directory, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) {
        return -1;
    }
    const auto shell = std::wstring(directory, length) + L"\\cmd.exe";
    PROCESS_INFORMATION process{};
    if (!launch(shell, L"\"" + shell + L"\" /d /s /c \"" + input + L"\"", process)) {
        return -1;
    }
    CloseHandle(process.hThread);
    const auto waited = WaitForSingleObject(process.hProcess, INFINITE);
    DWORD status{};
    const bool succeeded = waited == WAIT_OBJECT_0 && GetExitCodeProcess(process.hProcess, &status) != FALSE;
    CloseHandle(process.hProcess);
    return succeeded ? static_cast<Axiom::Int>(status) : -1;
#else
    const auto status = std::system(command);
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

Axiom::Bool start(Axiom::Str executable) {
    if (executable == nullptr || *executable == '\0') {
        return false;
    }
#ifdef _WIN32
    const auto path = wide(executable);
    if (path.empty() || path.find(L'"') != std::wstring::npos) {
        return false;
    }
    PROCESS_INFORMATION process{};
    if (!launch(path, L"\"" + path + L"\"", process)) {
        return false;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
#else
    int descriptors[2]{};
#if defined(__linux__)
    if (pipe2(descriptors, O_CLOEXEC) != 0) {
#else
    if (pipe(descriptors) != 0) {
#endif
        return false;
    }
    // Keep the error pipe away from stdio, even when the caller has closed it.
    const auto error_descriptor = fcntl(descriptors[1], F_DUPFD_CLOEXEC, 3);
    if (error_descriptor == -1) {
        close(descriptors[0]);
        close(descriptors[1]);
        return false;
    }
    close(descriptors[1]);
    descriptors[1] = error_descriptor;
    const auto child = fork();
    if (child < 0) {
        close(descriptors[0]);
        close(descriptors[1]);
        return false;
    }
    if (child == 0) {
        close(descriptors[0]);
        if (setsid() == -1) {
            report_failure(descriptors[1], errno);
        }
        const auto detached = fork();
        if (detached < 0) {
            report_failure(descriptors[1], errno);
        }
        if (detached > 0) {
            _exit(0);
        }
        const auto null_descriptor = open("/dev/null", O_RDWR);
        if (null_descriptor < 0) {
            report_failure(descriptors[1], errno);
        }
        for (int descriptor = 0; descriptor <= 2; ++descriptor) {
            if (dup2(null_descriptor, descriptor) == -1) {
                report_failure(descriptors[1], errno);
            }
        }
        if (null_descriptor > 2) {
            close(null_descriptor);
        }
        // No shell: the entire string is one executable path, not a command.
        execlp(executable, executable, static_cast<char*>(nullptr));
        report_failure(descriptors[1], errno);
    }
    close(descriptors[1]);
    int reason{};
    ssize_t count{};
    do {
        count = read(descriptors[0], &reason, sizeof(reason));
    } while (count < 0 && errno == EINTR);
    close(descriptors[0]);
    int status{};
    pid_t waited{};
    do {
        waited = waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    return count == 0 && waited == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
#endif
}

Axiom::Int _Frunsi(Axiom::Str command) {
    return run(command);
}

Axiom::Bool _Fstartsb(Axiom::Str executable) {
    return start(executable);
}
