#include "axiom/aot.hpp"
#include "axiom/language.hpp"
#include "axiom/native_abi.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {
void require(bool condition, const std::string &message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

struct StringBuffer {
    axiom_native_str header{};
    unsigned char bytes[512]{};

    explicit StringBuffer(const std::string &value) {
        require(value.size() <= sizeof(bytes), "probe command exceeds str capacity");
        header.size = value.size();
        std::memcpy(bytes, value.data(), value.size());
    }
};

class Library {
  public:
    explicit Library(const std::filesystem::path &path) {
#ifdef _WIN32
        handle_ = LoadLibraryW(path.c_str());
#else
        handle_ = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
        require(handle_ != nullptr, "cannot load command AOT library");
    }

    ~Library() {
#ifdef _WIN32
        FreeLibrary(handle_);
#else
        dlclose(handle_);
#endif
    }

    std::int64_t invoke(const std::string &command) {
        StringBuffer input(command);
#ifdef _WIN32
        auto function = GetProcAddress(handle_, "_Finvokesi");
#else
        auto function = dlsym(handle_, "_Finvokesi");
#endif
        require(function != nullptr, "AOT command wrapper is not exported");
        return reinterpret_cast<std::int64_t (*)(const axiom_native_str *)>(function)(
            &input.header);
    }

  private:
#ifdef _WIN32
    HMODULE handle_{};
#else
    void *handle_{};
#endif
};

int run(const std::filesystem::path &executable) {
#ifdef _WIN32
    auto command = L"\"" + executable.wstring() + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    require(CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE,
                           CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process) != FALSE,
            "cannot start command AOT test");
    const auto waited = WaitForSingleObject(process.hProcess, 10000);
    if (waited != WAIT_OBJECT_0) {
        TerminateProcess(process.hProcess, 1);
    }
    DWORD status{};
    const auto read = GetExitCodeProcess(process.hProcess, &status);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    require(waited == WAIT_OBJECT_0 && read != FALSE, "command AOT test timed out");
    return static_cast<int>(status);
#else
    const auto child = fork();
    require(child >= 0, "cannot fork command AOT test");
    if (child == 0) {
        execl(executable.c_str(), executable.c_str(), static_cast<char *>(nullptr));
        _exit(127);
    }
    int status{};
    require(waitpid(child, &status, 0) == child, "cannot wait for command AOT test");
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}
} // namespace

int main(int argc, char **argv) {
    namespace fs = std::filesystem;
    const auto directory =
        fs::temp_directory_path() /
        ("axiom_os_command_" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(directory);
    try {
        const auto fixture = fs::path(AXIOM_TEST_SOURCE_DIR) / "tools/tests/os_command.ax";
        for (const auto suffix : {"s", "S"}) {
            const auto tokens = axiom::Lexer(std::string("\"A\\0B\\rC\\nD\\tE\"") + suffix).scan();
            require(tokens.front().text == std::string("A\0B\rC\nD\tE", 9),
                    "NUL/CR/LF/tab escapes were not decoded into their bytes");
        }
        const auto artifacts = axiom::compile_library_file(fixture);
        auto program = axiom::compile_file(fixture);
        require(program.dependencies.empty(),
                "virtual os must not depend on the Process C extension");
        for (const auto &[symbol, id] : {std::pair{"_NI_Cos_____Fargvsl", 62u},
                                         {"_NI_Cos_____Fplatforms", 63u},
                                         {"_NI_Cos_____Fcommandsi", 64u}}) {
            const auto function = std::find_if(program.functions.begin(), program.functions.end(),
                                               [&](const auto &value) {
                                                   return value.symbol == symbol;
                                               });
            require(function != program.functions.end() && function->flags == (0x80000000u | id),
                    std::string("native ID/signature changed: ") + symbol);
        }
        axiom::VirtualMachine vm(axiom::bytecode::decode(axiom::bytecode::encode(program)));
        const auto checkpoint = std::get<std::int64_t>(vm.call("main"));
        require(checkpoint == 42,
                "VM command exit codes/validation failed at " + std::to_string(checkpoint));

#ifdef _WIN32
        const auto probe = directory / fs::path(u8"probe 软件.exe");
#else
        const auto probe = directory / fs::path(u8"probe 软件");
#endif
        fs::copy_file(AXIOM_OS_COMMAND_PROBE, probe);
        const auto utf8_path = probe.generic_u8string();
        const auto quoted_probe = "\"" + std::string(utf8_path.begin(), utf8_path.end()) + "\"";
        require(std::get<std::int64_t>(vm.call("invoke", {quoted_probe})) == 23,
                "VM command with spaces/UTF-8 executable path failed");
#ifndef _WIN32
        require(std::get<std::int64_t>(vm.call("invoke", {std::string("kill -TERM $$")})) == 143,
                "Unix signal status was not normalized");
#else
        require(std::get<std::int64_t>(vm.call("invoke", {std::string("\xff")})) == -1,
                "invalid UTF-8 command was accepted");
#endif
        for (const auto *source :
             {"import os;\nfunc main:int() {\n    return os::command(1);\n}\n",
              "import os;\nfunc main:int() {\n    return os::command();\n}\n"}) {
            bool rejected{};
            try {
                (void)axiom::compile_source(source);
            } catch (const axiom::SourceError &) {
                rejected = true;
            }
            require(rejected, "invalid command call was accepted");
        }
        const auto binary = directory / "command.axbin";
        axiom::bytecode::write_file(program, binary);
        auto assembly = directory / "command";
        assembly.replace_extension(
            axiom::assembly_file_extension(axiom::configured_assembly_syntax()));
        axiom::generate_aot_file(binary, assembly);
        if (argc >= 3) {
            auto object = directory / "command";
            object.replace_extension(axiom::object_file_extension());
#ifdef _WIN32
            const auto executable = directory / "command.exe";
            const auto library_path = directory / "command.dll";
#elif defined(__APPLE__)
            const auto executable = directory / "app";
            const auto library_path = directory / "command.dylib";
#else
            const auto executable = directory / "app";
            const auto library_path = directory / "command.so";
#endif
            const axiom::AotToolchain tools{argv[1], argv[2], axiom::AotToolchainFlavor::system};
            axiom::build_aot(binary, assembly, object, executable, tools);
            require(run(executable) == 42, "native AOT command exit codes/validation failed");
            axiom::bytecode::write_file(artifacts.program, binary);
            std::ofstream(directory / "command.symbol") << artifacts.symbols;
            axiom::build_aot(binary, assembly, object, library_path, tools, true);
            {
                Library native(library_path);
                require(native.invoke(quoted_probe) == 23, "native UTF-8 command path failed");
                require(native.invoke("") == -1 &&
                            native.invoke(std::string("exit 23\0ignored", 15)) == -1,
                        "native empty/NUL validation failed");
#ifndef _WIN32
                require(native.invoke("kill -TERM $$") == 143,
                        "native signal status normalization failed");
#else
                require(native.invoke("\xff") == -1, "native invalid UTF-8 command was accepted");
#endif
            }
        }
        fs::remove_all(directory);
        std::cout << "os.command regression passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\nArtifacts kept in " << directory << '\n';
        return 1;
    }
}
