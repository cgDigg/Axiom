#include "core_header_checks.h"
#include "axiom/config.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}
} // namespace

int main() {
    namespace fs = std::filesystem;
    const auto directory = fs::current_path() / "runtime_library_test";
    const auto source = directory / "program.ax";
    const auto binary = directory / "program.axbin";
    auto assembly_output = directory / "program";
    assembly_output.replace_extension(axiom_core_aot_assembly_extension());
#if defined(_WIN32)
    const auto object_output = directory / "program.obj";
#else
    const auto object_output = directory / "program.o";
#endif
    const auto linked_output = directory / "program.fake";

    fs::create_directories(directory);
    try {
        require(check_core_header() == 0, "public C++ header entry check failed");
        {
            std::ofstream stream(source);
            stream << "import os;\n"
                      "func main:int() {\n"
                      "    value arguments:List<str> = os::argv();\n"
                      "    return arguments.size();\n"
                      "}\n";
        }

        char error[1024]{};
        require(std::string(axiom_core_version()) == VERSION,
                std::string("unexpected core version: ") + axiom_core_version());
        require(axiom_core_compile(source.string().c_str(), binary.string().c_str(), error,
                                   sizeof(error)) == 0,
                std::string("compile failed: ") + error);

        const char *arguments[] = {"first", "second"};
        std::int64_t result = -1;
        require(axiom_core_run(binary.string().c_str(), 2, arguments, &result, error,
                               sizeof(error)) == 0,
                std::string("run failed: ") + error);
        require(result == 2, "the VM did not receive the supplied argument list");

        require(std::string(axiom_core_aot_assembly_syntax()) == "masm" ||
                    std::string(axiom_core_aot_assembly_syntax()) == "gas",
                "AxiomCore returned an invalid assembly syntax");
        require(axiom_core_generate_aot(binary.string().c_str(), assembly_output.string().c_str(),
                                        object_output.string().c_str(),
                                        linked_output.string().c_str(), AXIOM_TEST_ASSEMBLER,
                                        AXIOM_TEST_LINKER, 0, 0, error, sizeof(error)) == 0,
                std::string("native os generation failed: ") + error);
        {
            std::ifstream assembly(assembly_output);
            const std::string code{std::istreambuf_iterator<char>(assembly), {}};
            require(code.find("axiom_native_builtin_62") != std::string::npos &&
                        code.find("axiom_aot_execute") == std::string::npos,
                    "os.argv must call the entity native library without a VM fallback");
        }
        {
            std::ofstream stream(source);
            stream << "func main:int() {\n"
                      "    return 42;\n"
                      "}\n";
        }
        require(axiom_core_compile(source.string().c_str(), binary.string().c_str(), error,
                                   sizeof(error)) == 0,
                std::string("scalar compile failed: ") + error);
        require(axiom_core_generate_aot(binary.string().c_str(), assembly_output.string().c_str(),
                                        object_output.string().c_str(),
                                        linked_output.string().c_str(), AXIOM_TEST_ASSEMBLER,
                                        AXIOM_TEST_LINKER, 0, 0, error, sizeof(error)) == 0,
                std::string("AOT generation failed: ") + error);
        require(fs::exists(assembly_output) && fs::exists(object_output) &&
                    fs::exists(linked_output),
                "AOT assembly pipeline outputs were not created");

        require(axiom_core_compile("", binary.string().c_str(), error, sizeof(error)) != 0,
                "an empty source path should fail");
        require(error[0] != '\0', "a failed call should describe the error");
    } catch (const std::exception &error) {
        fs::remove_all(directory);
        std::cerr << "runtime library test: " << error.what() << '\n';
        return 1;
    } catch (...) {
        fs::remove_all(directory);
        std::cerr << "runtime library test: unknown failure\n";
        return 1;
    }
    fs::remove_all(directory);
    return 0;
}
