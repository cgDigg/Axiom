#include "axiom/runtime.h"
#include "axiom/config.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}
}

int main() {
    namespace fs = std::filesystem;
    const auto directory = fs::current_path() / "runtime_library_test";
    const auto source = directory / "program.ax";
    const auto binary = directory / "program.axbin";
    const auto cpp_output = directory / "program.cpp";
    const auto header_output = directory / "program.hpp";

    fs::create_directories(directory);
    try {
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
        require(axiom_core_compile(source.string().c_str(), binary.string().c_str(),
                    error, sizeof(error)) == 0,
            std::string("compile failed: ") + error);

        const char* arguments[] = {"first", "second"};
        std::int64_t result = -1;
        require(axiom_core_run(binary.string().c_str(), 2, arguments, &result,
                    error, sizeof(error)) == 0,
            std::string("run failed: ") + error);
        require(result == 2, "the VM did not receive the supplied argument list");

        require(axiom_core_generate_aot(binary.string().c_str(), cpp_output.string().c_str(),
                    header_output.string().c_str(), error, sizeof(error)) == 0,
            std::string("AOT generation failed: ") + error);
        require(fs::exists(cpp_output) && fs::exists(header_output),
            "AOT output files were not created");

        require(axiom_core_compile("", binary.string().c_str(), error, sizeof(error)) != 0,
            "an empty source path should fail");
        require(error[0] != '\0', "a failed call should describe the error");
    } catch (const std::exception& error) {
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
