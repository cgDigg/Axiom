#include "axiom/language.hpp"
#include "axiom/aot.hpp"
#include "axiom/jit.hpp"
#include "AxiomStd.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {
void require(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}

int run(const std::filesystem::path &path) {
#ifdef _WIN32
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(path.c_str(), nullptr, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                        nullptr, &startup, &process))
        throw std::runtime_error("cannot launch pathlib AOT test");
    const auto waited = WaitForSingleObject(process.hProcess, 15000);
    if (waited != WAIT_OBJECT_0)
        TerminateProcess(process.hProcess, 1);
    DWORD code{};
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return waited == WAIT_OBJECT_0 ? static_cast<int>(code) : -1;
#else
    const auto child = fork();
    if (child < 0)
        throw std::runtime_error("cannot fork pathlib AOT test");
    if (child == 0) {
        execl(path.c_str(), path.c_str(), static_cast<char *>(nullptr));
        _exit(127);
    }
    int status{};
    if (waitpid(child, &status, 0) != child)
        return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 3 && argc != 5)
        return 2;
    const auto directory =
        std::filesystem::temp_directory_path() /
        ("axiom-pathlib-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto old = std::filesystem::current_path();
    try {
        std::filesystem::create_directories(directory / "std");
        const std::filesystem::path extension = argv[1], wrapper = argv[2];
        std::filesystem::copy_file(extension, directory / extension.filename());
        std::filesystem::copy_file(wrapper, directory / "std/pathlib.axbin");
        auto symbol = wrapper;
        symbol.replace_extension(".symbol");
        std::filesystem::copy_file(symbol, directory / "std/pathlib.symbol");
        std::filesystem::current_path(directory);
        std::ofstream("data.txt") << "data";
        std::ofstream(std::filesystem::path(u8"文件.txt")) << "unicode";
        require(path_exists("data.txt") && path_is_file("data.txt") && !path_is_dir("data.txt"),
                "file query");
        require(path_exists("std") && path_is_dir("std") && !path_is_file("std"),
                "directory query");
        require(!path_exists("missing") && system_error()[0] == '\0', "missing is not an error");
        require(!path_exists("data.txt/child") && system_error()[0] == '\0',
                "non-directory ancestor");
        require(!path_exists(nullptr) && system_error()[0] != '\0', "null argument error");
        require(!path_exists(std::string(513, 'a').c_str()) && system_error()[0] != '\0',
                "path capacity");
        require(std::string(path_filename("std/name.txt")) == "name.txt" &&
                    system_error()[0] == '\0',
                "filename and error reset");
        require(std::string(path_parent("std/name.txt")) == "std", "parent");
        require(std::filesystem::path(path_join("std", "name.txt")) ==
                    std::filesystem::path("std/name.txt"),
                "join");
        require(std::string(path_join(std::string(510, 'a').c_str(), "bbbb")).empty() &&
                    system_error()[0] != '\0',
                "join result capacity");
        std::error_code error;
        std::filesystem::create_symlink("data.txt", "link", error);
        if (!error) {
            require(path_is_file("link"), "symlink target");
            std::filesystem::remove("data.txt");
            require(!path_exists("link") && system_error()[0] == '\0', "dangling symlink");
            std::ofstream("data.txt") << "data";
        }
        std::ofstream("main.ax") << R"(
from std import pathlib;
func main:int(){
    if not std::pathlib::exists("data.txt");{return 1;}
    if not std::pathlib::is_file("data.txt");{return 2;}
    if not std::pathlib::is_dir("std");{return 3;}
    if std::pathlib::exists("missing");{return 4;}
    if std::pathlib::error()!="";{return 5;}
    if std::pathlib::filename("std/name.txt")!="name.txt";{return 6;}
    if std::pathlib::parent("std/name.txt")!="std";{return 7;}
    if not std::pathlib::exists(std::pathlib::join("std",".."));{return 8;}
    if not std::pathlib::is_file("文件.txt");{return 9;}
    return 42;
}
)";
        auto program = axiom::compile_file(directory / "main.ax", {directory / "std"});
        require(std::get<std::int64_t>(axiom::VirtualMachine(program, directory).call("main")) ==
                    42,
                "VM wrapper");
        require(std::get<std::int64_t>(axiom::ExecutionEngine(program, directory).call("main")) ==
                    42,
                "mixed JIT wrapper");
        axiom::bytecode::write_file(program, directory / "main.axbin");
        axiom::generate_aot_file(directory / "main.axbin",
                                 directory / ("main" + std::string(axiom::assembly_file_extension(
                                                           axiom::configured_assembly_syntax()))));
        if (argc == 5) {
            const auto assembly = directory / ("main" + std::string(axiom::assembly_file_extension(
                                                            axiom::configured_assembly_syntax())));
            const auto object = directory / ("main" + std::string(axiom::object_file_extension()));
            const auto executable = directory / "pathlib-test.exe";
            axiom::build_aot(directory / "main.axbin", assembly, object, executable,
                             {argv[3], argv[4], axiom::AotToolchainFlavor::system});
            require(run(executable) == 42, "native AOT execution");
        }
        std::filesystem::current_path(old);
        std::filesystem::remove_all(directory);
        std::cout << "Pathlib ABI, VM, AOT generation and package tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::filesystem::current_path(old);
        std::filesystem::remove_all(directory);
        std::cerr << error.what() << '\n';
        return 1;
    }
}
