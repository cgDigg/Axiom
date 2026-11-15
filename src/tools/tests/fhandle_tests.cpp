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
            "cannot start fhandle AOT test");
    auto waited = WaitForSingleObject(process.hProcess, 10000);
    if (waited != WAIT_OBJECT_0)
        TerminateProcess(process.hProcess, 1);
    DWORD code{};
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    require(waited == WAIT_OBJECT_0, "fhandle AOT test timed out");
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
    require(program.minor == 4, "fhandle bytecode version was downgraded by optimizer");
    axiom::bytecode::verify(program);
    auto decoded = axiom::bytecode::decode(axiom::bytecode::encode(program));
    require(std::get<std::int64_t>(axiom::VirtualMachine(decoded).call("main")) == expected,
            "fhandle VM result mismatch\n" + source);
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
        require(execute(executable) == expected, "fhandle native result mismatch");
    }
}

void reject(const std::string &source, const std::string &message) {
    try {
        (void)axiom::compile_source(source);
    } catch (const axiom::SourceError &error) {
        require(error.message().find(message) != std::string::npos, error.message());
        return;
    }
    throw std::runtime_error("expected fhandle error: " + message);
}
} // namespace

int main(int argc, char **argv) {
    directory = std::filesystem::temp_directory_path() /
                ("axiom_fhandle_" +
                 std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(directory);
    if (argc == 3)
        tools = axiom::AotToolchain{argv[1], argv[2], axiom::AotToolchainFlavor::system};
    try {
        check(R"(
func first:int(x:int) { return x + 1; }
func second:int(x:int) { return x + 2; }
func main:int() {
    value callback:fhandle<int,int> = ::first;
    value a:int = callback.call(20);
    callback = ::second;
    return a + callback.call(19);
}
)");
        check(R"(
func answer:int() { return 42; }
func invoke:int(fn:fhandle<int>) { return fn.call(); }
func select:fhandle<int>() { return ::answer; }
func main:int() {
    value callback:fhandle<int> = select();
    return invoke(callback);
}
)");
        check(R"(
namespace sample {
    func calc:int(x:int) { return x + 1; }
    func calc:float(x:float) { return x + 2.0; }
}
func main:int() {
    value callback:fhandle<int,int> = ::sample::calc;
    return callback.call(41);
}
)");
        check(R"(
class Ops {
    func calc:static int(x:int) { return x + 1; }
}
class Holder {
    value fn:public fhandle<int,int>;
    func init:void(callback:fhandle<int,int>) {
        member$fn = callback;
    }
    func run:int(x:int) { return member$fn.call(x); }
}
func main:int() {
    value callback:fhandle<int,int> = ::Ops::calc;
    value box:Holder = Holder(callback);
    return box.run(41);
}
)");
        check(R"(
func calc:float(x:float) { return x + 1.0; }
func check:bool(x:bool) { return not x; }
func noop:void(x:int) { return; }
func main:int() {
    value f:fhandle<float,float> = ::calc;
    value b:fhandle<bool,bool> = ::check;
    value v:fhandle<void,int> = ::noop;
    v.call(1);
    if f.call(41.0) == 42.0 and b.call(false); { return 42; }
    return 0;
}
)");
        check(R"(
func sum:int(a:int,b:int,c:int,d:int,e:int,f:int,g:int,h:int) {
    return a+b+c+d+e+f+g+h;
}
func main:int() {
    value fn:fhandle<int,int,int,int,int,int,int,int,int> = ::sum;
    return fn.call(1,2,3,4,5,6,7,14);
}
)");
        reject(
            "func f:int(x:int) { return x; } func main:int() { value p:fhandle<int> = ::f; return 0; }",
            "no matching function address");
        reject(
            "func f:int(x:int) { return x; } func main:int() { value p:fhandle<int,int> = ::f; return p.call(); }",
            "argument count mismatch");
        reject(
            "func f:int(x:int) { return x; } func main:int() { value p:fhandle<int,int> = ::f; return p.call(true); }",
            "argument type mismatch");
        reject("func main:int() { value p:fhandle<int>; return p.call(); }", "uninitialized");
        reject("func main:int() { value p:fhandle<int> = ::missing; return 0; }",
               "no matching function address");
        reject("func main:int() { value p:fhandle<int,void>; return 0; }", "non-void");
        reject("func main:int() { value p:fhandle; return 0; }", "expected '<'");
        check(R"(
func one:int() { return 21; }
func two:int() { return 42; }
func choose:int(flag:bool) {
    value pointer:fhandle<int> = ::one;
    if flag; { pointer = ::two; }
    return pointer.call();
}
func main:int() { return choose(true); }
)");
        check(R"(
func answer:int() { return 42; }
func answer:bool(x:bool) { return x; }
func invoke:int(fn:fhandle<int>) { return fn.call(); }
func main:int() { return invoke(::answer); }
)");
        check(R"(
import cpp;
func first:int(x:int) { return x+1; }
func second:int(x:int) { return x+2; }
func main:int() {
    value functions:List<fhandle<int,int>>;
    value a:fhandle<int,int> = ::first;
    value b:fhandle<int,int> = ::second;
    functions.new(a);
    functions.new(b);
    value fn:fhandle<int,int> = functions[1];
    return fn.call(40);
}
)");
        check(R"(
import cpp;
func main:int() {
    value fn:fhandle<int,int> = ::cpp::abs;
    return fn.call(-42);
}
)");
        check(R"(
func answer:int() { return 42; }
func invoke:int(fn:fhandle<int>) { return fn.call(); }
func main:int() {
    value pointer:fhandle<int,fhandle<int>> = ::invoke;
    value answer_pointer:fhandle<int> = ::answer;
    return pointer.call(answer_pointer);
}
)");
        reject(
            "func f:int() { return 42; } func main:int() { value p:const fhandle<int> = ::f; p = ::f; return 0; }",
            "cannot assign const");
        reject("func main:int() { value p:fhandle<int,List<auto>>; return 0; }", "concrete");
        check(R"(
class qItem {
    value n:public int;
    func init:void(n:int) { member$n = n; }
}
func pick:int(x:qItem) { return x.n; }
func main:int() {
    value fn:fhandle<int,qItem> = ::pick;
    value item:qItem = qItem(42);
    return fn.call(item);
}
)");
        reject(
            "func f:int() { return 42; } func g:bool() { return true; } func main:int() { value p:fhandle<int> = ::f; p = ::g; return 0; }",
            "no matching function address");
        reject(
            "func run:const int(fn:fhandle<int>) { return fn.call(); } func main:int() { return 0; }",
            "only call const");
        auto malformed = axiom::compile_source(R"(
func f:int() { return 42; }
func main:int() {
    value fn:fhandle<int> = ::f;
    return fn.call();
}
)");
        auto old_version = malformed;
        old_version.minor = 3;
        bool rejected_version{};
        try {
            (void)axiom::bytecode::encode(old_version);
        } catch (const axiom::bytecode::FormatError &) {
            rejected_version = true;
        }
        require(rejected_version, "fhandle incorrectly accepted in AXBIN 1.3");
        for (auto &instruction : malformed.code) {
            if (instruction.opcode == axiom::bytecode::OpCode::function_ref) {
                instruction.opcode = axiom::bytecode::OpCode::constant;
                instruction.a = static_cast<std::uint32_t>(malformed.constants.size());
                malformed.constants.emplace_back(std::int64_t{0});
            }
        }
        bool rejected_pointer{};
        try {
            (void)axiom::VirtualMachine(malformed).call("main");
        } catch (const axiom::SourceError &error) {
            rejected_pointer = error.message().find("invalid fhandle") != std::string::npos;
        }
        require(rejected_pointer, "VM accepted integer as a function pointer");
        bool rejected_native{};
        try {
            (void)axiom::generate_aot(malformed);
        } catch (const axiom::SourceError &error) {
            rejected_native = error.message().find("requires fhandle") != std::string::npos;
        }
        require(rejected_native, "native backend accepted integer as a function pointer");
        auto library = directory / "callbacks.ax";
        std::ofstream(library) << R"(
export;
func answer:int(x:int) { return x + 1; }
func invoke:int(fn:fhandle<int,int>, x:int) { return fn.call(x); }
)";
        auto artifacts = axiom::compile_library_file(library);
        std::ofstream(directory / "callbacks.symbol") << artifacts.symbols;
        axiom::bytecode::write_file(artifacts.program, directory / "callbacks.axbin");
        auto main_file = directory / "main.ax";
        std::ofstream(main_file) << R"(
from local import callbacks;
func main:int() {
    value pointer:fhandle<int,int> = ::answer;
    return invoke(pointer,41);
}
)";
        auto imported = axiom::compile_file(main_file);
        require(std::get<std::int64_t>(axiom::VirtualMachine(imported, directory).call("main")) ==
                    42,
                "binary library fhandle relocation failed");
        if (tools) {
            auto binary = directory / "import.axbin";
            axiom::bytecode::write_file(imported, binary);
            auto assembly = directory / ("import" + std::string(axiom::assembly_file_extension(
                                                        axiom::configured_assembly_syntax())));
            auto object = directory / ("import" + std::string(axiom::object_file_extension()));
            auto executable = directory / "import.exe";
            axiom::build_aot(binary, assembly, object, executable, *tools);
            require(execute(executable) == 42, "binary library native fhandle failed");
        }
        std::filesystem::remove_all(directory);
        std::cout << "fhandle regression passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\nArtifacts kept in " << directory << '\n';
        return 1;
    }
}
