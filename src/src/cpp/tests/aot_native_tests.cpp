#include "axiom/aot.hpp"
#include "axiom/language.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {

void require(bool condition, const std::string &message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template <class Operation> void expect_error(Operation operation, const std::string &expected) {
    try {
        operation();
    } catch (const axiom::SourceError &error) {
        require(error.message().find(expected) != std::string::npos,
                "unexpected error: " + error.message());
        require(error.message().find("function ") != std::string::npos &&
                    error.message().find("instruction ") != std::string::npos,
                "native diagnostic must identify function and instruction");
        return;
    }
    throw std::runtime_error("expected native rejection: " + expected);
}

const char *unsigned_source = R"(
    class unsigned Counter {
        value count:unsigned int=4294967297;
        func init:void(){}
        func read:unsigned int(){return self.count;}
    }
    func increase:unsigned int(unsigned int x) {
        x++;
        x+=1;
        return x;
    }
    func ratio:unsigned float(x:unsigned int) { return x / 2; }
    func main:int() {
        value counter:Counter=Counter();
        value x:unsigned int=increase(counter.read());
        value f:unsigned float=unsigned float(1.5);
        f-=0.5;
        value half:unsigned int=x;
        half//=2;
        if x==4294967299 and ratio(x)>2000000000.0 and f==1.0 and half==2147483649; {
            if (x & 4294967296)==4294967296 and (x-4294967296)==3; { return 42; }
        }
        return 1;
    }
)";

const char *member_merge_source = R"(
    import std;
    class Record {
        value text:public string;
        func init:void(){self.text="ready"S;}
    }
    func process:int(count:int) {
        value selected:string=""S;
        while count>0; {
            value record:Record=Record();
            if count==2;{selected=record.text;}
            if selected!=""S and selected==record.text; {
                count--;
            } else {
                count--;
            }
        }
        return 42;
    }
    func main:int(){return process(2);}
)";

const char *source = R"(
    func reg_loop:int(limit:int) {
        value a:int=0;
        while true;{a++;if a==limit;{break;}}
        return a;
    }
    func reg_snapshot:int(n:int) {
        value a:int=n;
        return a+(++a);
    }
    value base:const int = 2;
    func reg_callee:int(n:int) {
        value a:int=n+1;value b:int=n+2;
        return a+b;
    }
    func reg_call:int(n:int) {
        value a:int=n+10;value b:int=n+20;
        value c:int=reg_callee(n);
        return a+b+c;
    }
    func reg_pressure:int(n:int) {
        value a:int=n+1;value b:int=n+2;value c:int=n+3;value d:int=n+4;
        value e:int=n+5;value f:int=n+6;value g:int=n+7;value h:int=n+8;
        return a+b+c+d+e+f+g+h;
    }
    func reg_branch:int(flag:bool,n:int) {
        value a:int=n+1;value b:int=n+2;
        if flag;{a=n+4;}else{b=n+8;}
        return a+b;
    }
    func keep:int(a:int) {
        value saved:int = a;
        return saved;
    }
    func add:int(a:int,b:int) {
        value result:int = a+b;
        return result;
    }
    func subtract:int(a:int,b:int) {
        value result:int = a-b;
        return result;
    }
    func product:int(a:int,b:int) {
        value result:int = a*b;
        return result;
    }
    func remainder:int(a:int,b:int) {
        value result:int = a%b;
        return result;
    }
    func floor:int(a:int,b:int) {
        a //= b;
        return a;
    }
    func update:int(a:int) {
        value old:int = a++;
        ++a;
        a *= 3;
        a -= 1;
        return a + old;
    }
    func quotient:float(a:int,b:int) {
        value result:float = a/b;
        return result;
    }
    func floatdiff:float(a:float,b:float) {
        value result:float = a-b;
        return result;
    }
    func negate:float(a:float) {
        return -a;
    }
    func mixed:float(a:int,b:float) {
        return a+b;
    }
    func floatproduct:float(a:float,b:float) {
        value result:float = a*b;
        return result;
    }
    func floatquotient:float(a:float,b:float) {
        return a/b;
    }
    func negativeconstant:float() {
        return -2.5;
    }
    func equal:bool(a:float,b:float) {
        return a==b;
    }
    func unequal:bool(a:float,b:float) {
        return a!=b;
    }
    func less:bool(a:float,b:float) {
        return a<b;
    }
    func atmost:bool(a:float,b:float) {
        return a<=b;
    }
    func greater:bool(a:float,b:float) {
        return a>b;
    }
    func atleast:bool(a:float,b:float) {
        return a>=b;
    }
    func both:bool(a:bool,b:bool) {
        value result:bool = a and b;
        return result;
    }
    func either:bool(a:bool,b:bool) {
        value result:bool = a or b;
        return result;
    }
    func identity:byte(a:byte) {
        return a;
    }
    func six:int(a:int,b:int,c:int,d:int,e:int,f:int) {
        return a+b+c+d+e+f;
    }
    func floats:float(a:float,b:float,c:float,d:float,e:float,f:float) {
        return a+b+c+d+e+f;
    }
    func fib:int(n:int) {
        if n<=1; {
            return n;
        }
        return fib(n-1)+fib(n-2);
    }
    func loop:int(n:int) {
        value sum:int = 0;
        value index:int = 0;
        while index<n; {
            sum = sum+index;
            index = index+1;
        }
        return sum;
    }
    func empty:void() {
        pass;
        return;
    }
    func select:auto(a:auto) {
        return a;
    }
    func main:int() {
        pass;
        empty();
        value total:int = six(1,2,3,4,5,6);
        value float_total:float = floats(1.,2.,3.,4.,5.,6.);
        value quotient_total:float = quotient(84,2);
        value generic_int:int = select(42);
        value generic_float:float = select(42.5);
        if total==21 and float_total==21. and quotient_total==42. and loop(10)==45 and generic_int==42 and generic_float==42.5; {
            return fib(10)-13+base;
        }
        return 1;
    }
)";

class Library {
  public:
    explicit Library(const std::filesystem::path &path) {
#ifdef _WIN32
        handle = LoadLibraryW(path.c_str());
#else
        handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
        require(handle != nullptr, "cannot load generated native library");
    }

    ~Library() {
#ifdef _WIN32
        FreeLibrary(handle);
#else
        dlclose(handle);
#endif
    }

    template <class Result, class... Arguments>
    Result call(const std::string &symbol, Arguments... arguments) {
#ifdef _WIN32
        const auto pointer = GetProcAddress(handle, symbol.c_str());
#else
        const auto pointer = dlsym(handle, symbol.c_str());
#endif
        require(pointer != nullptr, "missing native export " + symbol);
        return reinterpret_cast<Result (*)(Arguments...)>(pointer)(arguments...);
    }

  private:
#ifdef _WIN32
    HMODULE handle{};
#else
    void *handle{};
#endif
};

std::uint32_t execute(const std::filesystem::path &path) {
#ifdef _WIN32
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    require(CreateProcessW(path.c_str(), nullptr, nullptr, nullptr, FALSE,
                           CREATE_NO_WINDOW | DEBUG_ONLY_THIS_PROCESS, nullptr, nullptr, &startup,
                           &process) != FALSE,
            "cannot launch generated native executable");
    // Observe intentional native traps instead of letting Windows Error Reporting
    // display a crash dialog. First-chance exceptions still reach application handlers.
    const auto deadline = GetTickCount64() + 10000;
    bool completed = false, startup_breakpoint = false;
    DWORD result{};
    while (GetTickCount64() < deadline) {
        DEBUG_EVENT event{};
        if (!WaitForDebugEvent(&event, 100))
            continue;
        DWORD continuation = DBG_CONTINUE;
        if (event.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT && event.u.CreateProcessInfo.hFile)
            CloseHandle(event.u.CreateProcessInfo.hFile);
        if (event.dwDebugEventCode == LOAD_DLL_DEBUG_EVENT && event.u.LoadDll.hFile)
            CloseHandle(event.u.LoadDll.hFile);
        if (event.dwDebugEventCode == EXCEPTION_DEBUG_EVENT) {
            const auto code = event.u.Exception.ExceptionRecord.ExceptionCode;
            if (!startup_breakpoint && event.u.Exception.dwFirstChance &&
                code == EXCEPTION_BREAKPOINT)
                startup_breakpoint = true;
            else {
                continuation = DBG_EXCEPTION_NOT_HANDLED;
                if (!event.u.Exception.dwFirstChance)
                    TerminateProcess(process.hProcess, code);
            }
        }
        if (event.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT) {
            result = event.u.ExitProcess.dwExitCode;
            completed = true;
        }
        ContinueDebugEvent(event.dwProcessId, event.dwThreadId, continuation);
        if (completed)
            break;
    }
    if (!completed) {
        TerminateProcess(process.hProcess, 1);
        DebugActiveProcessStop(process.dwProcessId);
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    require(completed, "native executable timed out");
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

} // namespace

int main(int argc, char **argv) {
    namespace fs = std::filesystem;
    const auto directory =
        fs::temp_directory_path() /
        ("axiom_native_test_" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(directory);
    try {
        const auto program = axiom::compile_source(source);
        const auto kept = std::find_if(program.functions.begin(), program.functions.end(),
                                       [](const auto &function) {
                                           return function.name == "keep";
                                       });
        require(kept != program.functions.end(), "keep fixture is missing");
        require(std::any_of(program.code.begin() + kept->code_offset,
                            program.code.begin() + kept->code_offset + kept->code_count,
                            [](const auto &instruction) {
                                return instruction.opcode == axiom::bytecode::OpCode::SLCL &&
                                       instruction.flags == axiom::bytecode::local_store_keep_flag;
                            }),
                "compiler must fuse the native store/load fixture");
        axiom::VirtualMachine vm(program);
        const auto expected = std::get<std::int64_t>(vm.call("main"));
        require(expected == 44, "fixture calculation is incorrect");
        const auto artifacts = axiom::generate_aot(program);
        const auto member_merge = axiom::compile_source(member_merge_source);
        require(std::get<std::int64_t>(axiom::VirtualMachine(member_merge).call("main")) == 42,
                "member merge fixture is invalid");
        require(!axiom::generate_aot(member_merge).assembly.empty(),
                "member inference rejected a valid loop merge");
        require(!axiom::generate_aot(member_merge, false, {}, true).assembly.empty(),
                "-O member inference rejected a valid loop merge");
        using Op = axiom::bytecode::OpCode;
        auto constant_code = axiom::compile_source("func main:int(){return 0;}");
        constant_code.constants = {std::int64_t{6}, std::int64_t{7}};
        constant_code.code = {{Op::constant, 0, 0, 0}, {Op::SLCL, 0, 0, 0},
                              {Op::LLCL, 0, 0, 0}, {Op::constant, 0, 0, 1},
                              {Op::multiply}, {Op::RET, 0, 0, 1}};
        auto &constant_main = constant_code.functions[constant_code.entry_function];
        constant_main.local_count = 1;
        constant_main.max_stack = 2;
        constant_main.code_count = static_cast<std::uint32_t>(constant_code.code.size());
        const auto folded = axiom::generate_aot(constant_code).assembly;
        require(folded.find("mov rax, 42") != std::string::npos &&
                    folded.find("imul ") == std::string::npos,
                "AOT did not fold bytecode multiplication through a local");
        {
            auto invalid_merge = constant_code;
            invalid_merge.constants = {true, std::int64_t{1}, 1.0};
            invalid_merge.code = {{Op::constant, 0, 0, 0}, {Op::BR, 0, 0, 2, 4},
                                  {Op::constant, 0, 0, 1}, {Op::jump, 0, 0, 6},
                                  {Op::constant, 0, 0, 2}, {Op::jump, 0, 0, 6},
                                  {Op::RET, 0, 0, 1}};
            invalid_merge.functions[invalid_merge.entry_function].code_count =
                static_cast<std::uint32_t>(invalid_merge.code.size());
            expect_error([&] { (void)axiom::generate_aot(invalid_merge); },
                         "incompatible operand slots at control-flow merge");
            invalid_merge.code[5] = {Op::constant, 0, 0, 1};
            expect_error([&] { (void)axiom::generate_aot(invalid_merge); },
                         "incompatible operand slots at control-flow merge");
        }
        auto overflowing_code = constant_code;
        overflowing_code.constants[0] = std::int64_t{INT64_MAX};
        const auto guarded = axiom::generate_aot(overflowing_code).assembly;
        require(guarded.find("imul ") != std::string::npos &&
                    guarded.find("jo axiom_native_trap") != std::string::npos,
                "AOT removed a required overflow check on known inputs");
        auto branch_code = constant_code;
        branch_code.constants = {true, std::int64_t{42}, std::int64_t{0}};
        branch_code.code = {{Op::constant, 0, 0, 0}, {Op::BR, 0, 0, 2, 4},
                            {Op::constant, 0, 0, 1}, {Op::RET, 0, 0, 1},
                            {Op::constant, 0, 0, 2}, {Op::RET, 0, 0, 1}};
        const auto selected_branch = axiom::generate_aot(branch_code).assembly;
        require(selected_branch.find("jmp axiom_pc_2") != std::string::npos &&
                    selected_branch.find("jnz axiom_pc_2") == std::string::npos,
                "AOT emitted a conditional branch for a known boolean");
        const auto managed = axiom::compile_source(R"(
            class Node {
                value payload:public int;
                func init:void(n:int){self.payload=n;}
            }
            func make:Node(n:int){value node:gc Node=Node(n);return node;}
            func main:int(){
                value keep:Node=make(42);
                value i:int=0;
                while i<60000;{
                    value scratch:gc Node=make(i);
                    i++;
                }
                return keep.payload;
            }
        )");
        require(managed.minor == 10 &&
                    (managed.flags & axiom::bytecode::managed_heap_flag),
                "gc metadata did not request AXBIN 1.10");
        axiom::VirtualMachine managed_vm(managed);
        require(std::get<std::int64_t>(managed_vm.call("main")) == 42,
                "managed object did not survive return and allocation pressure");
        require(axiom::generate_aot(managed).assembly.find("axiom_native_gc_allocate") !=
                    std::string::npos,
                "native AOT did not emit managed allocation");
        const auto cyclic = axiom::compile_source(R"(
            class Node {
                value next:public Node;
                func init:void(){}
            }
            func cycle:Node(){
                value node:gc Node=Node();
                node.next=node;
                return node;
            }
            func main:int(){
                value i:int=0;
                while i<300;{cycle();i++;}
                return 42;
            }
        )");
        axiom::VirtualMachine cycle_vm(cyclic);
        std::weak_ptr<axiom::ObjectValue> abandoned =
            std::get<std::shared_ptr<axiom::ObjectValue>>(cycle_vm.call("cycle"));
        require(!abandoned.expired(), "cycle fixture was not retained by its self reference");
        require(std::get<std::int64_t>(cycle_vm.call("main")) == 42 && abandoned.expired(),
                "VM collector did not reclaim an unreachable cycle");
        {
            const auto loop = axiom::generate_aot(axiom::compile_source(R"(
                func main:int(){
                    value a:int=0;
                    while true;{a++;if a==2147483648;{break;}}
                    return 0;
                }
            )"))
                                  .assembly;
            require(loop.find("add rbx, ") != std::string::npos,
                    "hot loop must update its allocated register directly");
            require(loop.find("cmp rbx, r10") != std::string::npos &&
                        loop.find("sete al") == std::string::npos,
                    "hot comparison/branch must use CPU flags directly");
            const auto body_begin = loop.find("axiom_pc_0:");
            const auto body =
                loop.substr(body_begin, loop.find("    ret\n", body_begin) - body_begin);
            require(body.find("mov QWORD PTR [rbp-") == std::string::npos &&
                        body.find("mov qword ptr [rbp-") == std::string::npos,
                    "scalar counter loop must not spill its expression stack");
            require(loop.find("jo axiom_native_trap") != std::string::npos,
                    "direct register arithmetic must retain overflow/range guards");
        }
        require(artifacts.assembly.find("call axiom_fn_") != std::string::npos &&
                    artifacts.assembly.find("jmp axiom_pc_") != std::string::npos &&
                    artifacts.assembly.find("jnz axiom_pc_") != std::string::npos,
                "CALL/jump/BR must lower to real CPU control-flow instructions");
        require(artifacts.assembly.find("axiom_program:") == std::string::npos &&
                    artifacts.assembly.find("axiom_aot_execute") == std::string::npos,
                "native assembly cannot contain a VM image or interpreter entry");
        {
            (void)axiom::generate_aot(axiom::compile_source(R"(
                func main:int() {
                    value data:int[2] = {1,2};
                    return data[0];
                }
            )"));
        }
        expect_error(
            [&] {
                auto invalid = axiom::compile_source("func main:int() { return 1; }");
                invalid.constants[0] = std::monostate{};
                (void)axiom::generate_aot(invalid);
            },
            "unsupported constant");
        {
            (void)axiom::generate_aot(axiom::compile_source(R"(
                import os;
                func main:int() {
                    return os::argv().size();
                }
            )"));
        }
        // The unused array function must not force main to use a VM fallback.
        (void)axiom::generate_aot(axiom::compile_source(R"(
            func unused:int() {
                value data:int[2] = {1,2};
                return data[0];
            }
            func main:int() {
                return 42;
            }
        )"));
        expect_error(
            [&] {
                auto invalid = axiom::compile_source("func main:int() { return 1; }");
                invalid.functions[invalid.entry_function].parameter_count = 1;
                (void)axiom::generate_aot(invalid);
            },
            "local slot count");
        expect_error(
            [&] {
                auto invalid = axiom::compile_source("func main:int() { return 1; }");
                invalid.code[0] = {axiom::bytecode::OpCode::LLCL, 0, 0, 500};
                (void)axiom::generate_aot(invalid);
            },
            "local slot is outside");
        expect_error(
            [&] {
                auto invalid = axiom::compile_source("func main:int() { return 1; }");
                invalid.functions[invalid.entry_function].local_count = 512;
                (void)axiom::generate_aot(invalid);
            },
            "stack frame exceeds");
        expect_error(
            [&] {
                auto invalid = axiom::compile_source("func main:int() { return 1; }");
                invalid.code[0] = {axiom::bytecode::OpCode::pop};
                (void)axiom::generate_aot(invalid);
            },
            "stack underflow");
        if (argc >= 3) {
            const axiom::AotToolchain tools{argv[1], argv[2], axiom::AotToolchainFlavor::system};
            std::vector<std::string> symbols;
            for (const auto &function : program.functions) {
                if (!function.symbol.starts_with("_C") && !function.symbol.starts_with("_NI")) {
                    symbols.push_back(function.symbol);
                }
            }
            auto assembly = directory / "native";
            assembly.replace_extension(axiom::assembly_file_extension(artifacts.syntax));
            auto object = directory / "native";
            object.replace_extension(axiom::object_file_extension());
#ifdef _WIN32
            const auto linked = directory / "native.dll";
#elif defined(__APPLE__)
            const auto linked = directory / "native.dylib";
#else
            const auto linked = directory / "native.so";
#endif
            {
                std::ofstream output(assembly);
                output << axiom::generate_aot(program, true, symbols).assembly;
            }
            axiom::run_aot_toolchain(assembly, object, linked, tools, true);
            {
                Library library(linked);
                require(library.call<std::int64_t>("_Fmaini") == expected,
                        "native main disagrees with VM");
                using I = std::int64_t;
                require(library.call<I>("_Freg_loopii", I{10000}) == 10000,
                        "direct register loop disagrees with expected result");
                require(library.call<I>("_Freg_snapshotii", I{40}) == 81,
                        "deferred operand lost its value when a register was overwritten");
                require(library.call<I>("_Freg_callii", I{3}) == 45,
                        "register locals were clobbered by a native call");
                require(library.call<I>("_Freg_pressureii", I{1}) == 44,
                        "native register spills lost live values");
                require(library.call<I>("_Freg_branchbii", true, I{3}) == 12,
                        "register allocation corrupted true branch merge");
                require(library.call<I>("_Freg_branchbii", false, I{3}) == 15,
                        "register allocation corrupted false branch merge");
                require(library.call<I>("_Fkeepii", I{42}) == 42,
                        "native checked SLCL lost its stack value");
                require(library.call<I>("_Fkeepii", I{-7}) == -7,
                        "native checked SLCL changed its input");
                require(library.call<I>("_Faddiii", I{40}, I{2}) == 42, "native addition failed");
                require(library.call<I>("_Fsubtractiii", I{50}, I{8}) == 42,
                        "native subtraction failed");
                require(library.call<I>("_Fproductiii", I{6}, I{7}) == 42,
                        "native multiplication failed");
                require(library.call<I>("_Fremainderiii", I{-44}, I{43}) == -1,
                        "signed modulo failed");
                require(library.call<I>("_Fflooriii", I{-7}, I{2}) == -4,
                        "native negative floor division failed");
                require(library.call<I>("_Fflooriii", I{7}, I{-2}) == -4,
                        "native negative divisor failed");
                require(library.call<I>("_Fflooriii", I{-7}, I{-2}) == 3,
                        "native positive floor division failed");
                require(library.call<I>("_Fflooriii", I{-8}, I{2}) == -4,
                        "native exact division failed");
                require(library.call<I>("_Fupdateii", I{5}) == 25,
                        "native prefix/postfix/compound updates failed");
                require(library.call<double>("_Fquotientiif", I{5}, I{2}) == 2.5,
                        "integer division must yield float");
                require(library.call<double>("_Ffloatdifffff", 4.5, 2.0) == 2.5,
                        "native float subtraction failed");
                require(library.call<double>("_Fnegateff", 2.5) == -2.5,
                        "native float negation failed");
                require(library.call<double>("_Fmixediff", I{40}, 2.5) == 42.5,
                        "mixed numeric arithmetic failed");
                require(library.call<double>("_Ffloatproductfff", 1.5, 2.) == 3.,
                        "float product failed");
                require(library.call<double>("_Ffloatquotientfff", 5., 2.) == 2.5,
                        "float quotient failed");
                require(library.call<double>("_Fnegativeconstantf") == -2.5,
                        "negative float constant failed");
                require(library.call<bool>("_Fbothbbb", true, true), "native bool and failed");
                require(library.call<bool>("_Feitherbbb", false, true), "native bool or failed");
                require(library.call<std::uint8_t>("_Fidentityyy", std::uint8_t{255}) == 255,
                        "native byte calling convention failed");
                require(library.call<I>("_Fsixiiiiiii", I{1}, I{2}, I{3}, I{4}, I{5}, I{6}) == 21,
                        "stack-passed arguments failed");
                require(library.call<double>("_Ffloatsfffffff", 1., 2., 3., 4., 5., 6.) == 21.,
                        "floating argument registers/stack failed");
                require(library.call<I>("_Ffibii", I{12}) == 144, "recursive native calls failed");
                require(library.call<I>("_Floopii", I{100}) == 4950,
                        "native backward jumps failed");
                const auto nan = std::numeric_limits<double>::quiet_NaN();
                for (const auto *name : {"equal", "less", "atmost", "greater", "atleast"}) {
                    require(!library.call<bool>("_F" + std::string(name) + "ffb", nan, 1.),
                            "unordered floating comparison must be false");
                }
                require(library.call<bool>("_Funequalffb", nan, 1.), "NaN inequality must be true");
            }
            if (argc >= 4 && std::string(argv[3]) == "--executables") {
                const auto binary = directory / "program.axbin";
#ifdef _WIN32
                const auto executable = directory / "program.exe";
#else
                const auto executable = directory / "program";
#endif
                axiom::bytecode::write_file(program, binary);
                axiom::build_aot(binary, assembly, object, executable, tools);
                require(execute(executable) == static_cast<std::uint32_t>(expected),
                        "native executable exit result disagrees with VM");
                const auto unsigned_program = axiom::compile_source(unsigned_source);
                auto wide_program = axiom::compile_source(R"(
func main:int(){
    value top:unsigned int=18446744073709551615;
    value near:unsigned int=18446744073709551614;
    value lower:unsigned int=top%2;
    value high:unsigned int=top;
    high //= 2;
    value half:unsigned float=top/2;
    if top>near and lower==1 and high==9223372036854775807 and half>9000000000000000000.0;{return 42;}
    return 0;
}
)");
                axiom::bytecode::write_file(wide_program, binary);
                axiom::build_aot(binary, assembly, object, executable, tools);
                require(execute(executable) == 42, "native full-width unsigned arithmetic failed");
                require(unsigned_program.minor == 13, "unsigned code requires AXBIN 1.13");
                axiom::bytecode::write_file(unsigned_program, binary);
                axiom::build_aot(binary, assembly, object, executable, tools);
                require(execute(executable) == 42, "native unsigned arithmetic failed");
                auto stripped = axiom::compile_source(
                    "import cpp;func private_answer:int(x:int){return cpp::abs(x);}"
                    "func main:int(){return private_answer(-42);}");
                axiom::bytecode::strip_function_symbols(stripped);
                axiom::bytecode::write_file(stripped, binary);
                axiom::build_aot(binary, assembly, object, executable, tools);
                require(execute(executable) == 42, "stripped native calls failed");
                for (const auto *failure : {
                         "value x:unsigned int=18446744073709551615; x++;",
                         "value x:unsigned int=0; x--;",
                         "value x:unsigned float=0.0; x-=1.0;",
                         "value x:int=-1; value y:unsigned int=unsigned int(x);",
                         "value x:unsigned int=18446744073709551615; x*=2;"}) {
                    axiom::bytecode::write_file(axiom::compile_source(
                        "func main:int(){" + std::string(failure) + "return 0;}"), binary);
                    axiom::build_aot(binary, assembly, object, executable, tools, false, true);
                    require(execute(executable) != 0, "-O bypassed unsigned runtime checks");
                }
                axiom::bytecode::write_file(program, binary);
                const auto managed_binary = directory / "managed.axbin";
                const auto folded_binary = directory / "folded.axbin";
                axiom::bytecode::write_file(constant_code, folded_binary);
                axiom::build_aot(folded_binary, assembly, object, executable, tools);
                require(execute(executable) == 42, "folded bytecode changed the native result");
                axiom::bytecode::write_file(managed, managed_binary);
                axiom::build_aot(managed_binary, assembly, object, executable, tools);
                require(execute(executable) == 42,
                        "native GC lost a reachable object or failed to reclaim allocations");
                axiom::bytecode::write_file(member_merge, binary);
                for (const bool optimized : {false, true}) {
                    axiom::build_aot(binary, assembly, object, executable, tools, false, optimized);
                    require(execute(executable) == 42, "native member merge changed loop execution");
                }
                axiom::bytecode::write_file(program, binary);
                axiom::build_aot(binary, assembly, object, executable, tools, false, true);
                require(execute(executable) == static_cast<std::uint32_t>(expected),
                        "-O changed valid native arithmetic");
                axiom::bytecode::write_file(
                    axiom::compile_source(
                        "func main:int(){value x:int=9223372036854775807; x++; return x-9223372036854775807;}"),
                    binary);
                axiom::build_aot(binary, assembly, object, executable, tools, false, true);
                require(execute(executable) == 1, "-O still trapped on integer range overflow");
                axiom::bytecode::write_file(
                    axiom::compile_source("func main:int(){value x:int=0; return 1%x;}"), binary);
                axiom::build_aot(binary, assembly, object, executable, tools, false, true);
                require(execute(executable) != 0, "-O removed the divide-by-zero guard");
                for (
                    const auto *failure_source :
                    {"func main:int() { value x:int=9223372036854775807; return x+1; }",
                     "func main:int() { value x:int=9223372036854775807; x++; return 0; }",
                     "func main:int() { value x:int=-9223372036854775808; x--; return 0; }",
                     "func main:int() { value x:int=9223372036854775807; x*=2; return 0; }",
                     "func main:int() { value x:int=0; value y:float=1/x; if y==1.; { return 1; } return 0; }",
                     "func main:int() { value x:int=0; return 1%x; }",
                     "func recurse:int(n:int) { return recurse(n+1); } func main:int() { return recurse(0); }"}) {
                    axiom::bytecode::write_file(axiom::compile_source(failure_source), binary);
                    axiom::build_aot(binary, assembly, object, executable, tools);
                    require(execute(executable) != 0, "native runtime guard failed to trap");
                }
            }
        }
        fs::remove_all(directory);
        std::cout << "native AOT lowering"
                  << (argc >= 3 ? " and actual machine-code execution" : "") << " passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\nArtifacts kept in " << directory.string() << '\n';
        return 1;
    }
}
