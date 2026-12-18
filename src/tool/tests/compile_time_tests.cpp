#include "axiom/language.hpp"
#include "axiom/aot.hpp"

#include <iostream>
#include <chrono>
#include <fstream>
#include <stdexcept>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {
std::optional<axiom::AotToolchain> native_tools;
std::filesystem::path test_directory;
std::size_t native_index{};

void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

std::uint32_t execute(const std::filesystem::path &path) {
#ifdef _WIN32
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    require(CreateProcessW(path.c_str(), nullptr, nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                           nullptr, nullptr, &startup, &process) != FALSE,
            "cannot start native test");
    const auto waited = WaitForSingleObject(process.hProcess, 10000);
    if (waited != WAIT_OBJECT_0)
        TerminateProcess(process.hProcess, 1);
    DWORD result{};
    const auto queried = GetExitCodeProcess(process.hProcess, &result);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    require(waited == WAIT_OBJECT_0 && queried != FALSE, "native test timed out");
    return result;
#else
    const auto child = fork();
    require(child >= 0, "fork failed");
    if (child == 0) {
        execl(path.c_str(), path.c_str(), static_cast<char *>(nullptr));
        _exit(127);
    }
    int status{};
    require(waitpid(child, &status, 0) == child, "waitpid failed");
    return WIFEXITED(status) ? static_cast<std::uint32_t>(WEXITSTATUS(status)) : 256u;
#endif
}

void check(const std::string &source, std::int64_t expected, bool supports_native = true) {
    axiom::bytecode::Program program;
    try {
        program = axiom::compile_source(source);
    } catch (const std::exception &error) {
        throw std::runtime_error(std::string(error.what()) + "\n" + source);
    }
    axiom::bytecode::verify(program);
    auto decoded = axiom::bytecode::decode(axiom::bytecode::encode(program));
    require(std::get<std::int64_t>(axiom::VirtualMachine(decoded).call("main")) == expected,
            "incorrect compile-time or inline result");
    if (!supports_native) {
        try {
            (void)axiom::generate_aot(program);
        } catch (const axiom::SourceError &error) {
            require(error.message().find("unsupported opcode try_begin") != std::string::npos,
                    error.message());
            return;
        }
        throw std::runtime_error("native AOT must not silently fall back for unsupported try");
    }
    require(axiom::generate_aot(program).assembly.find("axiom_aot_execute") == std::string::npos,
            "must support native AOT");
    if (native_tools) {
        const auto base = test_directory / ("native_" + std::to_string(native_index++));
        const auto binary = base.string() + ".axbin";
        const auto assembly =
            base.string() +
            std::string(axiom::assembly_file_extension(axiom::configured_assembly_syntax()));
        const auto object = base.string() + std::string(axiom::object_file_extension());
        const auto executable = base.string() + ".exe";
        axiom::bytecode::write_file(program, binary);
        axiom::build_aot(binary, assembly, object, executable, *native_tools);
        require(execute(executable) == static_cast<std::uint32_t>(expected),
                "native AOT disagrees with VM");
    }
}

void reject(const std::string &source, const std::string &message) {
    try {
        (void)axiom::compile_source(source);
    } catch (const axiom::SourceError &error) {
        require(error.message().find(message) != std::string::npos,
                "expected " + message + ": " + error.message() + "\n" + source);
        require(error.has_location(), "compile-time diagnostic needs a location");
        return;
    }
    throw std::runtime_error("expected error: " + message);
}

void file(const std::filesystem::path &path, const std::string &content) {
    std::ofstream output(path, std::ios::binary);
    output << content;
    require(output.good(), "cannot write test fixture");
}

void test_imports() {
    const auto library = test_directory / "arithmetic.ax";
    const auto symbols = test_directory / "arithmetic.symbol";
    const auto binary = test_directory / "arithmetic.axbin";
    const auto source = test_directory / "main.ax";
    file(library, R"(
export;
func square:const int(number:int) {
    return number * number;
}
func twice:inline int(number:int) {
    return number + number;
}
)");
    auto artifacts = axiom::compile_library_file(library);
    file(symbols, artifacts.symbols);
    axiom::bytecode::write_file(artifacts.program, binary);
    file(source, "from local import arithmetic; func main:int() { return twice(square(4)) + 10; }");
    auto program = axiom::compile_file(source);
    require(program.dependencies.empty(),
            "inline/const imports must load source, not lose modifiers through binary metadata");
    require(std::get<std::int64_t>(axiom::VirtualMachine(program).call("main")) == 42,
            "source library fold/expansion failed");
    // A staged library symbol table must still find its source implementation
    // in the importing project's search path when compile-time bodies are needed.
    const auto staged = test_directory / "stage";
    std::filesystem::create_directories(staged);
    std::filesystem::copy_file(symbols, staged / symbols.filename());
    std::filesystem::copy_file(binary, staged / binary.filename());
    file(source, "import arithmetic; func main:int() { return twice(square(4)) + 10; }");
    program = axiom::compile_file(source, {staged});
    require(program.dependencies.empty(), "staged inline library became a runtime dependency");
    require(std::get<std::int64_t>(axiom::VirtualMachine(program).call("main")) == 42,
            "staged inline/const source lookup failed");
    file(source, "from local import arithmetic; func main:int() { return twice(square(4)) + 10; }");
    file(library, "export; func square:const int(number:int) { return number * number; }");
    artifacts = axiom::compile_library_file(library);
    axiom::bytecode::verify(artifacts.program);
    std::filesystem::rename(library, test_directory / "arithmetic.saved.ax");
    try {
        (void)axiom::compile_file(source);
    } catch (const axiom::SourceError &error) {
        require(error.message().find("requires source body") != std::string::npos, error.message());
        return;
    }
    throw std::runtime_error(
        "binary-only inline/const import must not silently become a runtime call");
}
} // namespace

int main(int argc, char **argv) {
    test_directory = std::filesystem::temp_directory_path() /
                     ("axiom_compile_time_" +
                      std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        std::filesystem::create_directories(test_directory);
        if (argc >= 3)
            native_tools = axiom::AotToolchain{argv[1], argv[2], axiom::AotToolchainFlavor::system};
        check(R"(
func sum:const int(count:int) {
    value result:int = 0;
    while count > 0; {
        result += count;
        count--;
    }
    return result;
}
func twice:const int(number:int) {
    return sum(number) + sum(number);
}
func main:int() {
    value input:const int = 6;
    return twice(input);
})",
              42);
        check(R"(
func nothing:inline void(number:int) {
    if number > 0; {
        return;
    }
}
func inner:inline int(number:int) {
    return number + 1;
}
func outer:inline int(number:int) {
    return inner(number) + inner(1);
}
func main:int() {
    nothing(1);
    nothing(0);
    return outer(39);
})",
              42);
        check(R"(
class Math {
    func square:public const int(number:int) {
        return number * number;
    }
}
func main:int() {
    return Math::square(6) + 6;
})",
              42);
        check(R"(
func values:const int[3]() {
    return {10, 20, 12};
}
func main:int() {
    value items:int[3] = values();
    return items[0] + items[1] + items[2];
})",
              42);
        check(R"(
func null:inline operator int() {
    return 40;
}
func main:int() {
    value number:int = null;
    return number + 2;
})",
              42);
        check(R"(
class Number {
    value number:public int = 0;
    func init:public void(number:int) {
        member$number = argv$number;
    }
}
func +:inline operator Number(left:Number, right:Number) {
    left.number += right.number;
    return left;
}
func main:int() {
    value left:Number = Number(20);
    value right:Number = Number(22);
    left += right;
    return left.number;
})",
              42);
        check(R"(
func safe:inline int(number:int) {
    try {
        if number > 0; {
            return number;
        }
    } catch {
        return 0;
    }
    return 0;
}
func main:int() {
    try {
        value number:int = safe(40);
        throw Error("outside inline");
    } catch {
        return 42;
    }
    return 0;
})",
              42, false);
        check(R"(
func square:const int(number:int) {
    return number * number;
}
value answer:const int = square(6);
func main:int() {
    compif square(2) == 4; {
        return answer + 6;
    } else {
        return invalid_symbol;
    }
})",
              42);
        check(R"(
class Box {
    value base:private int = 20;
    func init:public void(number:int) {
        member$base = number;
    }
    func add:public const int(number:int) {
        return member$base + number;
    }
    func twice:public const int() {
        return self.add(member$base);
    }
}
func main:int() {
    value box:Box = Box(21);
    return box.twice();
})",
              42);
        check(R"(
func choose:inline int(number:int) {
    value result:int = 0;
    while number > 0; {
        if number == 3; {
            return result + 30;
        }
        result += number;
        number--;
    }
    return result;
}
func wrap:int(number:int) {
    value result:int = choose(number);
    return result + number;
}
func main:int() {
    return wrap(5) - 2;
})",
              42);
        check(R"(
func add:inline int(left:int, right:int) {
    return left * 10 + right;
}
func main:int() {
    value number:int = 3;
    value result:int = add(number++, number++);
    return result + number + 3;
})",
              42);
        check(R"(
func twice:inline auto(number:auto) {
    return number + number;
}
func square:const auto(number:auto) {
    return number * number;
}
func main:int() {
    value floating:float = square(2.);
    return twice(square(4)) + 10;
})",
              42);
        check(
            "class C { value x:private int = 40; func init:public void() { return; } func f:public inline int(a:int) { return self.x + a; } } func main:int() { value c:C = C(); return c.f(2); }",
            42);
        check(
            "class C { func f:static inline int(a:int) { return a + 1; } } func main:int() { return C::f(41); }",
            42);
        check(
            "class C { func init:public void() { return; } func f:public inline int(a:int) { return a; } } class Factory { value calls:public int = 0; func init:public void() { return; } func make:public C() { self.calls += 1; return C(); } } func main:int() { value factory:Factory = Factory(); return factory.make().f(41) + factory.calls; }",
            42);
        check(
            "class C { value x:public int = 0; func init:public void(a:int) { self.x = a; return; } func null:public operator C() { return C(42); } } func main:int() { value c:C = null; return c.x; }",
            42);
        check(
            "class C { func null:public inline operator int() { return 42; } } func main:int() { return null:int; }",
            42);
        check(
            "class C { value x:private int = 0; func init:public inline void(a:int) { self.x = a; return; } func f:public inline int(a:auto<int>) { return self.x + a; } } func main:int() { value c:C = C(40); value result:int = c.f(2); return result; }",
            42);
        check(
            "class C { func null:public operator int() { return 42; } } func main:int() { return C::null(); }",
            42);
        check(
            "class C { value x:private int = 40; func init:public void() { return; } func +:public inline operator int(self,a:int) { return self.x+a; } } func main:int() { value c:C = C(); return c+2; }",
            42);
        check(
            "class C { func null:public operator auto<int,float>() { compif Type()==int; { return 42; } else { return 2.; } } } func main:int() { value x:float = null:float; return null:int; }",
            42);
        reject(
            "class C { func null:private operator C() { return C(); } func init:public void() { return; } } func main:int() { value c:C = null; return 0; }",
            "no null operator");
        reject(
            "class C { func null:public operator int(a:int) { return a; } } func main:int() { return 0; }",
            "no parameters");
        reject(
            "class C { func null:public operator int() { return 1; } } class D { func null:public operator int() { return 2; } } func main:int() { return null:int; }",
            "ambiguous null");
        auto member_inline = axiom::compile_source(
            "class C { func init:public void() { return; } func f:public inline int(a:int) { return a + 1; } } func main:int() { value c:C = C(); value result:int = c.f(41); return result; }");
        for (const auto &instruction : member_inline.code)
            if (instruction.opcode == axiom::bytecode::OpCode::call ||
                instruction.opcode == axiom::bytecode::OpCode::LCALL)
                require(member_inline.functions.at(instruction.a).name != "f",
                        "inline member left CALL/LCALL at call site");
        reject(
            "class C { func null:public operator int(self) { return 0; } } func main:int() { return 0; }",
            "self is forbidden");
        reject(
            "class C { value x:public int = 1; func null:public operator int() { return self.x; } } func main:int() { return 0; }",
            "self");
        reject(
            "func f:const int(x:int) { return x; } func g:int(x:int) { return f(x); } func main:int() { return g(1); }",
            "must be computable");
        reject(
            "import os; func f:const int() { return os::command(\"echo forbidden\"); } func main:int() { return 0; }",
            "only call const");
        reject(
            "func runtime:int() { return 1; } func f:const int() { return runtime(); } func main:int() { return 0; }",
            "only call const");
        reject(
            "class C { value x:private int = 1; func init:public void() { return; } func f:const int() { member$x++; return member$x; } } func main:int() { return 0; }",
            "cannot modify");
        reject("func f:const int() { loop { } return 1; } func main:int() { return f(); }",
               "100000 steps");
        reject("func f:const int() { return f(); } func main:int() { return f(); }", "depth 32");
        reject("func f:inline int(x:int) { return f(x); } func main:int() { return f(1); }",
               "recursive inline");
        std::string deep_inline;
        for (unsigned index = 0; index < 36; ++index) {
            deep_inline += "func f" + std::to_string(index) + ":inline int() { return " +
                           (index == 35 ? "42" : "f" + std::to_string(index + 1) + "()") + "; }\n";
        }
        deep_inline += "func main:int() { return f0(); }";
        reject(deep_inline, "expansion limit");
        reject(
            "func f:const float() { return 1 / 0; } func main:int() { value x:float = f(); return 0; }",
            "division by zero");
        reject(
            "class C { value x:private int = 1; func init:public void() { return; } func f:const int() { member$x = 2; return 0; } } func main:int() { return 0; }",
            "cannot modify");
        reject(
            "func f:const int(items:int[1]) { items[0] = 2; return 0; } func main:int() { return 0; }",
            "cannot modify");
        reject(
            "class C { value x:static int = 1; func f:const int() { return C::x; } } func main:int() { return 0; }",
            "mutable static");
        reject("func f:const const int() { return 1; } func main:int() { return 0; }",
               "duplicate function modifier");
        reject(
            "func f:const int(x:int) { return x; } value g:const int = f(1.); func main:int() { return 0; }",
            "initializer");
        test_imports();
        {
            const auto library = test_directory / "members.ax";
            file(
                library,
                "export; class C { func init:public void() { return; } func f:public inline int(a:int) { return a+1; } }");
            auto artifacts = axiom::compile_library_file(library);
            require(artifacts.symbols.find("source_required") != std::string::npos,
                    "inline member export must require source");
            file(test_directory / "members.symbol", artifacts.symbols);
            axiom::bytecode::write_file(artifacts.program, test_directory / "members.axbin");
            file(test_directory / "member_main.ax",
                 "from local import members; func main:int() { value c:C = C(); return c.f(41); }");
            auto imported = axiom::compile_file(test_directory / "member_main.ax");
            require(std::get<std::int64_t>(axiom::VirtualMachine(imported).call("main")) == 42,
                    "imported inline member failed");
        }
        auto inlined = axiom::compile_source(
            "func f:inline int(x:int) { return x + 1; } func main:int() { value x:int = f(41); return x; }");
        for (const auto &instruction : inlined.code)
            if (instruction.opcode == axiom::bytecode::OpCode::call ||
                instruction.opcode == axiom::bytecode::OpCode::LCALL)
                require(inlined.functions.at(instruction.a).name != "f",
                        "inline left a CALL/LCALL at the call site");
        auto folded = axiom::compile_source(
            "func f:const int(x:int) { return x + 1; } func main:int() { return f(41); }");
        for (const auto &function : folded.functions)
            require(function.name != "f", "const body leaked into runtime bytecode");
        std::filesystem::remove_all(test_directory);
        std::cout << "inline and const function tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\nArtifacts kept in " << test_directory.string() << '\n';
        return 1;
    }
}
