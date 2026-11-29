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
    throw std::runtime_error("invalid type alias was accepted");
}
} // namespace

int main() {
    try {
        const auto canonical = axiom::compile_source(
            "func add:int(x:int){return x+1;}func main:int(){return add(41);}");
        const auto aliased = axiom::compile_source(
            "rmtype Count=int;rmtype Index=Count;"
            "func add:Count(x:Index){return x+1;}func main:Count(){return add(41);}");
        require(axiom::bytecode::encode(canonical) == axiom::bytecode::encode(aliased),
                "equivalent aliases changed bytecode or symbols");
        require(std::get<std::int64_t>(axiom::VirtualMachine(aliased).call("main")) == 42,
                "aliased parameters changed VM execution");
        auto scalar = axiom::compile_source(
            "rmtype Number=int;func main:Number(){value n:Number=0;"
            "while n<42;{n++;}return n;}");
        axiom::ExecutionEngine jit(scalar, std::filesystem::current_path(), {}, true);
        require(std::get<std::int64_t>(jit.call("main")) == 42 && jit.last_call_native(),
                "alias prevented native JIT execution");
        auto surface = axiom::compile_source(R"(
import cpp;
rmtype Count=int;
rmtype Counts=List<Count>;
rmtype Optional=Count?;
rmtype Callback=fhandle<Count,Count>;
rmtype Bytes=byte[2];
rmtype Reference=handle<Count>;
namespace numbers {
    rmtype Index=Count;
    rmtype Count=float;
    func one:Index(){return 1;}
    func check:bool(){
        value x:Count=1.0;
        compif Type(x)==Count;{return true;}else{return false;}
    }
}
class Box { value n:Count; func init:void(n:Count){self.n=n;} func get:Count(){return self.n;} }
rmtype Parcel=Box;
enum Color { red, blue }
rmtype Shade=Color;
func main:numbers::Index(){
    value box:Parcel=Parcel(40);
    value list:Counts=Counts();
    list.new(1);
    list[0]=box.get();
    value optional:Optional=None;
    optional=list[0];
    value shade:Shade=Shade::blue;
    value original:Count=2;
    value reference:Reference=Reference(original);
    compif Type(list)==Counts;{}else{return 1;}
    compif Type(box)==Parcel;{}else{return 1;}
    compif Type(box.get())==numbers::Index;{}else{return 1;}
    if optional.value==40 and shade==Color::blue and numbers::check();{return list[0]+*reference;}
    return 0;
}
)");
        require(std::get<std::int64_t>(axiom::VirtualMachine(surface).call("main")) == 42,
                "class, enum, nullable or List aliases failed");
        const auto shadowed = axiom::compile_source(
            "class Box{func init:void(){}}rmtype Parcel=Box;"
            "func main:int(){value Parcel:int=42;return local$Parcel;}");
        require(std::get<std::int64_t>(axiom::VirtualMachine(shadowed).call("main")) == 42,
                "type alias shadowed an explicitly selected local variable");
        require(!axiom::generate_aot(surface).assembly.empty(), "aliases prevented native AOT");
        for (const auto *source : {
                 "rmtype X=X;func main:int(){return 0;}",
                 "rmtype X=int;rmtype X=float;func main:int(){return 0;}",
                 "rmtype int=float;func main:int(){return 0;}",
                 "rmtype X=Missing;func main:int(){return 0;}",
                 "rmtype X=auto;func main:int(){return 0;}",
                 "class X{func init:void(){}}rmtype X=int;func main:int(){return 0;}",
                 "rmtype X=int;func f:int(a:int){return a;}func f:X(a:X){return a;}"
                 "func main:int(){return 0;}"})
            rejects(source);
        std::cout << "equivalent type aliases passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
