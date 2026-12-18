/*
 * Module: Provides platform-specific dialogs and portable configuration
 * parsing and atomic persistence.
 */

#include "native_system.hpp"
#include <atomic>
#include <charconv>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <system_error>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <crt_externs.h>
#else
extern char **environ;
#endif
#endif

namespace axiom::native_system {
namespace {
std::string trim(std::string text) {
    const auto first = text.find_first_not_of(" \t\r");
    return first == std::string::npos
               ? std::string{}
               : text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}

void validate(const std::string &section, const std::string &key) {
    if (section.find_first_of("[]\r\n\0", 0, 5) != std::string::npos || trim(section) != section ||
        key.empty() || trim(key) != key ||
        key.find_first_of("=\r\n\0", 0, 4) != std::string::npos || key.front() == '#' ||
        key.front() == ';' || key.front() == '[')
        throw Error("invalid INI section or key");
}

std::string encode(const std::string &text) {
    std::string result;
    for (char c : text) {
        switch (c) {
        case '\\':
            result += "\\\\";
            break;
        case '\n':
            result += "\\n";
            break;
        case '\r':
            result += "\\r";
            break;
        case '\t':
            result += "\\t";
            break;
        default:
            result += c;
        }
    }
    return result;
}

std::string decode(const std::string &text) {
    std::string result;
    for (std::size_t n = 0; n < text.size(); ++n) {
        if (text[n] != '\\') {
            result += text[n];
            continue;
        }
        if (++n == text.size())
            throw Error("unfinished INI escape");
        switch (text[n]) {
        case '\\':
            result += '\\';
            break;
        case 'n':
            result += '\n';
            break;
        case 'r':
            result += '\r';
            break;
        case 't':
            result += '\t';
            break;
        default:
            throw Error("invalid INI escape");
        }
    }
    return result;
}

#ifdef _WIN32
std::wstring wide(const std::string &value) {
    if (value.empty())
        return {};
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                                         static_cast<int>(value.size()), nullptr, 0);
    if (!size)
        throw Error("invalid UTF-8 text");
    std::wstring result(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()),
                        result.data(), size);
    return result;
}
#else
int dialog(std::vector<std::string> arguments, bool capture = false) {
    std::vector<char *> argv;
    for (auto &argument : arguments)
        argv.push_back(argument.data());
    argv.push_back(nullptr);
    int pipes[2]{-1, -1};
    posix_spawn_file_actions_t actions;
    if (capture) {
        if (pipe(pipes) != 0)
            return -2;
        if (posix_spawn_file_actions_init(&actions) != 0) {
            close(pipes[0]);
            close(pipes[1]);
            return -2;
        }
        const bool ready =
            posix_spawn_file_actions_addclose(&actions, pipes[0]) == 0 &&
            posix_spawn_file_actions_adddup2(&actions, pipes[1], STDOUT_FILENO) == 0 &&
            (pipes[1] == STDOUT_FILENO ||
             posix_spawn_file_actions_addclose(&actions, pipes[1]) == 0);
        if (!ready) {
            posix_spawn_file_actions_destroy(&actions);
            close(pipes[0]);
            close(pipes[1]);
            return -2;
        }
    }
    pid_t child{};
#if defined(__APPLE__)
    auto environment = *_NSGetEnviron();
#else
    auto environment = environ;
#endif
    const int error = posix_spawnp(&child, argv.front(), capture ? &actions : nullptr, nullptr,
                                   argv.data(), environment);
    if (capture) {
        posix_spawn_file_actions_destroy(&actions);
        close(pipes[1]);
    }
    if (error) {
        if (capture)
            close(pipes[0]);
        return error == ENOENT ? -1 : -2;
    }
    std::string response;
    if (capture) {
        char buffer[128];
        for (;;) {
            const auto count = read(pipes[0], buffer, sizeof(buffer));
            if (count < 0 && errno == EINTR)
                continue;
            if (count <= 0)
                break;
            if (response.size() < 128)
                response.append(buffer, static_cast<std::size_t>(count));
        }
        close(pipes[0]);
    }
    int status{};
    while (waitpid(child, &status, 0) < 0) {
        if (errno != EINTR)
            return -2;
    }
    if (!WIFEXITED(status))
        return -2;
    const int code = WEXITSTATUS(status);
    if (capture) {
        if (code != 0)
            return -2;
        return response == "accepted\n" ? 1 : response == "dismissed\n" ? 0 : -2;
    }
    return code == 0 ? 1 : code == 1 ? 0 : -2;
}
#endif
} // namespace

int messageBox(const std::string &title, const std::string &text, MessageKind kind) {
    const int mode = static_cast<int>(kind);
    if (mode < 0 || mode > 3 || title.find('\0') != std::string::npos ||
        text.find('\0') != std::string::npos)
        return -3;
#ifdef _WIN32
    const UINT flags = mode == 3 ? MB_YESNO | MB_ICONQUESTION
                                 : MB_OK | (mode == 0   ? MB_ICONINFORMATION
                                            : mode == 1 ? MB_ICONWARNING
                                                        : MB_ICONERROR);
    const int result = MessageBoxW(nullptr, wide(text).c_str(), wide(title).c_str(), flags);
    return result == 0 ? -2 : result == IDOK || result == IDYES ? 1 : 0;
#elif defined(__APPLE__)
    const std::string script =
        mode == 3
            ? "on run argv\ntry\nset r to display dialog (item 2 of argv) with title (item 1 of argv) buttons {\"No\",\"Yes\"} default button \"Yes\"\nif button returned of r is \"No\" then return \"dismissed\"\nreturn \"accepted\"\non error number -128\nreturn \"dismissed\"\nend try\nend run"
            : "on run argv\ntry\ndisplay dialog (item 2 of argv) with title (item 1 of argv) buttons {\"OK\"} default button \"OK\"\nreturn \"accepted\"\non error number -128\nreturn \"dismissed\"\nend try\nend run";
    return dialog({"/usr/bin/osascript", "-e", script, "--", title, text}, true);
#else
    const char *display = std::getenv("DISPLAY");
    const char *wayland = std::getenv("WAYLAND_DISPLAY");
    if ((!display || !*display) && (!wayland || !*wayland))
        return -1;
    const char *option = mode == 3   ? "--question"
                         : mode == 0 ? "--info"
                         : mode == 1 ? "--warning"
                                     : "--error";
    int result = dialog({"zenity", option, "--no-markup", "--title=" + title, "--text=" + text});
    if (result == -1) {
        option = mode == 3 ? "--yesno" : mode == 0 ? "--msgbox" : mode == 1 ? "--sorry" : "--error";
        result = dialog({"kdialog", "--title", title, option, text});
    }
    return result;
#endif
}

/*
 * Parse configuration records into the in-memory section/key representation.
 */
void Config::load(const std::filesystem::path &path) {
    std::error_code size_error;
    const auto size = std::filesystem::file_size(path, size_error);
    if (!size_error && size > 1024 * 1024)
        throw Error("INI file exceeds 1 MiB");
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        if (!std::filesystem::exists(path)) {
            values_.clear();
            return;
        }
        throw Error("cannot open INI file");
    }
    // Bound the read itself as well as the initial file size (the file can grow).
    std::string contents(1024 * 1024 + 1, '\0');
    input.read(contents.data(), static_cast<std::streamsize>(contents.size()));
    if (input.bad())
        throw Error("cannot read INI file");
    const auto read_size = static_cast<std::size_t>(input.gcount());
    if (read_size > 1024 * 1024)
        throw Error("INI file exceeds 1 MiB");
    contents.resize(read_size);
    std::istringstream lines(contents);
    Config parsed;
    std::string section, line;
    std::size_t row = 0;
    while (std::getline(lines, line)) {
        if (row++ == 0 && line.starts_with("\xef\xbb\xbf"))
            line.erase(0, 3);
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const auto head = trim(line);
        if (head.empty() || head.front() == '#' || head.front() == ';')
            continue;
        if (head.front() == '[') {
            if (head.back() != ']')
                throw Error("invalid INI section at line " + std::to_string(row));
            section = head.substr(1, head.size() - 2);
            validate(section, "key");
            continue;
        }
        const auto equal = line.find('=');
        if (equal == std::string::npos)
            throw Error("invalid INI entry at line " + std::to_string(row));
        parsed.set(section, trim(line.substr(0, equal)), decode(line.substr(equal + 1)));
    }
    values_.swap(parsed.values_);
}

/*
 * Persist the complete configuration through a temporary output before
 * replacing the destination.
 */
void Config::save(const std::filesystem::path &path) const {
    std::string data;
    for (const auto &[section, entries] : values_) {
        if (!section.empty())
            data += "[" + section + "]\n";
        for (const auto &[key, value] : entries)
            data += key + "=" + encode(value) + "\n";
        data += '\n';
    }
    if (data.size() > 1024 * 1024)
        throw Error("INI file exceeds 1 MiB");
    static std::atomic<unsigned long long> sequence{};
    std::filesystem::path temporary;
    bool created = false;
    for (unsigned attempt = 0; attempt < 100; ++attempt) {
        temporary = path;
#ifdef _WIN32
        temporary +=
            ".tmp." + std::to_string(GetCurrentProcessId()) + "." + std::to_string(sequence++);
        HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            if (GetLastError() == ERROR_FILE_EXISTS)
                continue;
            throw Error("cannot create temporary INI file");
        }
        created = true;
        DWORD written{};
        const bool ok =
            WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) &&
            written == data.size() && FlushFileBuffers(file);
        const bool closed = CloseHandle(file) != FALSE;
#else
        temporary += ".tmp." + std::to_string(getpid()) + "." + std::to_string(sequence++);
        const int file = open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (file < 0) {
            if (errno == EEXIST)
                continue;
            throw Error("cannot create temporary INI file");
        }
        created = true;
        std::size_t written{};
        while (written < data.size()) {
            const auto count = write(file, data.data() + written, data.size() - written);
            if (count < 0 && errno == EINTR)
                continue;
            if (count <= 0)
                break;
            written += static_cast<std::size_t>(count);
        }
        const bool ok = written == data.size() && fsync(file) == 0;
        const bool closed = close(file) == 0;
#endif
        if (!ok || !closed) {
            std::filesystem::remove(temporary);
            throw Error("cannot write temporary INI file");
        }
        break;
    }
    if (!created)
        throw Error("cannot reserve temporary INI file");
    std::error_code error;
#ifdef _WIN32
    if (!MoveFileExW(temporary.c_str(), path.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        error = std::error_code(static_cast<int>(GetLastError()), std::system_category());
#else
    std::filesystem::rename(temporary, path, error);
#endif
    if (error) {
        std::filesystem::remove(temporary);
        throw Error("cannot replace INI file: " + error.message());
    }
}

bool Config::has(const std::string &section, const std::string &key) const {
    validate(section, key);
    const auto found = values_.find(section);
    return found != values_.end() && found->second.contains(key);
}

std::string Config::get(const std::string &section, const std::string &key,
                        const std::string &fallback) const {
    return has(section, key) ? values_.at(section).at(key) : fallback;
}

Int Config::getInt(const std::string &section, const std::string &key, Int fallback) const {
    if (!has(section, key))
        return fallback;
    const auto text = trim(get(section, key));
    Int result{};
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() ||
        result < -4294967296LL || result > 4294967296LL)
        throw Error("invalid INI integer");
    return result;
}

bool Config::getBool(const std::string &section, const std::string &key, bool fallback) const {
    if (!has(section, key))
        return fallback;
    const auto text = trim(get(section, key));
    if (text == "true" || text == "1")
        return true;
    if (text == "false" || text == "0")
        return false;
    throw Error("invalid INI boolean");
}

void Config::set(const std::string &section, const std::string &key, std::string value) {
    validate(section, key);
    if (value.find('\0') != std::string::npos)
        throw Error("INI value contains NUL");
    values_[section][key] = std::move(value);
}

bool Config::erase(const std::string &section, const std::string &key) {
    validate(section, key);
    const auto found = values_.find(section);
    return found != values_.end() && found->second.erase(key) != 0;
}
} // namespace axiom::native_system
