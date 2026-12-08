#include "axiom/aot.hpp"
#include "axiom/language.hpp"
#include <iostream>
#include <sstream>
#include <stdexcept>

int main() {
    try {
        auto program = axiom::compile_source(
            "import std;func main:int(){return ioput::byte_int(ioput::int_byte(42));}");
        if (std::get<std::int64_t>(axiom::VirtualMachine(program).call("main")) != 42)
            throw std::runtime_error("restored ioput conversion failed");
        // Old named bytecode keeps the same native IDs and remains executable.
        for (auto &function : program.functions) {
            if (function.name == "int_byte")
                function.symbol = "_NI_Cobject_____Fint_byteiy";
            if (function.name == "byte_int")
                function.symbol = "_NI_Cobject_____Fbyte_intyi";
        }
        program = axiom::bytecode::decode(axiom::bytecode::encode(program));
        if (std::get<std::int64_t>(axiom::VirtualMachine(program).call("main")) != 42)
            throw std::runtime_error("legacy native IDs changed");
        (void)axiom::generate_aot(program);
        for (const auto *source :
             {"import std;func main:int(){return object::byte_int((byte)42);}",
              "import std;func main:int(){return std::object::byte_int((byte)42);}"}) {
            bool rejected = false;
            try {
                (void)axiom::compile_source(source);
            } catch (const axiom::SourceError &) {
                rejected = true;
            }
            if (!rejected)
                throw std::runtime_error("removed object namespace remains accessible");
        }
        auto io = axiom::compile_source(
            "import std;func main:int(){value s:string=ioput::input(\">\"S);ioput::printf(s);return (int)s;}");
        std::istringstream input("42\n");
        std::ostringstream output;
        auto *old_input = std::cin.rdbuf(input.rdbuf());
        auto *old_output = std::cout.rdbuf(output.rdbuf());
        std::int64_t result{};
        try {
            result = std::get<std::int64_t>(axiom::VirtualMachine(io).call("main"));
        } catch (...) {
            std::cin.rdbuf(old_input);
            std::cout.rdbuf(old_output);
            throw;
        }
        std::cin.rdbuf(old_input);
        std::cout.rdbuf(old_output);
        if (result != 42 || output.str() != ">42")
            throw std::runtime_error("restored ioput input/output failed");
        std::cout << "standard namespace and native compatibility checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
