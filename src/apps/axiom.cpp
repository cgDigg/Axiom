#include "axiom/cli.hpp"
#include "axiom/language.hpp"
#include "axiom/jit.hpp"
#include <iostream>
#include <limits>

int main(int argc, char **argv) {
    try {
        bool jit_only = false, vm_only = false, literal = false;
        std::filesystem::path path;
        std::vector<std::string> arguments;
        for (int n = 1; n < argc; ++n) {
            const std::string arg = argv[n];
            if (!path.empty()) {
                arguments.push_back(arg);
                continue;
            }
            if (!literal && arg == "--version")
                return axiom::cli::print_version("axiom");
            if (!literal && arg == "--silent")
                continue;
            if (!literal && arg == "--") {
                literal = true;
                continue;
            }
            if (!literal && (arg == "--jit-only" || arg == "--just-jit")) {
                jit_only = true;
                continue;
            }
            if (!literal && arg == "--vm") {
                vm_only = true;
                continue;
            }
            if (!literal && arg.starts_with("--"))
                throw std::runtime_error("unknown runtime option: " + arg +
                                         "; runtime options must precede the input file");
            path = arg;
        }
        if (jit_only && vm_only)
            throw std::runtime_error("--vm and --jit-only are mutually exclusive");
        if (path.empty()) {
            std::cerr
                << "usage: axiom [--silent] [--version] [--vm|--jit-only|--just-jit] input.axbin [arguments...]\n";
            return 2;
        }
        if (path.extension() != ".axbin")
            throw std::runtime_error("Axiom requires an .axbin input file");
        auto program = axiom::bytecode::read_file(path);
        const auto directory = std::filesystem::absolute(path).parent_path();
        auto value =
            vm_only ? axiom::VirtualMachine(std::move(program), directory, std::move(arguments))
                          .call("main")
                    : axiom::ExecutionEngine(std::move(program), directory, std::move(arguments),
                                             jit_only)
                          .call("main");
        if (std::holds_alternative<std::monostate>(value))
            return 0;
        if (auto *code = std::get_if<std::int64_t>(&value)) {
            if (*code < std::numeric_limits<int>::min() || *code > std::numeric_limits<int>::max())
                throw std::runtime_error("main exit value is outside the process exit-code range");
            return static_cast<int>(*code);
        }
        throw std::runtime_error("main must return int, byte, or void");
    } catch (const std::exception &error) {
        std::cerr << "runtime error: " << error.what() << '\n';
        return 1;
    }
}
