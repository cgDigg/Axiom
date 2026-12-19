#include "axiom/assembler.hpp"
#include "axiom/aot.hpp"
#include "axiom/language.hpp"
#include "axiom/jit.hpp"
#include <chrono>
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
            "cannot start nullable AOT test");
    const auto waited = WaitForSingleObject(process.hProcess, 10000);
    if (waited != WAIT_OBJECT_0)
        TerminateProcess(process.hProcess, 1);
    DWORD code{};
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    require(waited == WAIT_OBJECT_0, "nullable AOT test timed out");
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
        require(assembly_text.find("axiom_null_reference") != std::string::npos,
                "native nullable check disappeared");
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
        require(execute(executable) == expected, "nullable native result mismatch");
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
            "nullable mixed JIT result mismatch: " + source);
    if (source.find("catch") == std::string::npos)
        native(program, static_cast<int>(expected));
}

void rejects(const std::string &source) {
    try {
        (void)axiom::compile_source(source);
    } catch (const axiom::SourceError &) {
        return;
    }
    throw std::runtime_error("accepted invalid nullable program: " + source);
}
} // namespace

int main(int argc, char **argv) {
    directory = std::filesystem::temp_directory_path() /
                ("axiom-nullable-" +
                 std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(directory);
    if (argc == 3)
        tools = axiom::AotToolchain{argv[1], argv[2], axiom::AotToolchainFlavor::system};
    try {
        run("func maybe:int?(a:int){return a;} func main:int(){value a:int?=maybe(41);return a+1;}",
            42);
        run("func maybe:int?(){return None;} func main:int(){value a:int?=maybe();if a==None;{return 42;}return 0;}",
            42);
        run("func take:int(a:int?){return a+1;} func main:int(){return take(41);}", 42);
        run("func take:int(a:int?){if a==None;{return 42;}return 0;}func main:int(){return take(None);}",
            42);
        run("func main:int(){value a:int?=None;value b:int?=None;if a==b;{a=42;b=a;if a==b;{return a+0;}}return 0;}",
            42);
        run("func main:int(){value a:int?=None;try{value b:int=a+1;}catch(NullReferenceException){return 42;}return 0;}",
            42);
        run("class Box{value x:public int?=None;func init:public void(){}func get:public int?(){return self.x;}}func main:int(){value b:Box=Box();if b.get()==None;{return 42;}return 0;}",
            42);
        run("func main:int(){value a:str?=\"ok\";if a+\"!\"==\"ok!\";{return 42;}return 0;}", 42);
        run("func main:int(){value a:float?=2.0;if a*3.0==6.0;{return 42;}return 0;}", 42);
        run("func main:int(){value a:const int?=42;return a.value;}", 42);
        run("value a:const int?=None;func main:int(){if a.has_value;{return 0;}return 42;}", 42);
        run("import cpp;func main:int(){value a:List<int?>=List<int?>();a.new(None);a.new(42);if a[0]==None;{return a[1].value;}return 0;}",
            42);
        run("func main:int(){value a:bool?=true;if a;{return 42;}return 0;}", 42);
        run("func main:int(){value a:int?=0;value b:bool?=false;value c:str?=\"\";if a!=None and b!=None and c!=None;{return 42;}return 0;}",
            42);
        run("func pick:int(a:int){return a;}func pick:int(a:int?){return 0;}func main:int(){value a:int?=1;return pick(42);}",
            42);
        run("func identity:auto(a:auto){return a;}func main:int(){value a:int?=42;value b:int?=identity(a);return b.value;}",
            42);
        run("class Counter{value n:public int=0;func init:public void(){}func next:public int?(){self.n=self.n+1;return 42;}}func main:int(){value c:Counter=Counter();if c.next()==c.next() and c.n==2;{value a:int?=0;return 42;}return 0;}",
            42);
        run("class Box{value x:public int=42;func init:public void(){}}func main:int(){value b:Box?=None;try{return b.x;}catch(NullReferenceException){return 42;}return 0;}",
            42);
        run("import cpp;func main:int(){value a:List<int>?=None;try{return a.size();}catch(NullReferenceException){return 42;}return 0;}",
            42);
        rejects("func main:int(){value a:int=None;return a;}");
        rejects("func main:int(){value a:int?=1;value b:int=a;return b;}");
        rejects("func bad:int(){value a:int?=1;return a;}func main:int(){return bad();}");
        rejects("func bad:int(a:int){return a;}func main:int(){value a:int?=1;return bad(a);}");
        rejects("func main:int(){value a:float?=1;return 0;}");
        rejects("func bad:int(){return None;}func main:int(){return bad();}");
        rejects("func main:int(){value a:void?=None;return 0;}");
        rejects("func main:int(){value a:int?"
                "?=None;return 0;}");
        rejects("func main:int(){value a:None=None;return 0;}");
        rejects("func main:int(){value a:int?=1;a.has_value=false;return 0;}");
        rejects("func main:int(){value a:int?=None;a.value=42;return 0;}");
        rejects("func main:int(){value a:auto=None;return 0;}");
        rejects(
            "import cpp;func main:int(){value a:const List<int>?=List<int>();a.new(1);return 0;}");
        rejects(
            "import cpp;func main:int(){value a:const List<int>?=List<int>();a.value.new(1);return 0;}");
        run("func main:int(){value a:int?=None;try{return a.value;}catch(NullReferenceException){if Error.message==\"cannot use None as a value\";{return 42;}return 0;}return 0;}",
            42);
        run("import std;func main:int(){value a:byte?=42;return oiput::byte_int(a.value);}", 42);
        run(R"ax(func main:int(){value h:handle<int>=handle<int>(42);h.free();
            try{return *h;}catch(NullReferenceException){
                if Error.message=="cannot dereference a None handle";{h.point(42);return *h;}}
            return 0;})ax",
            42);
        run(R"ax(func main:int(){value h:handle<int>=handle<int>(0);h.free();h.free();
            try{*h=7;}catch(NullReferenceException){h.point(42);return *h;}return 0;})ax",
            42);
        run(R"ax(func main:int(){value h:handle<int>=handle<int>(0);h.free();
            try{(*h)++;}catch(NullReferenceException){return 42;}return 0;})ax",
            42);
        run("func main:int(){value h:handle<int>=handle<int>(0);h.free();h.point(0);return *h+42;}",
            42);
        native(axiom::compile_source(
                   "func main:int(){value h:handle<int>=handle<int>(42);h.free();return *h;}"),
               1);
        const auto library_source = directory / "nullable_library.ax";
        std::ofstream(library_source)
            << "export;value empty:const int?=None;func maybe:public int?(a:int){return a;}";
        const auto library = axiom::compile_library_file(library_source);
        axiom::bytecode::write_file(library.program, directory / "nullable_library.axbin");
        std::ofstream(directory / "nullable_library.symbol") << library.symbols;
        std::filesystem::remove(library_source);
        const auto caller = directory / "caller.ax";
        std::ofstream(caller)
            << "from local import nullable_library;func main:int(){value a:int?=maybe(42);if empty==None;{return a.value;}return 0;}";
        axiom::VirtualMachine imported(axiom::compile_file(caller), directory);
        require(std::get<std::int64_t>(imported.call("main")) == 42,
                "nullable symbol import failed");
        native(axiom::compile_source("func main:int(){value a:int?=None;return a.value;}"), 1);
        auto old = axiom::compile_source(
            "func main:int(){value a:int?=None;if a==None;{return 42;}return 0;}");
        require(old.minor == 9, "nullable program did not require AXBIN 1.9");
        old.minor = 8;
        bool rejected_old_version{};
        try {
            (void)axiom::bytecode::encode(old);
        } catch (const axiom::bytecode::FormatError &) {
            rejected_old_version = true;
        }
        require(rejected_old_version, "nullable safety checks can be downgraded to old AXBIN");
        auto ordinary = axiom::compile_source(
            "func foo__axiom_nullable_bar:int(){return 42;}func main:int(){return foo__axiom_nullable_bar();}");
        require(ordinary.minor == 3, "ordinary function name was mistaken for nullable metadata");
        (void)axiom::bytecode::encode(ordinary);
        std::filesystem::remove_all(directory);
        std::cout << "nullable type and None regressions passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
