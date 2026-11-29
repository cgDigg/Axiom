#include "axiom/language.hpp"
#include "axiom/aot.hpp"
#include <chrono>
#include <algorithm>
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
    const auto previous_mode = SetErrorMode(GetErrorMode() | SEM_NOGPFAULTERRORBOX);
    const auto created = CreateProcessW(path.c_str(), nullptr, nullptr, nullptr, FALSE,
                                        CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process);
    SetErrorMode(previous_mode);
    require(created != FALSE, "cannot start bitwise not AOT test");
    auto waited = WaitForSingleObject(process.hProcess, 10000);
    if (waited != WAIT_OBJECT_0)
        TerminateProcess(process.hProcess, 1);
    DWORD code{};
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    require(waited == WAIT_OBJECT_0, "bitwise not AOT test timed out");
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
            "bitwise not VM result mismatch\n" + source);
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
        require(execute(executable) == expected, "bitwise not native result mismatch");
    }
}

void reject(const std::string &source, const std::string &message) {
    try {
        (void)axiom::compile_source(source);
    } catch (const axiom::SourceError &error) {
        require(error.message().find(message) != std::string::npos, error.message());
        return;
    }
    throw std::runtime_error("expected bitwise not error: " + message);
}
} // namespace

int main(int argc, char **argv) {
    directory = std::filesystem::temp_directory_path() /
                ("axiom_bitnot_" +
                 std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(directory);
    if (argc == 3)
        tools = axiom::AotToolchain{argv[1], argv[2], axiom::AotToolchainFlavor::system};
    try {
        check(R"(
func main:int() {
    if !0 == -1 and !1 == -2 and !!42 == 42 and !-1 == 0; { return 42; }
    return 0;
}
)");
        check(R"(
func invert:int(n:int) { return !n; }
func main:int() { return invert(-43); }
)");
        check(R"(
import std;
func invert:byte(n:byte) {
    value result:byte=!n;
    return result;
}
func main:int() {
    value a:byte=oiput::int_byte(213);
    value zero:byte=oiput::int_byte(0);
    value high:byte=oiput::int_byte(255);
    if oiput::byte_int(!zero)==255 and oiput::byte_int(!high)==0; {
        return oiput::byte_int(invert(a));
    }
    return 0;
}
)");
        check(R"(
import std;
func main:int() {
    value n:byte=213;
    value result:byte=!n;
    return oiput::byte_int(result);
}
)");
        check(R"(
func main:int() {
    if !1+2 == -4 and !1&2 == 2 and not !0 == 0; { return 42; }
    return 0;
}
)");
        check(R"(
func invert:const int(n:int) { return !n; }
func main:int() {
    compif (!0 == -1); { return invert(-43); }
    else { return 0; }
}
)");
        check(R"(
import std;
func invert:const byte(n:byte) { return !n; }
func main:int() {
    value input:byte=213;
    value result:byte=invert(input);
    return oiput::byte_int(result);
}
)");
        check(R"(
func !:const operator int(n:auto<int>) { return n+1; }
func main:int() {
    compif (!41==42); { return 42; }
    else { return 0; }
}
)");
        check(R"(
func not:operator int(n:int) { return n+2; }
func !:inline operator int(n:int) { return n+1; }
func main:int() {
    if (not 40)==42; { return !41; }
    return 0;
}
)");
        check(R"(
class Mask {
    value n:private int;
    func init:void(n:int) { member$n=n; }
    func !:public operator int(self) { return !member$n; }
}
func main:int() {
    value mask:Mask=Mask(-43);
    return !mask;
}
)");
        check(R"(
class Count {
    value n:public int;
    func init:void() { member$n=0; }
    func next:int() {
        member$n++;
        return -43;
    }
}
func main:int() {
    value count:Count=Count();
    value result:int=!count.next();
    if count.n==1; { return result; }
    return 0;
}
)");
        reject("func main:int() { return !true; }", "! operand");
        reject("func main:int() { return !1.5; }", "! operand");
        reject("func !:int(n:int) { return n; } func main:int() { return 0; }", "operator marker");
        reject(
            "class X { func init:void() { return; } func !:operator int(self,n:int) { return n; } } func main:int() { return 0; }",
            "requires only self");
        reject("func bad:const int() { return !4294967296; } func main:int() { return bad(); }",
               "range");
        auto runtime = axiom::compile_source(R"(
func invert:int(n:int) {
    value ignored:int=n&255;
    value result:int=!n;
    return result+ignored;
}
func main:int() { return invert(4294967296); }
)");
        require(runtime.minor == 6, "bitnot must upgrade mixed binary/unary bytecode to 1.6");
        require(std::any_of(runtime.code.begin(), runtime.code.end(),
                            [](const auto &op) {
                                return op.opcode == axiom::bytecode::OpCode::LBITNOT;
                            }),
                "local BITNOT was not generated");
        bool failed{};
        try {
            (void)axiom::VirtualMachine(runtime).call("main");
        } catch (const axiom::SourceError &error) {
            failed = error.message().find("range") != std::string::npos;
        }
        require(failed, "integer complement must not escape int range");
        auto old = runtime;
        old.minor = 5;
        bool invalid_version{};
        try {
            (void)axiom::bytecode::encode(old);
        } catch (const axiom::bytecode::FormatError &) {
            invalid_version = true;
        }
        require(invalid_version, "BITNOT accepted in AXBIN 1.5");
        if (tools) {
            auto file = directory / "overflow.axbin";
            axiom::bytecode::write_file(runtime, file);
            auto assembly = directory / ("overflow" + std::string(axiom::assembly_file_extension(
                                                          axiom::configured_assembly_syntax())));
            auto object = directory / ("overflow" + std::string(axiom::object_file_extension()));
            auto executable = directory / "overflow.exe";
            axiom::build_aot(file, assembly, object, executable, *tools);
            require(execute(executable) < 0, "native bitnot overflow must trap");
        }
        auto library = directory / "unary.ax";
        std::ofstream(library) << R"(
export;
func !:operator int(n:int) { return n+1; }
)";
        auto artifacts = axiom::compile_library_file(library);
        require(artifacts.symbols.find("!|free_operator|") != std::string::npos,
                "unary ! metadata is missing");
        std::ofstream(directory / "unary.symbol") << artifacts.symbols;
        axiom::bytecode::write_file(artifacts.program, directory / "unary.axbin");
        auto source = directory / "main.ax";
        std::ofstream(source) << R"(
from local import unary;
func main:int() { return !41; }
)";
        auto imported = axiom::compile_file(source);
        require(std::get<std::int64_t>(axiom::VirtualMachine(imported, directory).call("main")) ==
                    42,
                "unary bitnot library import failed");
        std::filesystem::remove_all(directory);
        std::cout << "bitwise not tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\nArtifacts kept in " << directory << '\n';
        return 1;
    }
}
