#include "axiom/aot.hpp"
#include "axiom/language.hpp"
#include "axiom/os_sleep.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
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
void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

template <class Operation> void delayed(Operation operation) {
    const auto start = std::chrono::steady_clock::now();
    operation();
    require(std::chrono::steady_clock::now() - start >= std::chrono::milliseconds{25},
            "sleep returned before the requested milliseconds elapsed");
}

template <class Operation> void immediate(Operation operation) {
    const auto start = std::chrono::steady_clock::now();
    operation();
    // Generous watchdog: do not assert exact timing on a loaded machine.
    require(std::chrono::steady_clock::now() - start < std::chrono::seconds{5},
            "zero or invalid duration unexpectedly blocked");
}

class Library {
  public:
    explicit Library(const std::filesystem::path &path) {
#ifdef _WIN32
        handle_ = LoadLibraryW(path.c_str());
#else
        handle_ = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
        require(handle_ != nullptr, "cannot load sleep AOT library");
    }

    ~Library() {
#ifdef _WIN32
        FreeLibrary(handle_);
#else
        dlclose(handle_);
#endif
    }

    void wait(std::int64_t milliseconds) {
#ifdef _WIN32
        auto pointer = GetProcAddress(handle_, "_Fwaitiv");
#else
        auto pointer = dlsym(handle_, "_Fwaitiv");
#endif
        require(pointer != nullptr, "native sleep wrapper export missing");
        reinterpret_cast<void (*)(std::int64_t)>(pointer)(milliseconds);
    }

  private:
#ifdef _WIN32
    HMODULE handle_{};
#else
    void *handle_{};
#endif
};

int run(const std::filesystem::path &executable) {
#ifdef _WIN32
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    require(CreateProcessW(executable.c_str(), nullptr, nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                           nullptr, nullptr, &startup, &process) != FALSE,
            "cannot start sleep AOT test");
    const auto waited = WaitForSingleObject(process.hProcess, 10000);
    if (waited != WAIT_OBJECT_0)
        TerminateProcess(process.hProcess, 1);
    DWORD status{};
    const auto queried = GetExitCodeProcess(process.hProcess, &status);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    require(waited == WAIT_OBJECT_0 && queried != FALSE, "sleep AOT test timed out");
    return static_cast<int>(status);
#else
    const auto child = fork();
    require(child >= 0, "cannot fork sleep AOT test");
    if (child == 0) {
        execl(executable.c_str(), executable.c_str(), static_cast<char *>(nullptr));
        _exit(127);
    }
    int status{};
    require(waitpid(child, &status, 0) == child, "cannot wait for sleep AOT test");
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

void reject(const std::string &source) {
    try {
        (void)axiom::compile_source(source);
    } catch (const axiom::SourceError &) {
        return;
    }
    throw std::runtime_error("invalid sleep source was accepted: " + source);
}
} // namespace

int main(int argc, char **argv) {
    namespace fs = std::filesystem;
    const auto directory =
        fs::temp_directory_path() /
        ("axiom_os_sleep_" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        fs::create_directories(directory);
        require(axiom::detail::os_sleep_duration(0).count() == 0,
                "zero duration conversion failed");
        require(axiom::detail::os_sleep_duration(4294967296LL).count() == 4294967296LL,
                "large duration was narrowed to 32 bits");
        for (const auto duration :
             {std::int64_t{-1}, std::int64_t{4294967297LL},
              std::numeric_limits<std::int64_t>::min(), std::numeric_limits<std::int64_t>::max()}) {
            bool rejected{};
            try {
                (void)axiom::detail::os_sleep_duration(duration);
            } catch (const std::invalid_argument &) {
                rejected = true;
            }
            require(rejected, "invalid host duration was accepted");
        }
        const auto fixture = fs::path(AXIOM_TEST_SOURCE_DIR) / "tools/tests/os_sleep.ax";
        const auto artifacts = axiom::compile_library_file(fixture);
        auto program =
            axiom::bytecode::decode(axiom::bytecode::encode(axiom::compile_file(fixture)));
        require(program.dependencies.empty(), "sleep should be a virtual os builtin");
        for (const auto &[symbol, id] : {std::pair{"_NI_Cos_____Fargvsl", 62u},
                                         {"_NI_Cos_____Fplatforms", 63u},
                                         {"_NI_Cos_____Fcommandsi", 64u},
                                         {"_NI_Cos_____Fradomii", 65u},
                                         {"_NI_Cos_____Fsleepiv", 66u}}) {
            auto function = std::find_if(program.functions.begin(), program.functions.end(),
                                         [&](const auto &item) {
                                             return item.symbol == symbol;
                                         });
            require(function != program.functions.end() && function->flags == (0x80000000u | id),
                    std::string("builtin ID/signature changed: ") + symbol);
        }
        axiom::VirtualMachine vm(program);
        delayed([&] {
            require(std::get<std::int64_t>(vm.call("main")) == 42, "VM sleep fixture failed");
        });
        delayed([&] {
            require(std::holds_alternative<std::monostate>(vm.call("wait", {std::int64_t{25}})),
                    "sleep must return void");
        });
        immediate([&] {
            (void)vm.call("wait", {std::int64_t{0}});
        });
        for (const auto duration : {-1LL, 4294967297LL}) {
            immediate([&] {
                bool rejected{};
                try {
                    (void)vm.call("wait", {std::int64_t{duration}});
                } catch (const axiom::SourceError &error) {
                    require(error.message().find("0..4294967296") != std::string::npos,
                            error.message());
                    rejected = true;
                }
                require(rejected, "VM accepted an invalid duration");
            });
        }
        for (const auto *call : {"os::sleep()", "os::sleep(1, 2)", "os::sleep(1.)",
                                 "os::sleep(true)", "os::sleep(\"25\")"})
            reject(std::string("import os; func main:int() { ") + call + "; return 0; }");
        reject("func main:int() { os::sleep(0); return 0; }");
        reject("import os; func main:int() { value result:int = os::sleep(0); return result; }");
        reject(
            "import os; func pause:const void() { os::sleep(0); } func main:int() { return 0; }");
        auto wide = axiom::compile_source(
            "import os; func main:int() { os::sleep(4294967296); return 0; }");
        (void)axiom::generate_aot(wide); // Check maximum duration without waiting 49 days.
        const auto text = axiom::generate_aot(program).assembly;
        require(text.find("axiom_native_builtin_66") != std::string::npos,
                "native sleep call missing");
        require(text.find("axiom_aot_execute") == std::string::npos, "sleep must not use VM AOT");
        if (argc >= 3) {
            auto binary = directory / "sleep.axbin";
            auto assembly = directory / "sleep";
            assembly.replace_extension(
                axiom::assembly_file_extension(axiom::configured_assembly_syntax()));
            auto object = directory / "sleep";
            object.replace_extension(axiom::object_file_extension());
#ifdef _WIN32
            const auto executable = directory / "sleep.exe";
            const auto library_path = directory / "sleep.dll";
#elif defined(__APPLE__)
            const auto executable = directory / "app";
            const auto library_path = directory / "sleep.dylib";
#else
            const auto executable = directory / "app";
            const auto library_path = directory / "sleep.so";
#endif
            const axiom::AotToolchain tools{argv[1], argv[2], axiom::AotToolchainFlavor::system};
            axiom::bytecode::write_file(program, binary);
            axiom::build_aot(binary, assembly, object, executable, tools);
            delayed([&] {
                require(run(executable) == 42, "native sleep fixture failed");
            });
            axiom::bytecode::write_file(artifacts.program, binary);
            std::ofstream(directory / "sleep.symbol") << artifacts.symbols;
            axiom::build_aot(binary, assembly, object, library_path, tools, true);
            {
                Library library(library_path);
                delayed([&] {
                    library.wait(25);
                });
                immediate([&] {
                    library.wait(0);
                });
            }
            fs::remove(directory / "sleep.symbol");
            axiom::bytecode::write_file(
                axiom::compile_source("import os; func main:int() { os::sleep(-1); return 0; }"),
                binary);
            axiom::build_aot(binary, assembly, object, executable, tools);
            immediate([&] {
                require(run(executable) == 1, "native negative duration guard failed");
            });
        }
        fs::remove_all(directory);
        std::cout << "os.sleep regression passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\nArtifacts kept in " << directory << '\n';
        return 1;
    }
}
