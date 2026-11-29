#include "axiom/language.hpp"
#include "axiom/aot.hpp"
#include <chrono>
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
std::filesystem::path directory;
std::optional<axiom::AotToolchain> tools;
unsigned test_index{};

void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

int execute(const std::filesystem::path &path) {
#ifdef _WIN32
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    require(CreateProcessW(path.c_str(), nullptr, nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                           nullptr, nullptr, &startup, &process) != FALSE,
            "cannot start byte conversion AOT test");
    auto waited = WaitForSingleObject(process.hProcess, 10000);
    if (waited != WAIT_OBJECT_0)
        TerminateProcess(process.hProcess, 1);
    DWORD code{};
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    require(waited == WAIT_OBJECT_0, "byte conversion AOT test timed out");
    return static_cast<int>(code);
#else
    const auto child = fork();
    require(child >= 0, "fork failed");
    if (child == 0) {
        execl(path.c_str(), path.c_str(), static_cast<char *>(nullptr));
        _exit(127);
    }
    int status{};
    require(waitpid(child, &status, 0) == child, "wait failed");
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

void check(const std::string &source, int expected = 42) {
    auto program = axiom::compile_source(source);
    axiom::bytecode::verify(program);
    auto decoded = axiom::bytecode::decode(axiom::bytecode::encode(program));
    require(std::get<std::int64_t>(axiom::VirtualMachine(decoded).call("main")) == expected,
            "byte conversion VM result mismatch\n" + source);
    (void)axiom::generate_aot(program);
    if (tools) {
        auto base = directory / ("case_" + std::to_string(test_index++));
        auto binary = base.string() + ".axbin";
        auto assembly = base;
        assembly.replace_extension(
            axiom::assembly_file_extension(axiom::configured_assembly_syntax()));
        auto object = base;
        object.replace_extension(axiom::object_file_extension());
        auto executable = base.string() + ".exe";
        axiom::bytecode::write_file(program, binary);
        axiom::build_aot(binary, assembly, object, executable, *tools);
        require(execute(executable) == expected, "byte conversion native result mismatch");
    }
}

void reject(const std::string &source, const std::string &message) {
    try {
        (void)axiom::compile_source(source);
    } catch (const axiom::SourceError &error) {
        require(error.message().find(message) != std::string::npos, error.message());
        return;
    }
    throw std::runtime_error("expected byte conversion error: " + message);
}
} // namespace

int main(int argc, char **argv) {
    directory = std::filesystem::temp_directory_path() /
                ("axiom_ioput_byte_" +
                 std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(directory);
    if (argc == 3)
        tools = axiom::AotToolchain{argv[1], argv[2], axiom::AotToolchainFlavor::system};
    try {
        check(R"(
import std;
func main:int() {
    value a:byte = ioput::int_byte(42);
    return ioput::byte_int(a);
}
)");
        check(R"(
import std;
func main:int() {
    value a:byte = ioput::int_byte(0);
    value b:byte = ioput::int_byte(255);
    if ioput::byte_int(a) == 0 and ioput::byte_int(b) == 255; {
        return 42;
    }
    return 0;
}
)");
        check(R"(
import std;
func main:int() {
    value a:byte = oiput::int_byte(42);
    return oiput::byte_int(a);
}
)");
        check(R"(
import std;
func main:int() {
    value from:fhandle<byte,int> = ::ioput::int_byte;
    value to:fhandle<int,byte> = ::ioput::byte_int;
    value a:byte = from.call(42);
    return to.call(a);
}
)");
        reject("import std; func main:int() { return ioput::byte_int(true); }", "no matching");
        reject("import std; func main:int() { value a:byte = ioput::int_byte(true); return 0; }",
               "no matching");
        for (auto value : {-1, 256}) {
            auto source = "import std; func main:int() { value a:byte = ioput::int_byte(" +
                          std::to_string(value) + "); return ioput::byte_int(a); }";
            auto program = axiom::compile_source(source);
            bool failed{};
            try {
                (void)axiom::VirtualMachine(program).call("main");
            } catch (const axiom::SourceError &error) {
                failed = error.message().find("0..255") != std::string::npos;
            }
            require(failed, "out-of-range int_byte must fail");
        }
        std::filesystem::remove_all(directory);
        std::cout << "ioput byte conversion tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\nArtifacts kept in " << directory << '\n';
        return 1;
    }
}
