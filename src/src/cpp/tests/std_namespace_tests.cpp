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
        auto check = [](std::string_view source) {
            auto compiled = axiom::compile_source(source);
            if (std::get<std::int64_t>(axiom::VirtualMachine(compiled).call("main")) != 42)
                throw std::runtime_error("using or batch declaration result mismatch");
            (void)axiom::generate_aot(compiled);
        };
        auto reject = [](std::string_view source, std::initializer_list<std::string_view> expected) {
            try {
                (void)axiom::compile_source(source);
            } catch (const axiom::SourceError &error) {
                for (const auto text : expected)
                    if (error.message().find(text) == std::string::npos)
                        throw std::runtime_error(error.message());
                return;
            }
            throw std::runtime_error("invalid using or variable declaration accepted");
        };
        check(R"AX(
namespace api {
    func add:int(a:int,b:int){return a+b;}
    class Box {
        value x,y:public int=20,22;
        func init:void(){}
        func total:int(){return self.x+self.y;}
    }
}
using api;
const first,second:int=20,22;
func main:int(){
    value a,b:int=first,second;
    value c,d:int;
    c=a;
    d=b;
    value obj:Box=Box();
    if obj.total()!=42;{return 1;}
    return add(c,d);
}
)AX");
        check(R"AX(namespace api {func answer:int(){return 42;}}
func main:int(){using api;return answer();})AX");
        check(R"AX(namespace api {model<T> class Box {
value item:public T;func init:void(x:T){self.item=x;}}}
using api;
func main:int(){value b:Box<int>=Box<int>(42);return b.item;})AX");
        reject("namespace A{func x:int(){return 1;}}namespace B{func x:int(){return 2;}}"
               "using A;using B;func main:int(){return x();}",
               {"ambiguous", "A::x", "B::x", "using A", "using B"});
        reject("namespace A{func x:int(a:int){return a;}}using A;func main:int(){return x(true);}",
               {"using A", "A::x", "nsp_A_x"});
        reject("namespace A{class Box{func init:void(){}}}"
               "namespace B{class Box{func init:void(){}}}"
               "using A;using B;func main:int(){value b:Box;return 0;}",
               {"ambiguous", "A::Box", "B::Box"});
        reject("class Box{func init:void(){}}using Box;func main:int(){return 0;}",
               {"using requires a namespace or C library", "Box"});
        reject("using missing;func main:int(){return 0;}", {"missing"});
        reject("namespace A_B{func x:int(){return 1;}}using A;func main:int(){return 0;}", {"using requires a namespace or C library"});
        reject("func main:int(){value a,b:int=1;return 0;}", {"initializer count"});
        reject("func main:int(){value a,a:int;return 0;}", {"duplicate variable"});
        std::cout << "standard namespace and native compatibility checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
