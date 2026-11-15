#include "axiom/aot.hpp"
#include "axiom/language.hpp"
#include "axiom/os_radom.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <thread>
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

void in_range(std::int64_t value, std::int64_t bound) {
    require(value >= 0 && value < bound, "os.radom result is outside 0..bound-1");
}

void generator_tests() {
    using namespace axiom::detail;
    require(os_radom_mix(0) == 0, "SplitMix64 zero vector failed");
    require(os_radom_mix(UINT64_C(0x9e3779b97f4a7c15)) == UINT64_C(0xe220a8397b1dcdaf),
            "SplitMix64 first vector failed");
    require(os_radom_mix(UINT64_C(0x3c6ef372fe94f82a)) == UINT64_C(0x6e789e6aa1b965f4),
            "SplitMix64 second vector failed");
    require(os_radom_sample(1,
                            [] {
                                return std::uint64_t{0};
                            }) == 0,
            "bound 1 must always return zero");
    std::uint64_t sequence[]{0, 5, 6};
    std::size_t calls{};
    require(os_radom_sample(10,
                            [&] {
                                require(calls < 3,
                                        "rejection sampling failed to accept a valid value");
                                return sequence[calls++];
                            }) == 6 &&
                calls == 3,
            "rejection sampling did not discard the incomplete bucket");
    require(os_radom_sample(10,
                            [] {
                                return (std::uint64_t{1} << 32) | 5;
                            }) == 1,
            "sampling discarded the high 32 bits");
    require(os_radom_sample(4294967295LL,
                            [] {
                                return UINT64_C(4294967294);
                            }) == 4294967294LL,
            "unsigned 32-bit upper boundary was truncated");
    require(os_radom_sample(4294967295LL,
                            [] {
                                return UINT64_MAX;
                            }) == 0,
            "sampling narrowed a full unsigned 64-bit value");
    require(os_radom_sample(256,
                            [] {
                                return UINT64_MAX;
                            }) == 255,
            "power-of-two reduction failed");
    for (const auto bound :
         {std::int64_t{0}, std::int64_t{-1}, std::int64_t{4294967296LL},
          std::numeric_limits<std::int64_t>::min(), std::numeric_limits<std::int64_t>::max()}) {
        bool consumed{};
        bool rejected{};
        try {
            (void)os_radom_sample(bound, [&] {
                consumed = true;
                return std::uint64_t{7};
            });
        } catch (const std::invalid_argument &) {
            rejected = true;
        }
        require(rejected && !consumed, "invalid bounds must fail before consuming generator state");
    }
    // The atomic cursor gives each thread a distinct 64-bit state; SplitMix64
    // is a permutation. Test that property, not a flaky distribution heuristic.
    std::vector<std::uint64_t> outputs(8 * 256);
    std::vector<std::thread> threads;
    for (std::size_t index = 0; index < 8; ++index) {
        threads.emplace_back([&, index] {
            for (std::size_t item = 0; item < 256; ++item)
                outputs[index * 256 + item] = os_radom_next();
        });
    }
    for (auto &thread : threads)
        thread.join();
    std::sort(outputs.begin(), outputs.end());
    require(std::adjacent_find(outputs.begin(), outputs.end()) == outputs.end(),
            "concurrent state update was lost");
}

class Library {
  public:
    explicit Library(const std::filesystem::path &path) {
#ifdef _WIN32
        handle_ = LoadLibraryW(path.c_str());
#else
        handle_ = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
        require(handle_ != nullptr, "cannot load radom AOT library");
    }

    ~Library() {
#ifdef _WIN32
        FreeLibrary(handle_);
#else
        dlclose(handle_);
#endif
    }

    std::int64_t sample(std::int64_t bound) {
#ifdef _WIN32
        auto pointer = GetProcAddress(handle_, "_Fsampleii");
#else
        auto pointer = dlsym(handle_, "_Fsampleii");
#endif
        require(pointer != nullptr, "native sampler export missing");
        return reinterpret_cast<std::int64_t (*)(std::int64_t)>(pointer)(bound);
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
            "cannot start radom AOT test");
    const auto waited = WaitForSingleObject(process.hProcess, 10000);
    if (waited != WAIT_OBJECT_0)
        TerminateProcess(process.hProcess, 1);
    DWORD status{};
    const auto queried = GetExitCodeProcess(process.hProcess, &status);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    require(waited == WAIT_OBJECT_0 && queried != FALSE, "radom AOT test timed out");
    return static_cast<int>(status);
#else
    const auto child = fork();
    require(child >= 0, "cannot fork radom AOT test");
    if (child == 0) {
        execl(executable.c_str(), executable.c_str(), static_cast<char *>(nullptr));
        _exit(127);
    }
    int status{};
    require(waitpid(child, &status, 0) == child, "cannot wait for radom AOT test");
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

void reject_source(const std::string &source) {
    try {
        (void)axiom::compile_source(source);
    } catch (const axiom::SourceError &) {
        return;
    }
    throw std::runtime_error("invalid os.radom source was accepted: " + source);
}
} // namespace

int main(int argc, char **argv) {
    namespace fs = std::filesystem;
    const auto directory =
        fs::temp_directory_path() /
        ("axiom_os_radom_" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        fs::create_directories(directory);
        generator_tests();
        const auto fixture = fs::path(AXIOM_TEST_SOURCE_DIR) / "tools/tests/os_radom.ax";
        const auto artifacts = axiom::compile_library_file(fixture);
        auto program =
            axiom::bytecode::decode(axiom::bytecode::encode(axiom::compile_file(fixture)));
        require(program.dependencies.empty(), "virtual os.radom cannot require a C extension");
        for (const auto &[symbol, id] : {std::pair{"_NI_Cos_____Fargvsl", 62u},
                                         {"_NI_Cos_____Fplatforms", 63u},
                                         {"_NI_Cos_____Fcommandsi", 64u},
                                         {"_NI_Cos_____Fradomii", 65u}}) {
            auto function = std::find_if(program.functions.begin(), program.functions.end(),
                                         [&](const auto &value) {
                                             return value.symbol == symbol;
                                         });
            require(function != program.functions.end() && function->flags == (0x80000000u | id),
                    std::string("native ID/signature changed: ") + symbol);
        }
        axiom::VirtualMachine vm(program);
        require(std::get<std::int64_t>(vm.call("main")) == 42, "VM range checks failed");
        for (const auto bound : {1LL, 2LL, 10LL, 256LL, 65537LL, 4294967295LL}) {
            for (unsigned sample = 0; sample < 128; ++sample)
                in_range(std::get<std::int64_t>(vm.call("sample", {std::int64_t{bound}})), bound);
        }
        for (const auto bound : {0LL, -1LL, 4294967296LL}) {
            bool rejected{};
            try {
                (void)vm.call("sample", {std::int64_t{bound}});
            } catch (const axiom::SourceError &error) {
                require(error.message().find("1..4294967295") != std::string::npos,
                        error.message());
                rejected = true;
            }
            require(rejected, "VM accepted an invalid bound");
        }
        for (const auto *call : {"os::radom()", "os::radom(1, 2)", "os::radom(1.)",
                                 "os::radom(true)", "os::radom(\"10\")"})
            reject_source(std::string("import os; func main:int() { return ") + call + "; }");
        reject_source("func main:int() { return os::radom(10); }");
        reject_source(
            "import os; func f:const int() { return os::radom(10); } func main:int() { return 0; }");

        const auto assembly_text = axiom::generate_aot(program).assembly;
        require(assembly_text.find("axiom_native_builtin_65") != std::string::npos,
                "native sampler call was not emitted");
        require(assembly_text.find("axiom_aot_execute") == std::string::npos,
                "radom must not use VM AOT");
        auto spoofed = program;
        for (auto &function : spoofed.functions)
            if (function.symbol == "_NI_Cos_____Fradomii")
                function.symbol = "_NI_Cos_____Fradomfi";
        bool spoof_rejected{};
        try {
            (void)axiom::generate_aot(spoofed);
        } catch (const axiom::SourceError &) {
            spoof_rejected = true;
        }
        require(spoof_rejected, "AOT trusted a builtin ID without checking its full signature");

        if (argc >= 3) {
            auto binary = directory / "radom.axbin";
            auto assembly = directory / "radom";
            assembly.replace_extension(
                axiom::assembly_file_extension(axiom::configured_assembly_syntax()));
            auto object = directory / "radom";
            object.replace_extension(axiom::object_file_extension());
#ifdef _WIN32
            const auto executable = directory / "radom.exe";
            const auto library_path = directory / "radom.dll";
#elif defined(__APPLE__)
            const auto executable = directory / "app";
            const auto library_path = directory / "radom.dylib";
#else
            const auto executable = directory / "app";
            const auto library_path = directory / "radom.so";
#endif
            const axiom::AotToolchain tools{argv[1], argv[2], axiom::AotToolchainFlavor::system};
            axiom::bytecode::write_file(program, binary);
            axiom::build_aot(binary, assembly, object, executable, tools);
            require(run(executable) == 42, "native AOT range checks failed");
            axiom::bytecode::write_file(artifacts.program, binary);
            std::ofstream(directory / "radom.symbol") << artifacts.symbols;
            axiom::build_aot(binary, assembly, object, library_path, tools, true);
            {
                Library library(library_path);
                for (const auto bound : {1LL, 2LL, 10LL, 256LL, 65537LL, 4294967295LL})
                    for (unsigned sample = 0; sample < 128; ++sample)
                        in_range(library.sample(bound), bound);
            }
            // Native guard failures terminate the process, so use child EXEs
            // instead of making invalid DLL calls inside the test runner.
            fs::remove(directory / "radom.symbol");
            for (const auto bound : {"0", "-1", "4294967296"}) {
                const auto source =
                    std::string("import os; func main:int() { return os::radom(") + bound + "); }";
                axiom::bytecode::write_file(axiom::compile_source(source), binary);
                axiom::build_aot(binary, assembly, object, executable, tools);
                require(run(executable) == 1, "native AOT accepted an invalid bound");
            }
        }
        fs::remove_all(directory);
        std::cout << "os.radom regression passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\nArtifacts kept in " << directory << '\n';
        return 1;
    }
}
