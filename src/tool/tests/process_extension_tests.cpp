#include "axiom/language.hpp"
#include "axiom_process.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
void require(bool condition, const std::string &message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

std::string literal(const std::string &value) {
    std::string result = "\"";
    for (const auto character : value) {
        if (character == '\\' || character == '"') {
            result += '\\';
        }
        result += character;
    }
    return result + '"';
}
} // namespace

int main() {
    namespace fs = std::filesystem;
    const auto root = fs::path(AXIOM_TEST_SOURCE_DIR);
    const auto directory =
        fs::temp_directory_path() /
        ("axiom_process_test_" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(directory / "include");
    const auto probe = fs::path(AXIOM_PROCESS_TEST_PROBE).generic_string();
    const auto command = '"' + probe + '"';
    const auto marker = directory / "started.txt";
    try {
        require(_Frunsi(command.c_str()) == 23, "C++ extension did not normalize the exit code");
        require(_Frunsi("") == -1 && _Frunsi(nullptr) == -1, "empty/null command accepted");
        require(!_Fstartsb("") && !_Fstartsb(nullptr) &&
                    !_Fstartsb((directory / "missing").string().c_str()),
                "missing executable was reported as started");

        fs::copy_file(AXIOM_PROCESS_TEST_LIBRARY,
                      directory / fs::path(AXIOM_PROCESS_TEST_LIBRARY).filename());
        fs::copy_file(root / "std/native/include/axiom_process.hpp",
                      directory / "include/axiom_process.hpp");
        fs::copy_file(root / "std/process.ax", directory / "process.ax");
        const auto application = directory / "app.ax";
        std::ofstream output(application);
        output << "import process;\nfunc main:int() {\n    return std::Process::run("
               << literal(command) << ");\n}\n";
        output << "func invalid:int() { return std::Process::run(\"echo safe\\0ignored\"); }\n";
        output << "func launch:bool() { return std::Process::start(" << literal(probe) << "); }\n";
        output.close();
        auto compiled = axiom::compile_file(application, {directory});
        axiom::VirtualMachine vm(compiled, directory);
        require(std::get<std::int64_t>(vm.call("main")) == 23, "Axiom Process.run wrapper failed");
        bool rejected{};
        try {
            (void)vm.call("invalid");
        } catch (const axiom::SourceError &error) {
            rejected = error.original_message().find("embedded NUL") != std::string::npos;
        }
        require(rejected, "NUL command was truncated instead of rejected");
        (void)vm.call("validate", {std::string("echo 0")});
        const auto artifacts = axiom::compile_library_file(directory / "process.ax", {directory});
        axiom::bytecode::write_file(artifacts.program, directory / "process.axbin");
        std::ofstream(directory / "process.symbol") << artifacts.symbols;
        fs::remove(directory / "process.ax");
        {
            std::ofstream direct(application, std::ios::app);
            direct << "import axiom_process;\nfunc direct:int() { return axiom_process::run("
                   << literal(command) << "); }\n";
        }
        auto binary = axiom::compile_file(application, {directory});
        {
            axiom::VirtualMachine linked(axiom::bytecode::decode(axiom::bytecode::encode(binary)),
                                         directory);
            require(std::get<std::int64_t>(linked.call("main")) == 23,
                    "binary Process wrapper did not load its transitive C extension");
            require(std::get<std::int64_t>(linked.call("direct")) == 23,
                    "direct and transitive C-extension dependency indices were not relocated");
        }
        auto invalid = artifacts.program;
        invalid.dependencies[0] = "missing-extension.so";
        bool missing_rejected{};
        try {
            axiom::VirtualMachine unavailable(std::move(invalid), directory);
        } catch (const axiom::SourceError &error) {
            missing_rejected =
                error.original_message().find("cannot load C extension") != std::string::npos;
        }
        require(missing_rejected, "missing native dependency was not diagnosed");
#ifdef _WIN32
        require(_putenv_s("AXIOM_PROCESS_TEST_MARKER", marker.string().c_str()) == 0,
                "cannot set probe marker");
#else
        require(setenv("AXIOM_PROCESS_TEST_MARKER", marker.c_str(), 1) == 0,
                "cannot set probe marker");
#endif
        require(std::get<bool>(vm.call("launch")), "Axiom Process.start wrapper failed");
        bool started{};
        for (int attempt = 0; attempt < 100; ++attempt) {
            if (fs::is_regular_file(marker)) {
                std::ifstream input(marker);
                std::string text;
                input >> text;
                if (text == "started") {
                    started = true;
                    break;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        require(started, "asynchronous child did not run");
#ifdef _WIN32
        (void)_putenv_s("AXIOM_PROCESS_TEST_MARKER", "");
#else
        (void)unsetenv("AXIOM_PROCESS_TEST_MARKER");
#endif
        std::cout << "process C++ extension and Axiom wrapper passed\n";
        // vm keeps the copied library loaded until this scope ends on Windows.
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\nArtifacts kept in " << directory << '\n';
        return 1;
    }
    fs::remove_all(directory);
    return 0;
}
