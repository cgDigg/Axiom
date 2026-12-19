#include "axiom/language.hpp"

#include <cassert>
#include <iostream>
#include <string>

namespace {

int failures{};

void check(bool condition, const std::string &message) {
    if (!condition) {
        std::cerr << message << '\n';
        ++failures;
    }
}

template <class Action>
void expect_error(Action action, std::uint32_t line, std::uint32_t column,
                  const std::string &reason) {
    try {
        action();
        check(false, "expected SourceError: " + reason);
    } catch (const axiom::SourceError &error) {
        check(error.has_location() && error.line() == line && error.column() == column,
              "unexpected diagnostic location: " + error.message());
        check(error.message().find(reason) != std::string::npos,
              "expected: " + reason + "\nactual: " + error.message());
    }
}

template <class Action> void expect_error(Action action, const std::string &reason) {
    try {
        action();
        check(false, "expected SourceError: " + reason);
    } catch (const axiom::SourceError &error) {
        check(error.message().find(reason) != std::string::npos,
              "expected: " + reason + "\nactual: " + error.message());
    }
}

} // namespace

int main() {
    {
        auto program = axiom::compile_source(R"(
func signed_edge:int(x:int,y:int){return x-y;}
func unsigned_edge:unsigned int(x:unsigned int){return x+1;}
func const_edge:const unsigned int(x:unsigned int){return x+1;}
const highest:unsigned int=const_edge(18446744073709551614);
func main:int(){
    value maximum:int=9223372036854775807;
    value minimum:int=-9223372036854775808;
    value top:unsigned int=18446744073709551615;
    value near:unsigned int=18446744073709551614;
    if maximum==9223372036854775806;{return 1;}
    if signed_edge(minimum,minimum)!=0;{return 2;}
    if top<=near or unsigned_edge(near)!=top or highest!=top;{return 3;}
    value divide:unsigned int=top;
    divide //= 2;
    if divide!=9223372036854775807;{return 4;}
    value half:unsigned float=top/2;
    if half<=9000000000000000000.0;{return 5;}
    return 42;
}
)");
        auto decoded = axiom::bytecode::decode(axiom::bytecode::encode(program));
        axiom::VirtualMachine vm(decoded);
        check(std::get<std::int64_t>(vm.call("main")) == 42, "64-bit integer boundary mismatch");
        check(std::get<std::uint64_t>(vm.call("unsigned_edge", {UINT64_MAX - 1})) == UINT64_MAX,
              "unsigned return value lost its upper bit");
    }

    {
        const auto program = axiom::compile_source(R"(
            class unsigned Meter {
                value signed:int=-1;
                func init:void(){}
                func read:int(){return self.signed;}
            }
            const large:unsigned int=8589934591;
            func inc:unsigned int(value:unsigned int) { return value+1; }
            func main:int() {
                value x:unsigned int=4294967296;
                value unit:unsigned int=1;
                value sum:unsigned int=x+unit;
                value y:unsigned float=inc(x)/2;
                value meter:Meter=Meter();
                if large==8589934591 and sum==4294967297 and y==2147483648.5 and meter.read()==-1; {return 42;}
                return 0;
            }
        )");
        check(program.minor == 13, "unsigned operations must select AXBIN 1.13");
        axiom::VirtualMachine vm(program);
        check(std::get<std::int64_t>(vm.call("main")) == 42, "unsigned VM arithmetic failed");
    }
    for (const auto *code :
         {"value n:unsigned int=-1;", "value n:unsigned float=-1.0;", "value n:unsigned bool=true;",
          "value n:unsigned int=1; value other:int=n;"}) {
        try {
            (void)axiom::compile_source("func main:int(){" + std::string(code) + "return 0;}");
            check(false, std::string("expected unsigned type rejection: ") + code);
        } catch (const axiom::SourceError &) {
        }
    }
    for (const auto *code : {"value n:unsigned int=18446744073709551615; n++;",
                             "value n:unsigned int=0; n--;", "value f:unsigned float=1.0; f-=2.0;",
                             "value s:float=-1.0; value f:unsigned float=unsigned float(s);"}) {
        expect_error(
            [&] {
                axiom::VirtualMachine vm(
                    axiom::compile_source("func main:int(){" + std::string(code) + "return 0;}"));
                (void)vm.call("main");
            },
            "out of range");
    }
    expect_error(
        [] {
            (void)axiom::compile_source("import std;func main:int(){oiput::input(42);return 0;}");
        },
        "func nsp_oiput_input(arg0:str) -> str");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "namespace test{func choose:int(n:int){return n;}"
                "func wrong:int(){return namespace$choose(true);}}func main:int(){return 0;}");
        },
        "func nsp_test_choose(n:int) -> int");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "namespace test{class Box{func init:void(){}"
                "func pick:int(n:int){return n;}}}"
                "func main:int(){value box:test::Box=test::Box();return box.pick(false);}");
        },
        "func nsp_test_Box_pick(n:int) -> int");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){value n:gc int=42;return n;}");
        },
        "gc requires a class, array or List variable");
    {
        axiom::VirtualMachine vm(axiom::compile_source(R"(
class Box {
    func init:void(){}
    @withobj
    func read:int(){return 42;}
    func forward:int(){return self.read();}
}
func main:int(){value box:Box=Box();return box.forward();}
)"));
        check(std::get<std::int64_t>(vm.call("main")) == 42, "@withobj rejected a valid receiver");
    }
    expect_error(
        [] {
            (void)axiom::compile_source("@withobj func main:int(){return 0;}");
        },
        "@withobj requires a class instance method");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "class Box{func init:void(){} @withobj func read:static int(){return 42;}}"
                "func main:int(){return 0;}");
        },
        "@withobj requires an ordinary instance method");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "class Box{func init:void(){} @withobj func read:int(){return 42;}}"
                "func main:int(){return Box::read();}");
        },
        "@withobj method requires an object");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "class Box{func init:void(){} @withobj func read:int(){return 42;}"
                "func wrong:int(){return member$read();}}func main:int(){return 0;}");
        },
        "@withobj method requires an object");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "class Box{func init:void(){} @withobj func read:int(){return 42;}"
                "func wrong:int(){return read();}}func main:int(){return 0;}");
        },
        "@withobj method requires an object");
    {
        axiom::VirtualMachine vm(axiom::compile_source(R"(
const base:int = 20;
namespace example {
    const extra:int = 2;
    func get:int(){return namespace$extra;}
}
class Settings { const offset:static int = 20; }
func main:int() {
    const result:int = base + example::get() + Settings::offset;
    return result;
}
)"));
        check(std::get<std::int64_t>(vm.call("main")) == 42, "prefix const declarations failed");
    }
    expect_error(
        [] {
            (void)axiom::compile_source(
                "func main:int(){const result:int=42;result=0;return result;}");
        },
        "cannot assign const: result");
    expect_error(
        [] {
            (void)axiom::compile_source("const result:int;func main:int(){return 0;}");
        },
        "global const requires initializer");
    {
        axiom::VirtualMachine vm(axiom::compile_source(R"(
enum Code { Start=0X10, Next, End=023, Negative=-0x1, Sixteen=16, Seventeen=17, Nineteen=19, MinusOne=-1 }
func main:int() {
    value hexArray:int[0x2]={0xaaa,0755};
    value octalArray:int[02]={0,000};
    if Code::Start!=Code::Sixteen or Code::Next!=Code::Seventeen;{return 1;}
    if Code::End!=Code::Nineteen;{return 2;}
    if Code::Negative!=Code::MinusOne;{return 3;}
    if 0x100000000!=4294967296 or -040000000000!=-4294967296;{return 4;}
    if 08.5!=8.5 or 010.!=10.0 or .5!=0.5;{return 5;}
    if hexArray[0]!=2730 or hexArray[1]!=493 or octalArray[1]!=0;{return 6;}
    return 42;
}
)"));
        check(std::get<std::int64_t>(vm.call("main")) == 42, "integer literal radix mismatch");
    }
    for (const auto *literal : {"0x", "0xG", "0x1g", "0x1_2", "0Xz"}) {
        expect_error(
            [&] {
                (void)axiom::compile_source(std::string("func main:int(){\n    return ") + literal +
                                            ";\n}");
            },
            2, 12, std::string("invalid hexadecimal integer literal: ") + literal);
    }
    for (const auto *literal : {"08", "019", "0009"}) {
        expect_error(
            [&] {
                (void)axiom::compile_source(std::string("func main:int(){\n    return ") + literal +
                                            ";\n}");
            },
            2, 12, std::string("invalid octal integer literal: ") + literal);
    }
    for (const auto *literal : {"0x8000000000000000", "01000000000000000000000", "0xFFFFFFFFFFFFFFFFFFF"}) {
        expect_error(
            [&] {
                (void)axiom::compile_source(std::string("func main:int(){\n    return ") + literal +
                                            ";\n}");
            },
            2, 12, std::string("int literal out of range: ") + literal);
    }
    expect_error(
        [] {
            (void)axiom::compile_source("value count:int=1;func main:int(){return count;}");
        },
        "global variable must be const");
    expect_error(
        [] {
            (void)axiom::compile_source("value count:const int;func main:int(){return 0;}");
        },
        "global const requires initializer");
    expect_error(
        [] {
            (void)axiom::compile_source("value count:const int=true;func main:int(){return 0;}");
        },
        "global initializer type mismatch");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "value count:const int=1;func main:int(){count=2;return count;}");
        },
        "cannot assign global const");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "value count:const int=1;func main:int(){free count;return 0;}");
        },
        "cannot free undefined variable: count");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "value count:const int=1;func main:int(){value count:int=2;return count;}");
        },
        "ambiguous variable reference: count");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){return member$value;}");
        },
        "member$ requires an instance space method");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "class Tools{func read:static int(){return member$value;}}func main:int(){return 0;}");
        },
        "member$ requires an instance space method");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "func helper:int(int value){return local$value;}func main:int(){return 0;}");
        },
        "local$ does not name a local variable");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){value value:int=1;return argv$value;}");
        },
        "argv$ does not name a parameter");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){return mystery$value;}");
        },
        "unknown caller qualifier: mystery");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "func helper:int(){return 1;}namespace n{func helper:int(){return 2;}func check:int(){return helper();}}func main:int(){return 0;}");
        },
        "ambiguous function reference: helper");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "value items:const int[2]={1,2};func main:int(){items[0]=3;return 0;}");
        },
        "cannot modify const array");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "import cpp;value items:const List<int>=List<int>();func main:int(){items.new(1);return 0;}");
        },
        "cannot mutate const List");

    expect_error(
        [] {
            (void)axiom::compile_source(
                "func main:int() {\n    value broken:flaot;\n    return 0;\n}");
        },
        2, 5, "unknown variable type: flaot");

    expect_error(
        [] {
            (void)axiom::compile_source("func main:int() {\n    return 0\n}");
        },
        3, 1, "expected ';'");

    expect_error(
        [] {
            (void)axiom::compile_source(
                "func broken:Missing(){return 0;}\nfunc main:int(){return 0;}");
        },
        1, 1, "unknown function result type: Missing");

    expect_error(
        [] {
            (void)axiom::compile_source(
                "func helper:int(Missing value){return 0;}\nfunc main:int(){return 0;}");
        },
        1, 17, "unknown parameter type: Missing");

    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){value item:const int;return item;}");
        },
        "use of uninitialized variable: item");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){value item:const int=1;item=2;return 0;}");
        },
        "cannot assign const: item");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){value item:void;return 0;}");
        },
        "variable cannot have void type");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){value item:int[0];return 0;}");
        },
        "invalid array length");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){value item:int[2]={1,2,3};return 0;}");
        },
        "initializer type mismatch");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){value item:int[2]={1,true};return 0;}");
        },
        "array elements must have one type");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){break;return 0;}");
        },
        "break outside loop or switch");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){continue;return 0;}");
        },
        "continue outside loop");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){}");
        },
        "function requires return: main");
    expect_error(
        [] {
            (void)axiom::compile_source("func sink:void(){}func main:int(){return sink();}");
        },
        "return type mismatch");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "class Hidden{value secret:private int;func init:public void(){return;}}func main:int(){value item:Hidden=Hidden();return item.secret;}");
        },
        "private member access");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "class Hidden{func init:public void(){return;}func secret:private int(){return 1;}}func main:int(){value item:Hidden=Hidden();return item.secret();}");
        },
        "private method access");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "class Hidden{friend function helper;func init:public void(){return;}}func main:int(){return 0;}");
        },
        "friend target must use an absolute address");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "class Hidden{friend function ::helper;friend function ::helper;func init:public void(){return;}}func main:int(){return 0;}");
        },
        "duplicate friend declaration");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "class Hidden{func init:private void(){return;}}func main:int(){value item:Hidden=Hidden();return 0;}");
        },
        "no matching accessible init");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "class Vault{friend method ::Reader::allowed;value secret:private int;func init:public void(){self.secret=1;return;}}class Reader{func init:public void(){return;}func allowed:public int(Vault value){return value.secret;}func denied:public int(Vault value){return value.secret;}}func main:int(){return 0;}");
        },
        "private member access");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "class Utility{func answer:static int(){return 42;}}func main:int(){value item:Utility;return 0;}");
        },
        "non-type space cannot be used as a value type: Utility");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "class A{extends B;}class B{extends A;}func main:int(){return 0;}");
        },
        "circular space inheritance");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "class Base{}class Child{override Base;}func main:int(){return 0;}");
        },
        "class inheritance uses extends, not override");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){free absent;return 0;}");
        },
        "cannot free undefined variable");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){value item:int=1;free item;return item;}");
        },
        "undefined variable");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){value item:int;return item;}");
        },
        "use of uninitialized variable: item");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "func sink:int(int item){return item;}func main:int(){value item:int;return sink(item);}");
        },
        "use of uninitialized variable: item");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){value items:int[2];return items[0];}");
        },
        "use of uninitialized array element: items[0]");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "func main:int(){value items:int[2];items[0]=42;value index:int=0;return items[index];}");
        },
        "array may contain uninitialized elements: items");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "func main:int(){value item:int;if true;{item=42;}return item;}");
        },
        "use of uninitialized variable: item");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){if 1;{return 1;}return 0;}");
        },
        "if condition must be bool");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){return \"text\"+1;}");
        },
        "invalid operand types");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){throw \"text\";}");
        },
        "throw expression must be Error or a derived type");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "class Base{func init:override void(){return;}}func main:int(){return 0;}");
        },
        "init method cannot be inherited");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "enum Color{Red}func main:int(){value color:Color=1;return 0;}");
        },
        "initializer type mismatch");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "enum Color{Red}enum State{Ready}func main:int(){if Color::Red==State::Ready;{return 1;}return 0;}");
        },
        "enum operands must have the same type");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "enum Color{Red}func main:int(){value color:Color=Color();return 0;}");
        },
        "space is not a constructible type");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "enum Color{Red}class Child{extends Color;}func main:int(){return 0;}");
        },
        "enum cannot be inherited");
    (void)axiom::compile_source(
        "func main:int(){value items:List<int>=List<int>();return items.size();}");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "import cpp;func main:int(){value items:List<List<int>>;return 0;}");
        },
        "nested List is not allowed");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "import cpp;func main:int(){value items:std::List<std::List<int>>;return 0;}");
        },
        "nested List is not allowed");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "import cpp;func main:int(){value items:List<List>;return 0;}");
        },
        "List requires an element type");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "import cpp;func main:int(){value items:List<int>=List<int>();items.new(true);return 0;}");
        },
        "List.new element type mismatch");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "import cpp;func main:int(){value items:List<int>=List<int>();items.delete(1.5);return 0;}");
        },
        "List.delete index must be int");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "import cpp;func main:int(){value items:const List<int>=List<int>();items.new(1);return 0;}");
        },
        "cannot mutate const List");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "import cpp;func main:int(){value items:const List<int>=List<int>();items[0]=1;return 0;}");
        },
        "cannot modify const array");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "class Box{func init:public void(){return;}}func main:int(){value item:type$Box=Box();return 0;}");
        },
        "type$ requires a built-in type: Box");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){value item:class$int=1;return 0;}");
        },
        "class$ requires a class type: int");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "class Box{func init:public void(){return;}}func main:int(){value item:enum$Box=Box();return 0;}");
        },
        "enum$ requires an enum type: Box");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "enum Answer{Right}func main:int(){value item:class$Answer=Answer::Right;return 0;}");
        },
        "class$ requires a class type: Answer");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){return type$int(1);}");
        },
        "type$ names a type and cannot be called: int");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "class Box{func init:public void(){return;}}func main:int(){return enum$Box::missing;}");
        },
        "enum$ requires an enum: Box");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "func keep:auto<int,float>(auto<int,float> value){return value;}func main:int(){return keep(true);}");
        },
        "no matching function overload: keep");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){value item:auto;return 0;}");
        },
        "auto variable requires an initializer: item");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "func helper:int(int input){compif input==1;{return 1;}else{return 0;}}func main:int(){return 0;}");
        },
        "compif condition is not compile-time computable");
    {
        const auto independent = axiom::compile_source(
            "func pair:auto(auto left,auto right){return left;}func main:int(){return pair(1,2.0);}");
        check(std::get<std::int64_t>(axiom::VirtualMachine(independent).call("main")) == 1,
              "independently bound generic parameters changed");
    }
    expect_error(
        [] {
            (void)axiom::compile_source(
                "func write:void(handle<int> target){*target=2;}func main:int(){value target:handle<int>=handle<int>(1);write(target);return 0;}");
        },
        "function is not allowed to write through handle: write");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "func release:void(handle<int> target){target.free();}func main:int(){@agree(release) value target:handle<int>=handle<int>(1);release(target);return 0;}");
        },
        "free is restricted to the handle operator");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "func main:int(){@agree(missing) value h:handle<int>=handle<int>(1);return 0;}");
        },
        "@agree target");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "func f:void(x:int){}func main:int(){@agree(f) value h:handle<int>=handle<int>(1);return 0;}");
        },
        "@agree target");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){@agree(f) value x:int=0;return 0;}");
        },
        "owned local handle");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "func f:void(h:handle<int>){}func main:int(){value h:handle<int>=handle<int>(1);h.agree(f);return 0;}");
        },
        "handle.agree was removed");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "func write:void(h:handle<str>){(*h).init(42);}func main:int(){value h:handle<str>=handle<str>(\"old\");write(h);return 0;}");
        },
        "function is not allowed to write through handle");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "func write:void(h:handle<int>){*h=1;}class Other{func init:void(){}func write:void(h:handle<int>){*h=2;}}func main:int(){@agree(write) value h:handle<int>=handle<int>(0);return 0;}");
        },
        "function is not allowed to write through handle");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "func expose:handle<int>(handle<int> target){return target;}func main:int(){return 0;}");
        },
        "handle cannot be a function return type: expose");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "func main:int(){value target:handle<int>=handle<int>(1);target.point(true);return 0;}");
        },
        "handle.point target type mismatch");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "class Number{func init:public void(){return;}func +:int(self,int right){return right;}}func main:int(){return 0;}");
        },
        "operator return type must include the operator marker");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "class Number{func init:public void(){return;}func add:operator int(int right){return right;}}func main:int(){return 0;}");
        },
        "operator marker and self parameter are only valid for operator methods");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "class Number{func init:public void(){return;}func +:operator int(int right){return right;}}func main:int(){return 0;}");
        },
        "operator overload requires exactly one self parameter and one value parameter");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "func +:operator int(self,int right){return right;}func main:int(){return 0;}");
        },
        "free operator overload requires exactly two typed value parameters");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "func +:int(int left,int right){return left;}func main:int(){return 0;}");
        },
        "operator return type must include the operator marker");
    {
        const std::string source =
            "func combine:auto(left:auto,right:auto){return left+right;}\nfunc main:int(){combine(1,2);combine(true,false);return 0;}";
        try {
            (void)axiom::compile_source(source);
            assert(false && "invalid generic binary operation accepted");
        } catch (const axiom::SourceError &error) {
            assert(error.message().find("in function combine<bool,bool>") != std::string::npos);
            assert(error.message().find("binary instruction '+'") != std::string::npos);
            assert(error.message().find("bool and bool") != std::string::npos);
            assert(error.line() == 1 && error.column() > 1);
        }
    }
    expect_error(
        [] {
            (void)axiom::compile_source(
                "func null:int(){return 0;}func main:int(){value item:int=null;return item;}");
        },
        "null return type must include the operator marker");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "class Box{func init:public void(){return;}}func main:int(){value item:Box=null;return 0;}");
        },
        "no null operator for type: Box");
    expect_error(
        [] {
            (void)axiom::compile_source(
                "func null:operator int(){return 0;}func main:int(){value item:auto=null;return item;}");
        },
        "null requires a contextual type or null:<type>");
    expect_error(
        [] {
            (void)axiom::compile_source("func main:int(){value item:null;return 0;}");
        },
        "unknown variable type: null");
    {
        const std::string source =
            "func choose:int(int value){return value;}\nfunc choose:str(str value){return value;}\nfunc main:int(){return choose(true);}";
        try {
            (void)axiom::compile_source(source);
            assert(false && "mismatched overload accepted");
        } catch (const axiom::SourceError &error) {
            const auto diagnostic = axiom::format_source_diagnostic(source, error, "sample.ax");
            assert(diagnostic.find("selected: choose(bool)") != std::string::npos);
            check(diagnostic.find("func choose(value:int) -> int") != std::string::npos &&
                      diagnostic.find("func choose(value:str) -> str") != std::string::npos,
                  "overload diagnostic must display registered signatures");
            assert(diagnostic.find("return choose(true)") != std::string::npos);
            assert(diagnostic.find('~') != std::string::npos);
        }
    }
    return failures == 0 ? 0 : 1;
}
