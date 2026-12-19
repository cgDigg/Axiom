#include "axiom/language.hpp"
#include "axiom/aot.hpp"
#include "axiom/jit.hpp"
#include <chrono>
#include <cmath>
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
            "cannot start logical AOT test");
    auto waited = WaitForSingleObject(process.hProcess, 10000);
    if (waited != WAIT_OBJECT_0)
        TerminateProcess(process.hProcess, 1);
    DWORD code{};
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    require(waited == WAIT_OBJECT_0, "logical AOT test timed out");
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

void check(const std::string &source, int expected = 42, bool native_supported = true) {
    auto program = axiom::compile_source(source);
    axiom::bytecode::verify(program);
    auto decoded = axiom::bytecode::decode(axiom::bytecode::encode(program));
    require(std::get<std::int64_t>(axiom::VirtualMachine(decoded).call("main")) == expected,
            "logical operator VM result mismatch\n" + source);
    if (!native_supported) {
        try {
            (void)axiom::generate_aot(program);
        } catch (const axiom::SourceError &error) {
            require(error.message().find("call argument type does not match native signature") !=
                        std::string::npos,
                    error.message());
            return;
        }
        throw std::runtime_error("unsupported inherited native receiver must not fall back to VM");
    }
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
        require(execute(executable) == expected, "logical operator native result mismatch");
    }
}

void reject(const std::string &source, const std::string &message) {
    try {
        (void)axiom::compile_source(source);
    } catch (const axiom::SourceError &error) {
        require(error.message().find(message) != std::string::npos, error.message());
        return;
    }
    throw std::runtime_error("expected logical operator error: " + message);
}
} // namespace

int main(int argc, char **argv) {
    directory = std::filesystem::temp_directory_path() /
                ("axiom_logical_" +
                 std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        std::filesystem::create_directories(directory);
        if (argc >= 3)
            tools = axiom::AotToolchain{argv[1], argv[2], axiom::AotToolchainFlavor::system};
        const std::string signs = R"(
func positive:int(x:int){return +x;}
func negative:int(x:int){return -x;}
func floating:float(x:float){return -x;}
func main:int(){
    if floating(2.5)!=-2.5;{return 1;}
    return positive(40)-negative(2);
}
)";
        check(signs);
        auto sign_program = axiom::compile_source(signs);
        require(std::signbit(
                    std::get<double>(axiom::VirtualMachine(sign_program).call("floating", {0.0}))),
                "unary minus lost floating negative zero");
        require(std::get<std::int64_t>(
                    axiom::ExecutionEngine(axiom::compile_source(signs), directory).call("main")) ==
                    42,
                "unary signs JIT result mismatch");
        check(R"(
class Signed {
    value number:private int;
    func init:public void(x:int){member$number=x;}
    func +:public operator int(self){return member$number;}
    func -:public operator int(self){return 0-member$number;}
    func +:public operator int(self,other:int){return member$number+other;}
}
func main:int(){
    value x:Signed=Signed(20);
    return +x - -x + (x+2) - 20;
}
)");
        check(R"(
func +:operator int(x:int){return x*2;}
func -:operator int(x:int){return 0-x;}
func +:operator int(a:int,b:int){return a-b;}
func main:int(){return (+20)-(-2);}
)");
        check(R"(
func +:const operator int(x:int){return x*2;}
func signed:const int(x:int){return +x;}
func main:int(){return signed(21);}
)");
        reject("func main:int(){return +true;}", "sign operand");
        reject("func main:int(){return -\"text\";}", "sign operand");
        check(R"(
func -:operator auto(x:auto){return 0-x;}
func main:int(){return 40-(-2);}
)");
        check(R"(
func invert:int(x:byte){value result:int=-x;return result;}
func main:int(){
    value b:byte=2;
    value p:byte=+b;
    return 40-invert(p);
}
)");
        check(R"(
func +:inline operator int(x:int){return x*2;}
func main:int(){return +21;}
)");
        check(R"(
class Counter {
    value calls:public int=0;
    func init:public void(){return;}
}
func next:int(c:Counter){c.calls=c.calls+1;return 41;}
func main:int(){
    value c:Counter=Counter();
    value n:int=+next(c);
    return n+c.calls;
}
)");
        check(R"(
func main:int() {
    value flag:bool = true;
    if not flag;
    {
        return 1;
    }
    if not false and flag or false;
    {
        return 42;
    }
    return 0;
}
)");
        check(R"(
func and:operator int(left:int, right:int) {
    return left + right;
}
func or:operator int(left:int, right:int) {
    return left * right;
}
func not:operator int(value:int) {
    return value;
}
func main:int() {
    return (2 and 3) + (4 or 5) + not 17;
}
)");
        check(R"(
func ==:operator bool(left:bool, right:bool) {
    return true;
}
func main:int() {
    if not true;
    {
        return 1;
    }
    return 42;
}
)");
        check(R"(
class Flag {
    value value:private int;
    func init:public void(value:int) {
        member$value = argv$value;
    }
    func not:public operator bool(self) {
        return member$value == 0;
    }
    func and:public operator bool(self, right:int) {
        return member$value != 0 and right != 0;
    }
    func or:public operator bool(left:int, self) {
        return left != 0 or member$value != 0;
    }
}
func main:int() {
    value off:Flag = Flag(0);
    value on:Flag = Flag(1);
    if not off and not off and (on and 1) and (0 or on);
    {
        return 42;
    }
    return 0;
}
)");
        check(R"(
func not:const operator bool(value:auto<int>) {
    return value == 0;
}
func main:int() {
    if not 0 and not (1 == 0);
    {
        return 42;
    }
    return 0;
}
)");
        check(R"(
func not:const operator bool(value:auto<int>) {
    return value == 0;
}
func main:int() {
    compif not 0;
    {
        return 42;
    }
    else {
        return 0;
    }
}
)");
        check(R"(
func not:const operator bool(value:bool) {
    return value;
}
func probe:int(value:auto<int>) {
    compif not (Tyoe() == int);
    {
        return 42;
    }
    else {
        return 0;
    }
}
func main:int() {
    return probe(1);
}
)");
        check(R"(
namespace bits {
    func and:inline operator int(left:int, right:int) {
        return left + right;
    }
    func not:inline operator int(value:int) {
        return value + 1;
    }
}
func main:int() {
    return (20 and 20) + not 1;
}
)");
        check(R"(
class Base {
    value value:override int = 0;
    func init:public void() {
        return;
    }
    func not:override operator bool(self) {
        return member$value == 0;
    }
}
class Child {
    extends Base;
    func init:public void() {
        return;
    }
}
func main:int() {
    value item:Child = Child();
    if not item;
    {
        return 42;
    }
    return 0;
}
)",
              42, false);
        check(R"(
class Counter {
    value value:public int = 0;
    func init:public void() {
        return;
    }
}
func hit:bool(counter:Counter) {
    counter.value++;
    return true;
}
func main:int() {
    value count:Counter = Counter();
    value a:bool = false and hit(count);
    value b:bool = true or hit(count);
    if count.value == 0;
    {
        return 42;
    }
    return 0;
}
)");
        check(R"(
class Flag {
    func init:public void() {
        return;
    }
    func or:operator bool(left:int, self) {
        return left != 0;
    }
}
class Counter {
    value value:public int = 0;
    func init:public void() {
        return;
    }
}
func left:int(count:Counter) {
    count.value = count.value * 10 + 1;
    return 1;
}
func right:Flag(count:Counter) {
    count.value = count.value * 10 + 2;
    return Flag();
}
func main:int() {
    value count:Counter = Counter();
    value result:bool = left(count) or right(count);
    if result and count.value == 12;
    {
        return 42;
    }
    return 0;
}
)");
        reject("func not:int(x:int) { return x; } func main:int() { return 0; }",
               "operator marker");
        reject("func not:operator bool(x:int,y:int) { return true; } func main:int() { return 0; }",
               "exactly one");
        reject("func and:operator bool(x:int) { return true; } func main:int() { return 0; }",
               "exactly two");
        reject("func main:int() { value x:bool = not 1; return 0; }", "matching overload");
        reject(
            "class X { func init:void() { return; } func not:operator bool(self, x:int) { return true; } } func main:int() { return 0; }",
            "only self");
        reject(
            "class X { func init:void() { return; } func not:private operator bool(self) { return true; } } func main:int() { value x:X = X(); if not x; { return 1; } return 0; }",
            "private operator");
        reject(
            "class X { func init:void() { return; } func not:operator bool(self) { return true; } } func not:operator bool(x:X) { return false; } func main:int() { value x:X = X(); if not x; { return 1; } return 0; }",
            "ambiguous not");
        const std::string arrow = R"(
func ->:operator int(left:int,right:int){return left*2+right;}
func main:int(){return 1+2->1->2;}
)";
        check(arrow, 16);
        require(std::get<std::int64_t>(
                    axiom::ExecutionEngine(axiom::compile_source(arrow), directory).call("main")) ==
                    16,
                "arrow JIT result mismatch");
        check(R"(
class Receiver {
    value number:private int;
    func init:void(x:int){member$number=x;}
    func ->:public operator int(self,right:int){return member$number+right;}
}
func main:int(){value x:Receiver=Receiver(40);return x->2;}
)");
        check(R"(
class Receiver {
    value number:private int;
    func init:void(x:int){member$number=x;}
    func ->:public operator int(left:int,self){return left+member$number;}
}
func main:int(){value x:Receiver=Receiver(40);return 2->x;}
)");
        check(R"(
func ->:const operator int(left:int,right:int){return left+right;}
func main:int(){return 40->2;}
)");
        reject("func main:int(){return 1->2;}", "no matching operator overload for ->");
        reject("func ->:int(a:int,b:int){return a+b;} func main:int(){return 0;}",
               "operator marker");
        reject("func ->:operator int(a:int){return a;} func main:int(){return 0;}",
               "exactly two");
        // Binary library import must preserve unary arity and operator metadata.
        auto library = directory / "logic.ax";
        std::ofstream(library) << "export; func not:operator int(value:int) { return value + 1; }";
        auto artifacts = axiom::compile_library_file(library);
        require(artifacts.symbols.find("not|free_operator|") != std::string::npos,
                "unary operator metadata lost");
        std::ofstream(directory / "logic.symbol") << artifacts.symbols;
        axiom::bytecode::write_file(artifacts.program, directory / "logic.axbin");
        std::ofstream(directory / "main.ax")
            << "from local import logic; func main:int() { return not 41; }";
        auto imported = axiom::compile_file(directory / "main.ax");
        require(std::get<std::int64_t>(axiom::VirtualMachine(imported, directory).call("main")) ==
                    42,
                "binary unary operator import failed");
        std::ofstream(library) << "export; func +:operator int(value:int) { return value*2; }";
        artifacts = axiom::compile_library_file(library);
        std::ofstream(directory / "logic.symbol") << artifacts.symbols;
        axiom::bytecode::write_file(artifacts.program, directory / "logic.axbin");
        std::ofstream(directory / "main.ax")
            << "from local import logic; func main:int() { return +21; }";
        imported = axiom::compile_file(directory / "main.ax");
        require(std::get<std::int64_t>(axiom::VirtualMachine(imported, directory).call("main")) ==
                    42,
                "binary unary sign import failed");
        std::ofstream(library) << "export; func ->:operator int(a:int,b:int){return a+b;}";
        artifacts = axiom::compile_library_file(library);
        require(artifacts.symbols.find("->|free_operator|") != std::string::npos,
                "arrow operator metadata lost");
        std::ofstream(directory / "logic.symbol") << artifacts.symbols;
        axiom::bytecode::write_file(artifacts.program, directory / "logic.axbin");
        std::ofstream(directory / "main.ax")
            << "from local import logic; func main:int(){return 40->2;}";
        imported = axiom::compile_file(directory / "main.ax");
        require(std::get<std::int64_t>(axiom::VirtualMachine(imported, directory).call("main")) ==
                    42,
                "binary arrow operator import failed");
        std::filesystem::remove_all(directory);
        std::cout << "logical operator overload regression passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\nArtifacts kept in " << directory << '\n';
        return 1;
    }
}
