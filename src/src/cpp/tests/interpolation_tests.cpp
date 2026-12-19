#include "axiom/assembler.hpp"
#include "axiom/aot.hpp"
#include "axiom/language.hpp"
#include "axiom/jit.hpp"
#include <chrono>
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {
std::optional<axiom::AotToolchain> tools;
std::filesystem::path directory;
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
            "cannot start interpolation AOT test");
    const auto waited = WaitForSingleObject(process.hProcess, 10000);
    if (waited != WAIT_OBJECT_0)
        TerminateProcess(process.hProcess, 1);
    DWORD code{};
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    require(waited == WAIT_OBJECT_0, "interpolation AOT test timed out");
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

void native(const axiom::bytecode::Program &program, int expected) {
    for (const bool optimize : {false, true}) {
        const auto assembly_text = axiom::generate_aot(program, false, {}, optimize).assembly;
        require(!assembly_text.empty(), "empty AOT assembly");
        if (!tools)
            continue;
        const auto base = directory / ("case_" + std::to_string(test_index++));
        const auto binary = base.string() + ".axbin";
        const auto assembly =
            base.string() +
            std::string(axiom::assembly_file_extension(axiom::configured_assembly_syntax()));
        const auto object = base.string() + std::string(axiom::object_file_extension());
        const auto executable = base.string() + ".exe";
        axiom::bytecode::write_file(program, binary);
        axiom::build_aot(binary, assembly, object, executable, *tools, false, optimize);
        require(execute(executable) == expected, "interpolation native result mismatch");
    }
}

void run(const std::string &source, std::int64_t expected) {
    auto program = axiom::compile_source(source);
    program = axiom::bytecode::decode(axiom::bytecode::encode(program));
    program = axiom::bytecode::parse_assembly(axiom::bytecode::format_assembly(program));
    axiom::VirtualMachine vm(program);
    require(std::get<std::int64_t>(vm.call("main")) == expected, source);
    axiom::ExecutionEngine mixed(program, directory);
    require(std::get<std::int64_t>(mixed.call("main")) == expected,
            "interpolation mixed JIT result mismatch: " + source);
    if (source.find("catch") == std::string::npos)
        native(program, static_cast<int>(expected));
}

void rejects(const std::string &source) {
    try {
        (void)axiom::compile_source(source);
    } catch (const axiom::SourceError &) {
        return;
    }
    throw std::runtime_error("accepted invalid interpolation program: " + source);
}
} // namespace

int main(int argc, char **argv) {
    directory = std::filesystem::temp_directory_path() /
                ("axiom-interpolation-" +
                 std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(directory);
    if (argc == 3)
        tools = axiom::AotToolchain{argv[1], argv[2], axiom::AotToolchainFlavor::system};
    try {
        std::array<std::string, 4> modifiers{"const", "inline", "public", "str"};
        std::sort(modifiers.begin(), modifiers.end());
        do {
            std::string signature;
            for (const auto &modifier : modifiers)
                signature += modifier + " ";
            const auto source = "func digit:" + signature + "(){return \"0123456789\";}";
            auto ast = axiom::Parser(axiom::Lexer(source).scan()).parse();
            const auto &function = ast.functions.at(0);
            require(function.const_function && function.inline_function &&
                        function.visibility == axiom::Visibility::public_access &&
                        function.result == axiom::Type::string,
                    "function modifier order changed semantics: " + signature);
            auto program = axiom::compile_source(
                source + "func main:int(){if digit()==\"0123456789\";{return 42;}return 0;}");
            require(std::get<std::int64_t>(axiom::VirtualMachine(program).call("main")) == 42,
                    "permuted const/inline function failed");
        } while (std::next_permutation(modifiers.begin(), modifiers.end()));
        std::array<std::string, 5> static_modifiers{"const", "inline", "public", "static",
                                                    "type$int"};
        std::sort(static_modifiers.begin(), static_modifiers.end());
        do {
            std::string signature;
            for (const auto &modifier : static_modifiers)
                signature += modifier + " ";
            auto ast =
                axiom::Parser(
                    axiom::Lexer("class Ops{func get:" + signature + "(){return 42;}}").scan())
                    .parse();
            const auto &function = ast.spaces.at(0).methods.at(0);
            require(function.const_function && function.inline_function &&
                        function.visibility == axiom::Visibility::static_access &&
                        function.result == axiom::Type::integer,
                    "static function modifier order changed semantics");
        } while (std::next_permutation(static_modifiers.begin(), static_modifiers.end()));
        run(R"ax(func digit:const public inline str(){return "0123456789";}func main:int(){if $"{digit()}"=="0123456789";{return 42;}return 0;})ax",
            42);
        run(R"ax(class Ops{func get:type$int public static inline const(){return 42;}}func main:int(){return Ops::get();})ax",
            42);
        run(R"ax(func add:int inline public(a:int,b:int){return a+b;}func main:int(){return add(20,22);})ax",
            42);
        rejects("func bad:int public private(){return 0;}func main:int(){return 0;}");
        rejects("func bad:int public public(){return 0;}func main:int(){return 0;}");
        rejects("func bad:int const const(){return 0;}func main:int(){return 0;}");
        rejects("func bad:int inline inline(){return 0;}func main:int(){return 0;}");
        rejects("func bad:int static static(){return 0;}func main:int(){return 0;}");
        rejects("func bad:int static private(){return 0;}func main:int(){return 0;}");
        rejects("func bad:int str public(){return 0;}func main:int(){return 0;}");
        rejects("func bad:public inline(){return 0;}func main:int(){return 0;}");
        run(R"ax(func show:str(x:int){return $"answer={x+2}";}func main:int(){if show(40)=="answer=42";{return 42;}return 0;})ax",
            42);
        run(R"ax(func main:int(){value a:int=42;value b:float=3.5;value c:bool=true;value d:byte=65;value e:str="ok";if $"{a}/{b}/{c}/{d}/{e}"=="42/3.500000/true/65/ok";{return 42;}return 0;})ax",
            42);
        run(R"ax(import std;func main:int(){value a:string="ok"S;value n:int=42;value b:string=$"{a}-{n}"S;if b=="ok-42"S;{return 42;}return 0;})ax",
            42);
        run(R"ax(func main:int(){value x:int=42;if $"{{{x}}}"=="{42}" and $""=="" and $"plain"s=="plain";{return 42;}return 0;})ax",
            42);
        run(R"ax(func main:int(){value x:int=42;if $"outer {$"inner {x}"}"=="outer inner 42";{return 42;}return 0;})ax",
            42);
        run(R"ax(func echo:str(a:str){return a;}func main:int(){if $"x{echo("}")}y"=="x}y";{return 42;}return 0;})ax",
            42);
        run(R"ax(func main:int(){value x:int=42;if $"你好{x}\n\t\"\\"=="你好42\n\t\"\\";{return 42;}return 0;})ax",
            42);
        run(R"ax(class Counter{value n:public int=0;func init:public void(){}func next:public int(){self.n=self.n+1;return self.n;}}func main:int(){value c:Counter=Counter();if $"{c.next()}/{c.next()}"=="1/2" and c.n==2;{return 42;}return 0;})ax",
            42);
        run(R"ax(func show:const str(x:int){return $"value={x}";}func main:int(){if show(42)=="value=42";{return 42;}return 0;})ax",
            42);
        run(R"ax(value text:const str=$"value={40+2}";func main:int(){if text=="value=42";{return 42;}return 0;})ax",
            42);
        run(R"ax(func show:str(x:auto){return $"value={x}";}func main:int(){if show(42)=="value=42";{return 42;}return 0;})ax",
            42);
        run(R"ax(func main:int(){value x:int?=None;try{value text:str=$"{x}";}catch(NullReferenceException){return 42;}return 0;})ax",
            42);
        run(R"ax(func main:int(){value x:int?=42;if $"{x}"=="42";{return 42;}return 0;})ax", 42);
        run("func main:int(){value x:int=42;if $\"{x # ignored }\n}\"==\"42\";{return 42;}return 0;}",
            42);
        run(R"ax(func main:int(){if "{no_interpolation}"=="{no_interpolation}";{return 42;}return 0;})ax",
            42);
        rejects(R"ax(func main:int(){value x:str=$"{}";return 0;})ax");
        rejects(R"ax(func main:int(){value x:str=$"{   }";return 0;})ax");
        rejects(R"ax(func main:int(){value x:str=$"oops}";return 0;})ax");
        rejects(R"ax(func main:int(){value x:str=$"{42";return 0;})ax");
        rejects(R"ax(func main:int(){value x:str=$"{missing}";return 0;})ax");
        rejects(R"ax(func main:int(){value x:str=$"{None}";return 0;})ax");
        rejects(
            R"ax(import cpp;func main:int(){value a:List<int>=List<int>();value x:str=$"{a}";return 0;})ax");
        rejects(R"ax(func main:int(){value x:str=$"{"x",1}";return 0;})ax");
        rejects(R"ax(func main:int(){value x:int=$"{42}";return x;})ax");
        std::string oversized(513, 'x');
        run("func main:int(){value x:str=$\"" + oversized +
                "\";if x.size()==513;{return 42;}return 0;}",
            42);
        const std::string invalid_line = "    value text:str=$\"prefix{missing}\";";
        bool located{};
        try {
            (void)axiom::compile_source("func main:int(){\n" + invalid_line + "\nreturn 0;}");
        } catch (const axiom::SourceError &error) {
            located = error.line() == 2 && error.column() == invalid_line.find("missing") + 1;
        }
        require(located, "interpolation diagnostic lost original expression location");
        std::string nested = "42";
        for (unsigned index = 0; index < 70; ++index)
            nested = "$\"{" + nested + "}\"";
        rejects("func main:int(){value text:str=" + nested + ";return 0;}");
        const std::string part(300, 'x');
        run("func main:int(){value a:str=\"" + part + "\";value b:str=\"" + part +
                "\";value text:str=$\"{a}{b}\";if text.size()==600;{return 42;}return 0;}",
            42);
        std::filesystem::remove_all(directory);
        std::cout << "string interpolation regressions passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
