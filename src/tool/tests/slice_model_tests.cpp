#include "axiom/aot.hpp"
#include "axiom/jit.hpp"
#include "axiom/language.hpp"
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}
void rejects(const char *source) {
    try {
        (void)axiom::compile_source(source);
    } catch (const axiom::SourceError &) {
        return;
    }
    throw std::runtime_error("invalid model or slice was accepted");
}
}

int main() {
    try {
        const auto program = axiom::compile_source(R"(
import cpp;
func choose<T>:T(a:T,b:T){return a;}
model<T> class Box {
    value payload:private T;
    func init:void(x:T){self.payload=x;}
    func get:T(){return self.payload;}
}
func wrap<T>:Box<T>(x:T){return Box<T>(x);}
func main:int(){
    value items:List<int>=List<int>();
    items.new(10);items.new(20);items.new(30);items.new(40);
    value part:List<int>=items[1:2];
    if part.size()!=2 or part[0]!=20 or part[1]!=30;{return 1;}
    part[0]=99;
    if items[1]!=20;{return 2;}
    value one:List<int>=items[3:3];
    if one.size()!=1 or one[0]!=40;{return 3;}
    value box:auto=wrap(choose(42,7));
    value text:Box<str>=Box<str>("ok");
    if text.get()!="ok";{return 4;}
    return box.get();
}
)");
        require(std::get<std::int64_t>(axiom::VirtualMachine(program).call("main")) == 42,
                "slice or model execution mismatch");
        axiom::ExecutionEngine engine(program, std::filesystem::current_path());
        require(std::get<std::int64_t>(engine.call("main")) == 42, "mixed JIT model result mismatch");
        require(!axiom::generate_aot(program).assembly.empty(), "models failed native AOT lowering");
        for (const auto *source : {
            "func same<T>:T(a:T,b:T){return a;}func main:int(){return same(1,true);}",
            "model<T> class L{func init:void(x:T){}}func main:int(){value x:L=L(1);return 0;}",
            "import cpp;func main:int(){value a:List<int>=List<int>();value x:auto=a[false:1];return 0;}",
            "func main:int(){value x:str=\"abc\";value y:auto=x[0:1];return 0;}"})
            rejects(source);
        for (const auto *bounds : {"-1:1", "0:2", "1:0"}) {
            const auto invalid = axiom::compile_source(
                "import cpp;func main:int(){value a:List<int>=List<int>();a.new(1);a.new(2);"
                "value b:auto=a[" + std::string(bounds) + "];return 0;}");
            bool failed{};
            try {
                (void)axiom::VirtualMachine(invalid).call("main");
            } catch (const std::exception &) {
                failed = true;
            }
            require(failed, "invalid inclusive slice bounds were accepted");
        }
        std::cout << "inclusive slices and consistent model types passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
