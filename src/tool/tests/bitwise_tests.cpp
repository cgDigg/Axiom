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
    require(created != FALSE, "cannot start bitwise AOT test");
    auto waited = WaitForSingleObject(process.hProcess, 10000);
    if (waited != WAIT_OBJECT_0)
        TerminateProcess(process.hProcess, 1);
    DWORD code{};
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    require(waited == WAIT_OBJECT_0, "bitwise AOT test timed out");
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
            "bitwise VM result mismatch\n" + source);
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
        require(execute(executable) == expected, "bitwise native result mismatch");
    }
}

void reject(const std::string &source, const std::string &message) {
    try {
        (void)axiom::compile_source(source);
    } catch (const axiom::SourceError &error) {
        require(error.message().find(message) != std::string::npos, error.message());
        return;
    }
    throw std::runtime_error("expected bitwise error: " + message);
}
} // namespace

int main(int argc, char **argv) {
    directory = std::filesystem::temp_directory_path() /
                ("axiom_bitwise_" +
                 std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(directory);
    if (argc == 3)
        tools = axiom::AotToolchain{argv[1], argv[2], axiom::AotToolchainFlavor::system};
    try {
        check(R"(
func main:int() {
    return (14 & 11) + (14 | 11) + (14 ^ 11) + 12;
}
)");
        check(R"(
func mix:int(a:int,b:int) {
    value x:int = a & b;
    value y:int = a | b;
    value z:int = a ^ b;
    return x+y+z+12;
}
func main:int() { return mix(14,11); }
)");
        check(R"(
func mix:int(a:int,b:int) { return (a & b) | (a ^ b); }
func main:int() { return mix(14,11); }
)",
              15);
        check(R"(
import std;
func byte_mix:byte(a:byte,b:byte) { return a ^ b; }
func mixed:int(a:int,b:byte) { return a & b; }
func main:int() {
    value a:byte = oiput::int_byte(255);
    value b:byte = oiput::int_byte(213);
    value x:byte = byte_mix(a,b);
    if mixed(42,a)==42; { return oiput::byte_int(x); }
    return 0;
}
)");
        check(R"(
func test:int(a:int,b:int,c:int) {
    if (a & 255)==255 and (b | 3)==-4294967293 and (c ^ c)==0; { return 42; }
    return 0;
}
func main:int() { return test(-1,-4294967296,4294967296); }
)");
        check(R"(
func main:int() {
    if (1 | 2 ^ 3 & 1)==0 and (2 + 3 & 6)==4 and (8 ^ 3 ^ 1)==10; {
        return 42;
    }
    return 0;
}
)");
        check(R"(
func mask:const int(x:int) { return x & 255; }
func main:int() {
    compif ((15 & 7)==7); { return mask(298); }
    else { return 0; }
}
)");
        check(R"(
func ^:const operator int(a:auto<int>,b:auto<int>) { return a+b; }
func main:int() {
    compif ((20 ^ 22)==42); { return 42; }
    else { return 0; }
}
)");
        check(R"(
func &:inline operator int(a:int,b:int) { return a+b; }
func main:int() { return 20 & 22; }
)");
        check(R"(
class Mask {
    value n:private int;
    func init:void(n:int) { member$n=n; }
    func &:public operator int(self,b:int) { return member$n & b; }
}
func main:int() {
    value mask:Mask = Mask(255);
    return mask & 42;
}
)");
        check(R"(
class Count {
    value n:public int;
    func init:void() { member$n=0; }
    func hit:int(digit:int) {
        member$n=member$n*10+digit;
        return digit;
    }
}
class Mask {
    value n:private int;
    func init:void(n:int) { member$n=n; }
    func ^:public operator int(a:int,self) { return a ^ member$n; }
}
func left:int(c:Count) { return c.hit(1); }
func right:Mask(c:Count) {
    c.hit(2);
    return Mask(0);
}
func main:int() {
    value count:Count = Count();
    value result:int = left(count) ^ right(count);
    return result+count.n+29;
}
)");
        check(R"(
class Count {
    value n:public int;
    func init:void() { member$n=0; }
    func zero:int() {
        member$n++;
        return 0;
    }
}
func main:int() {
    value c:Count = Count();
    value result:int = c.zero() & c.zero();
    return c.n+result+40;
}
)");
        check(R"(
func &:operator bool(a:bool,b:bool) { return a or b; }
func main:int() {
    if true & false; { return 42; }
    return 0;
}
)");
        check(R"(
func square:int(x:int) { return x*x; }
func main:int() {
    if square(2)*3==12 and square(2)+3*4==16 and square(2+3*4)==196 and
       20-3-2==15 and 24/3/2==4.0 and (6&3)==2 and (1|2&4)==0; {
        return 42;
    }
    return 0;
}
)");
        check(R"(
func main:int() {
    if not 6&3==0 and not false and true; { return 42; }
    return 0;
}
)");
        check(R"(
func main:int() {
    if (true or false and false)==false and not (true and false); { return 42; }
    return 0;
}
)");
        auto slots = axiom::compile_source(R"(
func operate:int(a:int,b:int) {
    value x:int=a&b;
    value y:int=a|b;
    value z:int=a^b;
    return x+y+z;
}
func main:int() { return operate(14,11); }
)");
        for (auto operation : {axiom::bytecode::OpCode::LBITAND, axiom::bytecode::OpCode::LBITOR,
                               axiom::bytecode::OpCode::LBITXOR}) {
            require(std::any_of(slots.code.begin(), slots.code.end(),
                                [&](const auto &instruction) {
                                    return instruction.opcode == operation;
                                }),
                    "missing optimized local bitwise opcode");
        }
        auto bad_slot = slots;
        for (auto &instruction : bad_slot.code)
            if (instruction.opcode == axiom::bytecode::OpCode::LBITAND) {
                instruction.a = 16;
                break;
            }
        bool rejected_slot{};
        try {
            axiom::bytecode::verify(bad_slot);
        } catch (const axiom::bytecode::FormatError &) {
            rejected_slot = true;
        }
        require(rejected_slot, "bitwise accepted local slot 16");
        reject("func main:int() { return 1 & 1.5; }", "bitwise operands");
        reject("func main:int() { return true | false; }", "bitwise operands");
        reject("func main:int() { return \"a\" ^ \"b\"; }", "bitwise operands");
        reject("func &:int(a:int,b:int) { return a; } func main:int() { return 0; }",
               "operator marker");
        reject("func bad:const int() { return 4294967296 | 1; } func main:int() { return bad(); }",
               "const");
        auto runtime = axiom::compile_source(R"(
func mask:int(a:int,b:int) { return a | b; }
func main:int() { return mask(4294967296,1); }
)");
        bool overflow{};
        try {
            (void)axiom::VirtualMachine(runtime).call("main");
        } catch (const axiom::SourceError &error) {
            overflow = error.message().find("range") != std::string::npos;
        }
        require(overflow, "bitwise overflow must not wrap");
        require(runtime.minor == 5, "dynamic bitwise bytecode must require AXBIN 1.5");
        auto outdated = runtime;
        outdated.minor = 4;
        bool rejected_version{};
        try {
            (void)axiom::bytecode::encode(outdated);
        } catch (const axiom::bytecode::FormatError &) {
            rejected_version = true;
        }
        require(rejected_version, "bitwise accepted in old bytecode version");
        if (tools) {
            auto binary = directory / "overflow.axbin";
            axiom::bytecode::write_file(runtime, binary);
            auto assembly = directory / ("overflow" + std::string(axiom::assembly_file_extension(
                                                          axiom::configured_assembly_syntax())));
            auto object = directory / ("overflow" + std::string(axiom::object_file_extension()));
            auto executable = directory / "overflow.exe";
            axiom::build_aot(binary, assembly, object, executable, *tools);
            require(execute(executable) < 0, "native overflow must trap");
        }
        auto library = directory / "bitlib.ax";
        std::ofstream(library) << R"(
export;
func |:operator int(a:int,b:int) { return a+b; }
class Mask {
    value n:private int;
    func init:public void(n:int) { member$n=n; }
    func |:public operator int(self,b:int) { return member$n+b; }
}
)";
        auto artifacts = axiom::compile_library_file(library);
        require(artifacts.symbols.find("%7C|free_operator|") != std::string::npos,
                "pipe symbol field is not escaped");
        require(artifacts.symbols.find("Mask.%7C|operator_left|") != std::string::npos,
                "member pipe field is not escaped");
        std::ofstream(directory / "bitlib.symbol") << artifacts.symbols;
        axiom::bytecode::write_file(artifacts.program, directory / "bitlib.axbin");
        auto main_file = directory / "main.ax";
        std::ofstream(main_file) << R"(
from local import bitlib;
func main:int() {
    value object:Mask=Mask(20);
    if (20|22)==42 and (object|22)==42; { return 42; }
    return 0;
}
)";
        auto imported = axiom::compile_file(main_file);
        require(std::get<std::int64_t>(axiom::VirtualMachine(imported, directory).call("main")) ==
                    42,
                "pipe operator binary library import failed");
        if (tools) {
            auto binary = directory / "import.axbin";
            axiom::bytecode::write_file(imported, binary);
            auto assembly = directory / ("import" + std::string(axiom::assembly_file_extension(
                                                        axiom::configured_assembly_syntax())));
            auto object = directory / ("import" + std::string(axiom::object_file_extension()));
            auto executable = directory / "import.exe";
            axiom::build_aot(binary, assembly, object, executable, *tools);
            require(execute(executable) == 42, "native pipe library import failed");
            auto lib_assembly = directory / ("bitlib" + std::string(axiom::assembly_file_extension(
                                                            axiom::configured_assembly_syntax())));
            axiom::generate_aot_file(directory / "bitlib.axbin", lib_assembly, true);
            auto lib_object = directory / ("bitlib" + std::string(axiom::object_file_extension()));
#ifdef _WIN32
            auto lib_file = directory / "bitlib.dll";
#elif defined(__APPLE__)
            auto lib_file = directory / "libbitlib.dylib";
#else
            auto lib_file = directory / "libbitlib.so";
#endif
            axiom::run_aot_toolchain(lib_assembly, lib_object, lib_file, *tools, true);
            using Binary = std::int64_t (*)(std::int64_t, std::int64_t);
#ifdef _WIN32
            auto handle = LoadLibraryW(lib_file.c_str());
            require(handle != nullptr, "cannot load bitwise native library");
            auto function = reinterpret_cast<Binary>(GetProcAddress(handle, "_F|iii"));
#else
            auto handle = dlopen(lib_file.c_str(), RTLD_NOW | RTLD_LOCAL);
            require(handle != nullptr, "cannot load bitwise native library");
            auto function = reinterpret_cast<Binary>(dlsym(handle, "_F|iii"));
#endif
            const auto result = function ? function(20, 22) : 0;
#ifdef _WIN32
            FreeLibrary(handle);
#else
            dlclose(handle);
#endif
            require(function && result == 42, "native pipe export was renamed or not callable");
        }
        std::filesystem::remove_all(directory);
        std::cout << "bitwise tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\nArtifacts kept in " << directory << '\n';
        return 1;
    }
}
