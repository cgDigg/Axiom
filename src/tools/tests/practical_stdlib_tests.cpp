#include "axiom/aot.hpp"
#include "axiom/language.hpp"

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
void require(bool condition, const std::string &message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

int execute(const std::filesystem::path &executable) {
#ifdef _WIN32
    auto command = L"\"" + executable.wstring() + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    require(CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE,
                           CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process) != FALSE,
            "cannot start AOT test");
    const auto waited = WaitForSingleObject(process.hProcess, 10000);
    if (waited != WAIT_OBJECT_0) {
        TerminateProcess(process.hProcess, 1);
    }
    DWORD status{};
    const auto read = GetExitCodeProcess(process.hProcess, &status);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    require(waited == WAIT_OBJECT_0 && read != FALSE, "AOT test timed out");
    return static_cast<int>(status);
#else
    const auto child = fork();
    require(child >= 0, "fork failed");
    if (child == 0) {
        execl(executable.c_str(), executable.c_str(), static_cast<char *>(nullptr));
        _exit(127);
    }
    int status{};
    require(waitpid(child, &status, 0) == child, "waitpid failed");
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}
} // namespace

int main(int argc, char **argv) {
    namespace fs = std::filesystem;
    const auto root = fs::path(AXIOM_TEST_SOURCE_DIR);
    const auto fixture = root / "tools/tests/practical_stdlib.ax";
    const auto directory =
        fs::temp_directory_path() /
        ("axiom_practical_std_" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto library_directory = directory / "std";
    fs::create_directories(library_directory);
    try {
        auto compiled = axiom::compile_file(fixture, {root / "std"});
        axiom::VirtualMachine vm(axiom::bytecode::decode(axiom::bytecode::encode(compiled)));
        require(std::get<std::int64_t>(vm.call("main")) == 42, "source library fixture failed");
        for (const auto &[function, message] :
             {std::pair{"invalid_slice", "Text.slice: invalid range"},
              {"invalid_find", "Text.find: invalid start"},
              {"invalid_replace", "Text.replace: empty needle"},
              {"invalid_clamp", "Numbers.clamp: lower exceeds upper"},
              {"invalid_minimum", "Numbers.minimum: empty list"},
              {"invalid_mean", "Numbers.mean: empty list"},
              {"empty_stack", "IntStack.peek: empty stack"},
              {"empty_queue", "StringQueue.peek: empty queue"}}) {
            bool rejected{};
            try {
                (void)vm.call(function);
            } catch (const axiom::SourceError &error) {
                rejected = error.original_message() == message;
            }
            require(rejected, std::string("missing validation: ") + function);
        }

        // Compile each module separately, then import only its symbols/binary.
        for (const auto *module : {"text", "numbers", "collections"}) {
            const auto artifacts =
                axiom::compile_library_file(root / "std" / (std::string(module) + ".ax"));
            axiom::bytecode::write_file(artifacts.program,
                                        library_directory / (std::string(module) + ".axbin"));
            std::ofstream(library_directory / (std::string(module) + ".symbol"))
                << artifacts.symbols;
        }
        auto linked = axiom::compile_file(fixture, {library_directory});
        require(linked.dependencies.size() == 3, "binary libraries were not imported");
        require(std::get<std::int64_t>(
                    axiom::VirtualMachine(linked, library_directory).call("main")) == 42,
                "binary-only libraries changed behavior");
        const auto binary = library_directory / "application.axbin";
        axiom::bytecode::write_file(linked, binary);
        auto assembly = library_directory / "application";
        assembly.replace_extension(
            axiom::assembly_file_extension(axiom::configured_assembly_syntax()));
        axiom::generate_aot_file(binary, assembly);
        if (argc >= 3) {
            auto object = library_directory / "application";
            object.replace_extension(axiom::object_file_extension());
#ifdef _WIN32
            const auto executable = library_directory / "application.exe";
#else
            const auto executable = library_directory / "application";
#endif
            axiom::build_aot(binary, assembly, object, executable,
                             {argv[1], argv[2], axiom::AotToolchainFlavor::system});
            require(execute(executable) == 42, "native AOT libraries disagree with VM");
        }
        fs::remove_all(directory);
        std::cout << "practical standard-library regression passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\nArtifacts kept in " << directory << '\n';
        return 1;
    }
}
