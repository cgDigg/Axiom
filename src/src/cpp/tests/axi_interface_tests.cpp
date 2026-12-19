#include "axiom/assembler.hpp"
#include "axiom/language.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

template <class Operation> void rejects(Operation operation, const std::string &message) {
    try {
        operation();
    } catch (const std::exception &error) {
        require(std::string(error.what()).find(message) != std::string::npos,
                "Unexpected diagnostic: " + std::string(error.what()));
        return;
    }
    throw std::runtime_error("Expected failure: " + message);
}
} // namespace

int main() {
    const auto root = std::filesystem::temp_directory_path() /
                      ("axiom-axi-" +
                       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        std::filesystem::create_directories(root);
        const auto main = root / "main.ax";
        const auto compile = [&](const std::string &body) {
            std::ofstream(main) << body;
            return axiom::compile_file(main);
        };
        const auto run = [&](axiom::bytecode::Program program) {
            program = axiom::bytecode::decode(axiom::bytecode::encode(program));
            program = axiom::bytecode::parse_assembly(axiom::bytecode::format_assembly(program));
            axiom::VirtualMachine machine(std::move(program), root);
            return std::get<std::int64_t>(machine.call("main"));
        };
        std::ofstream(root / "axi_math.axi")
            << "// No binary or symbol table is installed yet.\nfunc add:int(a:int,b:int);";
        const auto caller =
            compile("from local import axi_math;func main:int(){return add(20,22);}");
        require(caller.dependencies.size() == 1 &&
                    caller.dependencies[0] == "dimport|axi_math|axi_math.axbin",
                "AXI did not generate a deferred dependency");
        require(run(compile("import axi_math;func main:int(){return 42;}")) == 42,
                "Unused missing AXI library was eagerly loaded");
        rejects(
            [&] {
                (void)run(caller);
            },
            "dynamic library not found");
        std::ofstream(root / "axi_math.symbol") << "INVALID SYMBOL TABLE";
        std::ofstream(root / "axi_math.axbin") << "INVALID BYTECODE";
        require(run(compile("import axi_math;func main:int(){return 42;}")) == 42,
                "Compiler or VM read an unused library instead of AXI");
        std::filesystem::remove(root / "axi_math.symbol");
        std::filesystem::remove(root / "axi_math.axbin");
        rejects(
            [&] {
                (void)compile("import axi_math;func main:int(){return add(\"bad\",1);}");
            },
            "no matching");
        std::ofstream(root / "implementation.ax")
            << "export;func add:public int(a:int,b:int){return a+b;}";
        const auto library = axiom::compile_library_file(root / "implementation.ax");
        axiom::bytecode::write_file(library.program, root / "axi_math.axbin");
        std::ofstream(root / "axi_math.symbol") << library.symbols;
        require(run(caller) == 42, "Deferred AXI library call failed");
        require(run(compile(
                    "import axi_math;import axi_math;func main:int(){return add(20,22);}")) == 42,
                "Repeated AXI imports duplicated declarations");
        require(run(compile("import axi_math;func main:int(){return lib_axi_math$add(20,22);}")) ==
                    42,
                "Explicit library qualifier failed");
        require(
            run(compile(
                "import axi_math;func main:int(){import(\"axi_math.axbin\",\"axi_math\");return add(20,22);}")) ==
                42,
            "Explicit runtime loading failed");
        // A valid source file is sufficient even with an invalid adjacent AXI.
        std::ofstream(root / "axi_math.ax")
            << "export;func add:public int(a:int,b:int){return a+b;}";
        std::ofstream(root / "axi_math.axi") << "THIS IS NOT AN INTERFACE";
        std::filesystem::remove(root / "axi_math.axbin");
        std::filesystem::remove(root / "axi_math.symbol");
        const auto source_caller =
            compile("from local import axi_math;func main:int(){return add(20,22);}");
        require(source_caller.dependencies.empty() && run(source_caller) == 42,
                "Source import unnecessarily required AXI or a binary");
        std::ofstream(root / "supplied.ax") << "func direct:int(){return 42;}";
        require(run(compile("from file import supplied;func main:int(){return direct();}")) == 42,
                "Direct source linkage required AXI");
        std::ofstream(root / "supplied.axi") << "INVALID";
        require(run(compile("from file import supplied;func main:int(){return direct();}")) == 42,
                "Direct source linkage parsed an unrelated AXI");
        std::filesystem::create_directories(root / "interfaces");
        std::ofstream(root / "interfaces/only_iface.axi") << "func answer:int();";
        std::ofstream(main) << "import only_iface;func main:int(){return answer();}";
        require(axiom::compile_file(main, {root / "interfaces"}).dependencies.size() == 1,
                "AXI was not found through the library path");
        std::ofstream(root / "broken.axi") << "func answer:int(){return 42;}";
        rejects(
            [&] {
                (void)compile("import broken;func main:int(){return answer();}");
            },
            "broken.axi");
        std::ofstream(root / "generic.axi") << "func identity:auto(a:auto);";
        rejects(
            [&] {
                (void)compile("import generic;func main:int(){return 0;}");
            },
            "concrete");
        std::cout << "AXI signatures, deferred loading, source precedence and diagnostics passed\n";
        std::filesystem::remove_all(root);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        std::filesystem::remove_all(root);
        return 1;
    }
}
