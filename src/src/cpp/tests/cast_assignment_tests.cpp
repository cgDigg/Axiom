#include "axiom/language.hpp"
#include "axiom/aot.hpp"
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
    require(std::get<std::int64_t>(axiom::ExecutionEngine(decoded, directory).call("main")) ==
                expected,
            "mixed JIT mismatch");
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
                ("axiom-cast-assign-" +
                 std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(directory);
    if (argc == 3)
        tools = axiom::AotToolchain{argv[1], argv[2], axiom::AotToolchainFlavor::system};
    try {
        check(R"AX(func main:int(){value a:List<int>=[20,22];value b:List<int>=[];
            b.new(a);b.new([]);return b[0]+b[1];})AX");
        check(R"AX(func main:int(){value a:auto=[40,2];return a[0]+a[1];})AX");
        check(R"AX(import std;func empty:List<int>(){return [];}
            func count:int(a:List<int>){return a.size();}
            func main:int(){value a:List<byte>=[40,2];return (int)a[0]+(int)a[1]+count([])+empty().size();})AX");
        reject("func main:int(){value a:auto=[1,true];return 0;}", "one type");
        reject("func main:int(){value a:auto=[];return 0;}", "cannot infer empty");
        reject("func main:int(){value a:auto=[[1],[2]];return 0;}", "nested List");
        check(R"AX(import std;func main:int(){value b:byte=(byte)42;return (int)b;})AX");
        check(R"AX(import std;func main:int(){value n:float=(float)42;return (int)n;})AX");
        check(R"AX(import std;func main:int(){value text:string=(string)42;return (int)text;})AX");
        check(
            R"AX(import std;func main:int(){value b:List<byte>=(List<byte>)42;return (int)b;})AX");
        check(
            R"AX(import std;func main:int(){value b:List<byte>=(List<byte>)"42"S;value s:string=(string)b;return (int)s;})AX");
        check(R"AX(func main:int(){value a:int=40;return (a)+2;})AX");
        check(
            R"AX(import std;class Box{value n:public int;func init:void(x:int){self.n=x;}func (int):operator int(self){return self.n;}
            func (str):operator str(self){return "42";}}
            func main:int(){value b:Box=Box(42);return (int)b;})AX");
        check(R"AX(import std;class Box{value n:public int;func init:void(x:int){self.n=x;}}
            func (int):operator int(b:Box){return b.n;}
            func (str):operator str(b:Box){return "42";}
            func main:int(){value b:Box=Box(42);return (int)b;})AX");
        check(R"AX(import std;class Box{value n:public int;func init:void(x:int){self.n=x;}
            func =:operator void(self,x:int){self.n=x;}}
            func main:int(){value a:Box=Box(1);value alias:Box=a;a=42;return alias.n;})AX");
        check(R"AX(import std;class Box{value n:public int;func init:void(x:int){self.n=x;}
            func =:operator void(self,x:int){self.n=x;}}
            func main:int(){value a:List<Box>=List<Box>();a.new(Box(1));a[0]=42;return a[0].n;})AX");
        check(R"AX(import cpp;func main:int(){value a:List<int>=List<int>();a.new(20);a.new(22);
            value n:int=a.new(a);if n==4;{return a[2]+a[3];}return 0;})AX");
        check(
            R"AX(import cpp;func main:int(){value a:List<int>=List<int>();value b:List<int>=List<int>();
            b.new(40);b.new(2);a.new(b);b[0]=1;return a[0]+a[1];})AX");
        check(
            R"AX(import std;func main:int(){value a:List<string>=List<string>();value b:List<string>=List<string>();
            a.new("42"S);b.new("42"S);if a==b;{b.new("x"S);if a!=b;{return 42;}}return 0;})AX");
        check(
            R"AX(import cpp;func main:int(){value a:List<int>=List<int>();value b:List<int>=List<int>();
            if a==b;{a.new(1);b.new(2);if a!=b;{return 42;}}return 0;})AX");
        check(
            R"AX(import cpp;func main:int(){value a:List<int>=List<int>();value b:List<bool>=List<bool>();
            if a!=b;{return 42;}return 0;})AX");
        check(R"AX(import std;class Box{value n:public int;func init:void(x:int){self.n=x;}
            func ==:public operator bool(self,b:Box){return self.n==b.n;}}
            func main:int(){value a:List<Box>=List<Box>();value b:List<Box>=List<Box>();
            a.new(Box(42));b.new(Box(42));if a==b;{return 42;}return 0;})AX");
        check(R"AX(func main:int(){return (int)null+42;})AX");
        check(R"AX(func (int):const operator int(x:bool){if x;{return 42;}return 0;}
            func main:int(){return (int)true;})AX");
        check(R"AX(import std;func identity:int(x:auto){return (int)x;}
            func main:int(){return identity((byte)42);})AX");
        check(
            R"AX(import cpp;func main:int(){value a:List<int>=List<int>();value b:List<int>=List<int>();
            a.new(42);if a.new(b)==1;{return a[0];}return 0;})AX");
        check(
            R"AX(func main:int(){value a:bool=true;value b:bool=false;if (a) and not (b);{return 42;}return 0;})AX");
        check(R"AX(func main:int(){value a:int=1;value b:int=2;value c:int=1;
            value expected:bool=a<b>>c;value actual:bool=(a<b>>c);if expected==actual;{return 42;}return 0;})AX");
        check(R"AX(func target:int(x:int){return x;}
            func main:int(){value f:fhandle<int,int>=(fhandle<int,int>)::target;return f.call(42);})AX");
        const auto librarySource = directory / "boxed.ax";
        {
            std::ofstream out(librarySource);
            out << "export;class Box{value n:public int;func init:void(x:int){self.n=x;}"
                   "func (int):public operator int(self){return self.n;}func =:public operator void(self,x:int){self.n=x;}}";
        }
        const auto library = axiom::compile_library_file(librarySource);
        axiom::bytecode::write_file(library.program, directory / "boxed.axbin");
        {
            std::ofstream out(directory / "boxed.symbol");
            out << library.symbols;
        }
        std::vector<std::string> exports;
        for (const auto &function : library.program.functions)
            exports.push_back(function.symbol);
        require(!axiom::generate_aot(library.program, true, exports).assembly.empty(),
                "library native lowering failed");
        if (tools) {
            const auto base = directory / "boxed";
            axiom::build_aot(directory / "boxed.axbin",
                             base.string() + std::string(axiom::assembly_file_extension(
                                                 axiom::configured_assembly_syntax())),
                             base.string() + std::string(axiom::object_file_extension()),
                             base.string() + ".dll", *tools, true);
        }
        const auto mainSource = directory / "consumer.ax";
        {
            std::ofstream out(mainSource);
            out << "import boxed;func main:int(){value b:Box=Box(1);b=42;return (int)b;}";
        }
        for (bool lto : {false, true}) {
            const auto program = axiom::compile_file(mainSource, {}, nullptr,
                                                     axiom::ImportPriority::default_order, lto);
            require(std::get<std::int64_t>(
                        axiom::VirtualMachine(program, directory).call("main")) == 42,
                    "imported operators failed");
            if (lto)
                require(!axiom::generate_aot(program).assembly.empty(),
                        "LTO operators failed native lowering");
        }
        check(R"AX(func to_byte:byte(n:int){return n;}
            func take:int(n:byte){value expected:byte=42;if n==expected;{return 42;}return 0;}
            func main:int(){value n:int=42;value b:byte=n;b=n;return take(to_byte(n));})AX");
        check(R"AX(func take:int(n:byte){value expected:byte=42;if n==expected;{return 42;}return 0;}
            func main:int(){value n:int=42;return take(n);})AX");
        check(R"AX(func take:int(items:List<byte>){value expected:byte=42;
            if items.size()==2 and items[0]==expected;{return 42;}return 0;}
            func main:int(){value n:int=42;return take([n,2]);})AX");
        check(R"AX(func main:int(){value n:int=42;value values:List<byte>=[4,2];
            values[0]=n;values.new(n);values.new([n,2]);value expected:byte=42;
            if values.size()==5 and values[0]==expected and values[2]==expected;{return 42;}return 0;})AX");
        check(R"AX(func choose:int(n:byte){return 1;}func choose:int(n:int){return n;}
            func main:int(){value n:int=42;return choose(n);})AX");
        check(R"AX(func choose:int(items:List<byte>){return 1;}
            func choose:int(items:List<int>){return items[0];}
            func main:int(){return choose([42,2]);})AX");
        check(R"AX(class Box{value b:public byte=20+22;func init:void(n:byte){self.b=n;}
            func set:void(n:byte){self.b=n;}func same:bool(n:byte){return self.b==n;}}
            func main:int(){value n:int=42;value b:Box=Box(n);b.set(n);
            if b.same(n);{return 42;}return 0;})AX");
        check(R"AX(func main:int(){value n:int=42;value x:byte?=n;value expected:byte=42;
            if x.value==expected;{return 42;}return 0;})AX");
        reject("func main:int(){value b:byte=256;return 0;}", "byte literal is out of range");
        reject("func main:int(){value b:byte=-1;return 0;}", "byte literal is out of range");
        reject("func main:int(){value b:List<byte>=[4,256];return 0;}", "byte literal is out of range");
        reject("func only:void(n:byte){}func main:int(){only(256);return 0;}", "byte literal is out of range");
        reject("func main:int(){value b:byte=true;return 0;}", "initializer type mismatch");
        reject("func main:int(){value b:List<byte>=[4,2.0];return 0;}", "initializer type mismatch");
        for (const auto *operation : {"value b:byte=n;", "take(n);",
                                      "value items:List<byte>=[n,2];",
                                      "value items:List<byte>=[];items.new(n);",
                                      "value items:List<byte>=[1];items[0]=n;"}) {
            for (const auto invalid : {-1, 256}) {
                auto source = std::string("func take:void(b:byte){}func main:int(){value n:int=") +
                              std::to_string(invalid) + ";try{" + operation +
                              "}catch(Error){return 42;}return 0;}";
                const auto program = axiom::compile_source(source);
                require(std::get<std::int64_t>(axiom::VirtualMachine(program).call("main")) == 42,
                        "implicit byte VM bounds check failed");
                require(std::get<std::int64_t>(axiom::ExecutionEngine(program, directory).call("main")) == 42,
                        "implicit byte mixed JIT bounds check failed");
            }
        }
        check(R"AX(func narrow:const byte(n:int){return n;}
            func main:int(){value b:byte=narrow(42);value expected:byte=42;
            if b==expected;{return 42;}return 0;})AX");
        if (tools) {
            auto invalid = axiom::compile_source(
                "func main:int(){value n:int=256;value unused:byte=n;return 42;}");
            for (bool unchecked : {false, true}) {
                auto base = directory / ("byte_guard_" + std::to_string(unchecked));
                auto binary = base.string() + ".axbin";
                auto assembly = base.string() + std::string(axiom::assembly_file_extension(
                                                   axiom::configured_assembly_syntax()));
                auto object = base.string() + std::string(axiom::object_file_extension());
                auto executable = base.string() + ".exe";
                axiom::bytecode::write_file(invalid, binary);
                axiom::build_aot(binary, assembly, object, executable, *tools, false, unchecked);
                require(execute(executable) != 42, "native byte overflow guard was removed");
            }
        }
        check("import std;func main:int(){return ioput::byte_int(ioput::int_byte(42));}");
        check("import std;func main:int(){return std::ioput::byte_int((byte)42);}");
        reject("import std;func main:int(){return object::int_byte(42);}","object");
        reject("func =:operator void(a:int,b:int){}func main:int(){return 0;}", "class instance");
        reject("class X{func =:operator int(self,x:int){return x;}}func main:int(){return 0;}",
               "void result");
        reject("class X{func init:void(){}}func main:int(){value x:X=X();return (int)x;}",
               "no matching conversion");
        reject(
            "import cpp;func main:int(){value a:List<int>=List<int>();value b:List<bool>=List<bool>();a.new(b);return 0;}",
            "type mismatch");
        reject("func (void):operator void(x:int){}func main:int(){return 0;}", "value result");
        reject("func ():operator int(x:bool){return 1;}func main:int(){return 0;}",
               "target type in its name");
        reject("func (int):operator str(x:bool){return \"x\";}func main:int(){return 0;}",
               "target type must match");
        reject("func (Missing):operator Missing(x:int){return x;}func main:int(){return 0;}",
               "unknown function result type");
        check(R"AX(rmtype Number = int;
func (Number):operator int(x:bool){if x;{return 42;}return 0;}
func main:int(){return (Number)true;})AX");

        reject(
            "import cpp;func main:int(){const a:List<int>=List<int>();value b:List<int>=List<int>();a.new(b);return 0;}",
            "const List");
        std::filesystem::remove_all(directory);
        std::cout << "cast, assignment operator and List append checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        std::filesystem::remove_all(directory);
        return 1;
    }
}
