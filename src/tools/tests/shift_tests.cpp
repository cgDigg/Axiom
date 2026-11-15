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
    require(created != FALSE, "cannot start shift AOT test");
    auto waited = WaitForSingleObject(process.hProcess, 10000);
    if (waited != WAIT_OBJECT_0)
        TerminateProcess(process.hProcess, 1);
    DWORD code{};
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    require(waited == WAIT_OBJECT_0, "shift AOT test timed out");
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
            "shift VM result mismatch\n" + source);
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
        require(execute(executable) == expected, "shift native result mismatch");
    }
}

void reject(const std::string &source, const std::string &message) {
    try {
        (void)axiom::compile_source(source);
    } catch (const axiom::SourceError &error) {
        require(error.message().find(message) != std::string::npos, error.message());
        return;
    }
    throw std::runtime_error("expected shift error: " + message);
}
} // namespace

int main(int argc, char **argv) {
    directory = std::filesystem::temp_directory_path() /
                ("axiom_shift_" +
                 std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(directory);
    if (argc == 3)
        tools = axiom::AotToolchain{argv[1], argv[2], axiom::AotToolchainFlavor::system};
    try {
        check(R"(
func left:int(a:int,n:int) {
    value result:int=a<<n;
    return result;
}
func right:int(a:int,n:int) { return a>>n; }
func main:int() {
    return left(10,2)+right(8,2);
}
)");
        check(R"(
import std;
func move:byte(a:byte,n:int) {
    value result:byte=a<<n;
    return result;
}
func main:int() {
    value a:byte=ioput::int_byte(129);
    if ioput::byte_int(move(a,1))==2 and ioput::byte_int(a>>7)==1; { return 42; }
    return 0;
}
)");
        check(R"(
func move:bool(a:bool,n:int) {
    value result:bool=a<<n;
    return result;
}
func main:int() {
    if move(true,1) and move(true,7) and not move(true,8) and not (true>>1); { return 42; }
    return 0;
}
)");
        check(R"(
import std;
func left:float(a:float,n:int) {
    value result:float=a<<n;
    return result;
}
func right:float(a:float,n:int) { return a>>n; }
func main:int() {
    value a:List<byte>=object::float_bytes(left(1.0,1));
    value b:List<byte>=object::float_bytes(right(1.0,1));
    if ioput::byte_int(a[6])==224 and ioput::byte_int(a[7])==127 and
       ioput::byte_int(b[6])==248 and ioput::byte_int(b[7])==31; { return 42; }
    return 0;
}
)");
        check(R"(
import std;
func left:str(a:str,n:int) {
    value result:str=a<<n;
    return result;
}
func right:str(a:str,n:int) { return a>>n; }
func main:int() {
    value a:List<byte>=object::str_bytes(left("ABC",8));
    value b:List<byte>=object::str_bytes(right("ABC",8));
    if a.size()==512 and b.size()==512 and ioput::byte_int(a[0])==66 and
       ioput::byte_int(a[1])==67 and ioput::byte_int(a[511])==0 and
       ioput::byte_int(b[0])==0 and ioput::byte_int(b[1])==65; { return 42; }
    return 0;
}
)");
        check(R"(
import std;
func right:str(a:str,n:int) { return a>>n; }
func main:int() {
    value data:List<byte>=object::str_bytes(right("ABC",1));
    if ioput::byte_int(data[0])==32 and ioput::byte_int(data[1])==161 and
       ioput::byte_int(data[2])==33 and ioput::byte_int(data[3])==128; { return 42; }
    return 0;
}
)");
        check(R"(
func move:int(a:int,n:int) { return a<<n; }
func main:int() {
    if move(1,64)==0 and move(1,65)==0 and move(1,4294967296)==0; { return 42; }
    return 0;
}
)");
        check(R"(
func main:int() {
    if 1+2<<3==24 and 8>>1<<1==8 and 1|2<<1==6; { return 42; }
    return 0;
}
)");
        check(R"(
func move:const int(n:int) { return n<<1; }
func main:int() {
    compif (1<<65)==0; { return move(21); }
    else { return 0; }
}
)");
        check(R"(
func <<:const operator int(a:auto<int>,b:int) { return a+b; }
func main:int() { return 20<<22; }
)");
        check(R"(
class Mask {
    value n:private int;
    func init:void(n:int) { member$n=n; }
    func >>:public operator int(self,n:int) { return member$n+n; }
}
func main:int() {
    value mask:Mask=Mask(40);
    return mask>>2;
}
)");
        reject("func main:int() { return 1<<-1; }", "negative");
        reject("func main:int() { return 1<<1.0; }", "count must");
        std::vector<axiom::SourceWarning> warnings;
        auto warning_program = axiom::compile_source(R"(
func main:int() {
    value n:const int=64+1;
    value a:int=1<<n;
    value b:bool=true<<9;
    value c:float=1.0>>65;
    value d:str="x"<<4097;
    return a;
}
)",
                                                     &warnings);
        require(warnings.size() == 4, "wrong shift warning count");
        for (const auto &warning : warnings) {
            require(warning.line > 0 && warning.column > 0, "warning source location lost");
            const auto diagnostic =
                axiom::format_source_warning("func main:int(){return 1<<65;}", warning, "test.ax");
            require(diagnostic.find("warning:") != std::string::npos, "warning severity lost");
        }
        require(std::get<std::int64_t>(axiom::VirtualMachine(warning_program).call("main")) == 0,
                "warning must not reject valid compilation");
        warnings.clear();
        (void)axiom::compile_source("func main:int() { value n:int=65; return 1<<n; }", &warnings);
        require(warnings.size() == 1, "straight-line known count warning is missing");
        warnings.clear();
        (void)axiom::compile_source(
            "func f:int(flag:bool) { value n:int=1; if flag; { n=65; } return 1<<n; } func main:int() { return f(false); }",
            &warnings);
        require(warnings.empty(), "branch-dependent count incorrectly treated as constant");
        warnings.clear();
        (void)axiom::compile_source(R"(
class Counter {
    value n:public int;
    func init:void(){member$n=65;}
    func clear:void(){member$n=1;}
}
func main:int(){
    value counter:Counter=Counter();
    counter.clear();
    return 1<<counter.n;
}
)",
                                    &warnings);
        require(warnings.empty(), "mutable object state incorrectly cached for shift warning");
        warnings.clear();
        (void)axiom::compile_source("func main:int() { return 1<<64; }", &warnings);
        require(warnings.empty(), "equal width must not warn when policy is strictly greater");
        warnings.clear();
        (void)axiom::compile_source(R"(
func move:auto(a:auto<int,bool,str>) { return a<<65; }
func main:int() {
    value x:int=move(1);
    value y:bool=move(true);
    value z:str=move("x");
    return x;
}
)",
                                    &warnings);
        require(warnings.size() == 2,
                "generic warning should follow concrete width and avoid duplicates");
        auto program = axiom::compile_source(R"(
func f:int(a:int,n:int) {
    value result:int=a<<n;
    return result;
}
func main:int(){return f(21,1);}
)");
        require(program.minor == 7, "dynamic shift bytecode did not require 1.7");
        auto old = program;
        old.minor = 6;
        bool invalid{};
        try {
            (void)axiom::bytecode::encode(old);
        } catch (const axiom::bytecode::FormatError &) {
            invalid = true;
        }
        require(invalid, "shift accepted in old bytecode version");
        require(std::any_of(program.code.begin(), program.code.end(),
                            [](const auto &op) {
                                return op.opcode == axiom::bytecode::OpCode::LSHL;
                            }),
                "16-slot shift was not generated");
        warnings.clear();
        auto file = directory / "warning.ax";
        std::ofstream(file) << "func main:int() { return 1<<65; }";
        (void)axiom::compile_file(file, {}, &warnings);
        require(warnings.size() == 1 && !warnings[0].path.empty(), "file warning lost its origin");
        const auto formatted = axiom::format_source_warning("func main:int() { return 1<<65; }",
                                                            warnings[0], file.string());
        require(formatted.find("^^") != std::string::npos,
                "warning caret did not cover two-character operator");
        std::filesystem::remove_all(directory);
        std::cout << "shift tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\nArtifacts kept in " << directory << '\n';
        return 1;
    }
}
