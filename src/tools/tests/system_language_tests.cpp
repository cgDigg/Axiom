#include "axiom/language.hpp"
#include "axiom/aot.hpp"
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
int run(const std::filesystem::path &path) {
#ifdef _WIN32
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(path.c_str(), nullptr, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                        nullptr, &startup, &process))
        throw std::runtime_error("cannot launch system AOT test");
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
        throw std::runtime_error("cannot fork system AOT test");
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
    const std::filesystem::path extension = argv[1], wrapper = argv[2];
    const auto directory =
        std::filesystem::temp_directory_path() /
        ("axiom-system-language-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        std::filesystem::create_directories(directory / "std");
        std::filesystem::copy_file(extension, directory / extension.filename());
        std::filesystem::copy_file(wrapper, directory / "std/system.axbin");
        auto symbols = wrapper;
        symbols.replace_extension(".symbol");
        std::filesystem::copy_file(symbols, directory / "std/system.symbol");
        const auto source = directory / "main.ax";
        std::ofstream(source) << R"(
from std import system;
func main:int(){
    value config:std::Config=std::Config("settings.ini");
    if not config.set("app","title","Axiom");{return 1;}
    if not config.set_int("app","count",42);{return 2;}
    if not config.set_bool("app","enabled",true);{return 3;}
    if config.get("app","title","")!="Axiom";{return 4;}
    if config.get_int("app","count",0)!=42;{return 5;}
    if not config.get_bool("app","enabled",false);{return 6;}
    if not config.has("app","count");{return 7;}
    if not config.erase("app","count");{return 8;}
    if std::MessageBox("test","must not display",99)!=-3;{return 9;}
    if std::system_error()=="";{return 10;}
    return 42;
}
)";
        const auto old = std::filesystem::current_path();
        std::filesystem::current_path(directory);
        try {
            auto program = axiom::compile_file(source, {directory / "std"});
            if (std::get<std::int64_t>(axiom::VirtualMachine(program, directory).call("main")) !=
                42)
                throw std::runtime_error("Axiom system wrapper failed");
            const auto checked_binary = directory / "checked.axbin";
            auto checked_assembly = directory / "checked";
            checked_assembly.replace_extension(
                axiom::assembly_file_extension(axiom::configured_assembly_syntax()));
            axiom::bytecode::write_file(program, checked_binary);
            axiom::generate_aot_file(checked_binary, checked_assembly);
            if (argc == 5) {
                const auto binary = directory / "main.axbin";
                const auto assembly =
                    directory / ("main" + std::string(axiom::assembly_file_extension(
                                              axiom::configured_assembly_syntax())));
                const auto object =
                    directory / ("main" + std::string(axiom::object_file_extension()));
                const auto executable = directory / "system-test.exe";
                axiom::bytecode::write_file(program, binary);
                axiom::build_aot(binary, assembly, object, executable,
                                 {argv[3], argv[4], axiom::AotToolchainFlavor::system});
                if (run(executable) != 42)
                    throw std::runtime_error("AOT system extension result mismatch");
            }
        } catch (...) {
            std::filesystem::current_path(old);
            throw;
        }
        std::filesystem::current_path(old);
        std::filesystem::remove_all(directory);
        std::cout << "Axiom system wrapper and AOT generation passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\nArtifacts: " << directory << '\n';
        return 1;
    }
}
