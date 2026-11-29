#include "axiom/language.hpp"
#include "axiom/jit.hpp"
#include "axiom/aot.hpp"
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}

void reject(const char *source) {
    try {
        (void)axiom::compile_source(source);
    } catch (const axiom::SourceError &error) {
        require(error.has_location(), "missing error location");
        return;
    }
    throw std::runtime_error("invalid pass accepted");
}
} // namespace

int main() {
    try {
        auto ast = axiom::Parser(axiom::Lexer("func main:int(){pass;return 42;}").scan()).parse();
        require(dynamic_cast<axiom::PassStmt *>(ast.functions.at(0).body.at(0).get()) != nullptr,
                "pass AST missing");
        const auto plain = axiom::compile_source("func main:int(){return 42;}");
        const auto passed = axiom::compile_source("func main:int(){pass;pass;return 42;pass;}");
        require(axiom::bytecode::encode(plain) == axiom::bytecode::encode(passed),
                "pass emitted bytecode or changed metadata");
        require(axiom::generate_aot(plain).assembly == axiom::generate_aot(passed).assembly,
                "pass changed native AOT");
        require(std::get<std::int64_t>(axiom::VirtualMachine(passed).call("main")) == 42,
                "pass VM result");
        axiom::ExecutionEngine jit(passed, std::filesystem::current_path(), {}, true);
        require(std::get<std::int64_t>(jit.call("main")) == 42 && jit.last_call_native(),
                "pass strict JIT result");
        auto surface = axiom::compile_source(R"(
func calculate:const int(a:int){pass;return a+1;}
func add:inline int(a:int){pass;return a+1;}
func identity:auto(a:auto){pass;compif true;{pass;}return a;}
class Box {
    func init:public void(){pass;}
    func empty:public void(){pass;}
    func read:public inline int(a:int){pass;return a;}
}
func empty:void(){pass;}
func flow:int(a:int){
    value result:int=0;
    if a==0;{pass;}else{pass;result++;}
    while result<3;{pass;result++;pass;}
    loop {pass;break;}
    return result;
}
func main:int(){
    pass;
    empty();
    value box:Box=Box();
    box.empty();
    if flow(0)!=3 or flow(1)!=3;{return 1;}
    if identity(8)!=8 or identity(true)!=true;{return 2;}
    return box.read(add(calculate(40)));
}
)");
        require(std::get<std::int64_t>(axiom::VirtualMachine(surface).call("main")) == 42,
                "pass surface result");
        (void)axiom::generate_aot(surface);
        reject("func main:int(){pass return 0;}");
        reject("func main:int(){pass(1);return 0;}");
        reject("func main:int(){value a:int=pass;return a;}");
        reject("func main:int(){pass;}");
        reject("func main:int(){value a:int;pass;return a;}");
        reject("pass;func main:int(){return 0;}");
        reject("class Box{pass;}func main:int(){return 0;}");
        std::cout << "pass parsing, no-code, generic, const, inline, VM/JIT/AOT checks passed\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
