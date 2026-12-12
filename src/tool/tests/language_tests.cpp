#include "axiom/language.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

int main() {
#ifdef _WIN32
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
    try {
        auto valid_names =
            axiom::Lexer("func _Main2:int(){value Alpha_9:int=0;return Alpha_9;}").scan();
        assert(!valid_names.empty());
        auto abbreviated_floats = axiom::Lexer(".125 2. item.value").scan();
        assert(abbreviated_floats[0].kind == axiom::TokenKind::floating &&
               abbreviated_floats[0].text == "0.125");
        assert(abbreviated_floats[1].kind == axiom::TokenKind::floating &&
               abbreviated_floats[1].text == "2.0");
        assert(abbreviated_floats[3].kind == axiom::TokenKind::symbol &&
               abbreviated_floats[3].text == ".");
        try {
            (void)axiom::Lexer("func 1main:int(){return 0;}").scan();
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.line() == 1 && error.column() == 6);
            assert(error.message().find("identifier cannot start with a digit") !=
                   std::string::npos);
        }
        try {
            (void)axiom::Lexer("func 中文:int(){return 0;}").scan();
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.line() == 1 && error.column() == 6);
            assert(error.message().find("ASCII") != std::string::npos);
        }
        {
            auto escaped = axiom::Lexer("\"first\\nsecond\"").scan();
            assert(escaped.front().kind == axiom::TokenKind::string &&
                   escaped.front().text == "first\nsecond");
        }
        {
            auto suffixed = axiom::Lexer("\"object\"S \"raw\"s").scan();
            assert(suffixed[0].kind == axiom::TokenKind::string_object &&
                   suffixed[0].text == "object");
            assert(suffixed[1].kind == axiom::TokenKind::string && suffixed[1].text == "raw");
        }
        {
            auto continued = axiom::Lexer("40 + /  \r\n2 /\n+ 1").scan();
            assert(continued.size() == 6);
            assert(continued[0].text == "40" && continued[1].text == "+" &&
                   continued[2].text == "2" && continued[3].text == "+" &&
                   continued[4].text == "1");
        }
        {
            auto division = axiom::Lexer("8 / 2").scan();
            assert(division[1].kind == axiom::TokenKind::symbol && division[1].text == "/");
        }
        axiom::Parser space_parser(
            axiom::Lexer(
                "class Box{value number:public int;func init:public int(int value){return value;}func get:private int(){return 1;}}func main:int(){return 0;}")
                .scan());
        auto space_module = space_parser.parse();
        assert(space_module.spaces.size() == 1 && space_module.spaces[0].name == "Box");
        assert(space_module.spaces[0].members.size() == 1 &&
               space_module.spaces[0].members[0].name == "number");
        assert(space_module.spaces[0].methods.size() == 2 &&
               space_module.spaces[0].methods[0].owner == "Box");
        assert(space_module.spaces[0].methods[0].visibility == axiom::Visibility::public_access);
        assert(space_module.spaces[0].methods[1].visibility == axiom::Visibility::private_access);
        assert(!space_module.spaces[0].non_type);
        auto fixed = axiom::Type::array(axiom::Type::integer, 4);
        auto dynamic = axiom::Type::array(axiom::Type::byte);
        assert(fixed.display() == "int[4]" && fixed.element_type() == axiom::Type::integer);
        assert(dynamic.display() == "byte[]" && !dynamic.length.has_value());
        assert(axiom::Type::custom("Box").display() == "Box");
        assert(axiom::type_code(axiom::Type::array(axiom::Type::integer, 4)) == "ia");
        assert(axiom::function_symbol("add", {axiom::Type::integer, axiom::Type::integer},
                                      axiom::Type::integer) == "_Faddiii");
        assert(axiom::function_symbol("convert", {axiom::Type::integer, axiom::Type::string},
                                      axiom::Type::integer) == "_Fconvertisi");
        assert(axiom::space_symbol("Box") == "_CBox");
        assert(axiom::function_symbol("get", {}, axiom::Type::integer, "Box") == "_CBox_____Fgeti");
        assert(axiom::function_symbol("answer", {}, axiom::Type::integer, "Tools", true) ==
               "_NI_CTools_____Fansweri");
        assert(axiom::symbol_separator == "____");
        for (const auto &symbol :
             {axiom::function_symbol("get", {}, axiom::Type::integer, "Box"),
              axiom::function_symbol("answer", {}, axiom::Type::integer, "Tools", true),
              axiom::space_symbol("Box")}) {
            assert(symbol.find('@') == std::string::npos);
        }
        auto float_shorthand = axiom::compile_source(
            "func main:int(){value leading:float=.5;value trailing:float=1.;if leading+trailing==1.5;{return 42;}return 0;}");
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(float_shorthand)).call("main")) == 42);
        {
            const std::string source = R"AX(
func write:void(h:handle<int>){*h=40;}
func increment:void(h:handle<int>){*h=*h+2;}
func main:int(){
    @agree(write) @agree(increment) @agree(write)
    value h:handle<int>=handle<int>(0);
    write(h);increment(h);
    value text:string=str(42);
    value parts:List<str>="a,b,"S.cut(","s);
    value byte_data:List<byte>="abc".bytes();
    if text=="42" and parts.size()==3 and parts[1]=="b" and
       parts[2]=="" and byte_data.size()==3 and "abc".upper()=="ABC" and
       "ABC".lower()=="abc" and "abc"[1]=="b" and *h==42;{return 42;}
    return 0;
})AX";
            auto program = axiom::compile_source(source);
            auto decoded = axiom::bytecode::decode(axiom::bytecode::encode(program));
            if (std::get<std::int64_t>(axiom::VirtualMachine(std::move(decoded)).call("main")) !=
                42)
                throw std::runtime_error("canonical text or stacked handle grants failed");
            const auto canonical = axiom::compile_source(
                "func echo:str(x:str){return x;}func main:int(){return echo(\"ok\").size();}");
            const auto aliases = axiom::compile_source(
                "func echo:string(x:string){return x;}func main:int(){return echo(\"ok\"S).size();}");
            if (axiom::bytecode::encode(canonical) != axiom::bytecode::encode(aliases))
                throw std::runtime_error("string alias changed generated bytecode");
            const auto large =
                axiom::compile_source("func main:int(){value text:str=\"" + std::string(8192, 'x') +
                                      "\";if (text+text).size()==16384;{return 42;}return 0;}");
            if (std::get<std::int64_t>(axiom::VirtualMachine(large).call("main")) != 42)
                throw std::runtime_error("dynamic text retained the old 512-byte limit");
        }
        {
            // Old native object-string bytecode still uses the original IDs and representation.
            using O = axiom::bytecode::OpCode;
            axiom::bytecode::Program legacy;
            legacy.strings = {"string"};
            legacy.constants = {std::string("abc")};
            legacy.functions = {
                {"main", "_Fmainstring", 5, 0, 1, 64, 0, 8, 0},
                {"init", "_Cstring_____Finitsi", 0, 2, 2, 64, 0, 0, 0x80000000u},
                {"upper", "_Cstring_____Fupperstring", 5, 1, 1, 64, 0, 0, 0x8000003bu}};
            legacy.code = {{O::new_object, 0, 0, 0, 0},
                           {O::SLCL, 0, axiom::bytecode::local_store_keep_flag, 0},
                           {O::constant, 0, 0, 0},
                           {O::call, 0, 0, 1, 2},
                           {O::pop},
                           {O::LLCL, 0, 0, 0},
                           {O::call, 0, 0, 2, 1},
                           {O::RET, 0, 0, 1}};
            const auto value =
                axiom::VirtualMachine(axiom::bytecode::decode(axiom::bytecode::encode(legacy)))
                    .call("main");
            if (std::get<std::shared_ptr<axiom::ObjectValue>>(value)->native_state != "ABC")
                throw std::runtime_error("legacy object-string native IDs or values changed");
        }
        auto continued_statement = axiom::compile_source("func main:int(){return 40 + /  \r\n2;}");
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(continued_statement)).call("main")) == 42);
        // String literals never act as operators or keywords, even when their
        // content equals one.
        auto operator_string = axiom::compile_source(
            "import std;func main:int(){value a:string=\"x\"S;value b:string=a+\"::\"S;if b==\"x::\"S;{return 7;}return 0;}");
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(operator_string)).call("main")) == 7);
        auto plain_operator_string = axiom::compile_source(
            "func main:int(){value b:str=\"::\";if b==\"::\";{return 9;}return 0;}");
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(plain_operator_string)).call("main")) == 9);
        // switch must compare through the value type's == operator, so matching
        // std string cases compares contents instead of raw object slots.
        auto string_switch = axiom::compile_source(
            "import std;func pick:string(text:string){switch(text){case \"a\"S{return \"A\"S;}"
            "case \"b\"S{return \"B\"S;}case default{break;}}return \"?\"S;}"
            "func main:int(){if pick(\"b\"S)==\"B\"S;{return 42;}return 0;}");
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(string_switch)).call("main")) == 42);
        // No explicit == may keep the native equality implementation alive here.
        auto isolated_switch = axiom::compile_source(
            "import std;func main:int(){value text:string=\"exit\"S;"
            "switch(text){case \"exit\"S{return 42;}case default{return 1;}}return 0;}");
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(isolated_switch)).call("main")) == 42);
        auto program = axiom::compile_source(R"(
        value base:const int = 40;
        value offsets:const int[2] = {1, 2};
        func add:int(int a,int b){ return a+b; }
        func read_global:int(){ return base+offsets[1]; }
        func main:int(){ value n:int=add(base,offsets[1]); if n==42; { return n; } else { return 0; } }
    )");
        assert(program.code.at(program.functions.at(2).code_offset).opcode ==
               axiom::bytecode::OpCode::constant);
        assert(std::any_of(program.code.begin(), program.code.end(), [](const auto &instruction) {
            return instruction.opcode == axiom::bytecode::OpCode::load_static;
        }));
        auto bytes = axiom::bytecode::encode(program);
        assert(program.functions.at(0).symbol == "_Faddiii");
        assert(program.functions.at(program.entry_function).symbol == "_Fmaini");
        auto value = axiom::VirtualMachine(axiom::bytecode::decode(bytes)).call("main");
        assert(std::get<std::int64_t>(value) == 42);
        auto direct_global = axiom::VirtualMachine(program).call("read_global");
        assert(std::get<std::int64_t>(direct_global) == 42);
        auto qualified_types = axiom::compile_source(R"(
        import cpp;
        enum Answer{Wrong=0,Right=2}
        class Box{
            value number:private type$int;
            func init:public type$void(type$int number){member$number=argv$number;return;}
            func read:public type$int(){return member$number;}
        }
        func combine:type$int(class$Box box,enum$Answer answer){
            if answer==enum$Answer::Right;{return box.read()+2;}
            return box.read();
        }
        func main:type$int(){
            value box:class$Box=class$Box(40);
            value answer:enum$Answer=enum$Answer::Right;
            value values:List<type$int>=List<type$int>();
            values.new(combine(box,answer));
            return values[0];
        }
    )");
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(qualified_types)).call("main")) == 42);
        auto generics = axiom::compile_source(R"(
        func select:auto<int,float>(auto<int,float> value){
            compif Type()==int and 1+1==2;{return value+2;}
            else{return value+0.5;}
        }
        class Echo{
            func init:public void(){return;}
            func same:public auto(auto value){compif value.Type()==int;{return value;}else{return value;}}
        }
        class GenericBox{
            func init:public void(auto value){compif Tyoe()==int;{return;}else{return;}}
        }
        class StaticPicker{
            func choose:static auto(auto value){return value;}
            func first:static auto(auto left,auto right){return left;}
        }
        class MixedBox{
            value saved:private int;
            func init:public void(auto value,auto marker){member$saved=value;return;}
            func get:public int(){return member$saved;}
            func first:public auto(auto left,auto right){return left;}
        }
        func first:auto(auto left,auto right){
            compif right.Type()==float;{return left;}
            else{return left;}
        }
        func constrained:auto<int,float>(auto<int,float> left,auto<bool,str> right){return left;}
        func main:int(){
            value base:auto=40;
            value decimal:auto<int,float>=1.5;
            value echo:Echo=Echo();
            value box:GenericBox=GenericBox(1);
            value mixed:MixedBox=MixedBox(38,true);
            value checked:int=StaticPicker::choose(echo.same(2));
            if select(40)!=42; {
                return 0;
            }
            if mixed.get()!=38 or mixed.first(2,1.5)!=2 or StaticPicker::first(2,false)!=2;{return 0;}
            if select(decimal)==2.0;{return first(40,1.5)+constrained(2,true);}
            return checked;
        }
    )");
        assert(std::any_of(generics.functions.begin(), generics.functions.end(),
                           [](const auto &function) {
                               return function.symbol == "_Fselectii";
                           }));
        assert(std::any_of(generics.functions.begin(), generics.functions.end(),
                           [](const auto &function) {
                               return function.symbol == "_Fselectff";
                           }));
        assert(std::any_of(generics.functions.begin(), generics.functions.end(),
                           [](const auto &function) {
                               return function.symbol == "_CEcho_____Fsameii";
                           }));
        assert(std::any_of(generics.functions.begin(), generics.functions.end(),
                           [](const auto &function) {
                               return function.symbol == "_Ffirstifi";
                           }));
        assert(std::any_of(generics.functions.begin(), generics.functions.end(),
                           [](const auto &function) {
                               return function.symbol == "_Fconstrainedibi";
                           }));
        assert(std::get<std::int64_t>(axiom::VirtualMachine(std::move(generics)).call("main")) ==
               42);
        auto independent_null = axiom::compile_source(
            "func pair:auto(auto left,auto right){return left;}func null:operator float(){return 1.5;}func main:int(){return pair(42,null:float);}");
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(independent_null)).call("main")) == 42);
        auto handles = axiom::compile_source(R"(
        func write:void(handle<int> target){*target=*target+1;}
        func read:int(handle<int> target){return *target;}
        func main:int(){
            @agree(write) value target:handle<int>=handle<int>(40);
            write(target);
            target.free();
            target.point(42);
            return read(target);
        }
    )");
        assert(std::get<std::int64_t>(axiom::VirtualMachine(std::move(handles)).call("main")) ==
               42);
        auto operators = axiom::compile_source(R"(
        class Number{
            value amount:private int;
            func init:public void(int value){member$amount=value;return;}
            func +:operator int(self,int right){return member$amount+right;}
            func *:operator int(int left,self){return left*member$amount;}
        }
        func main:int(){
            value number:Number=Number(6);
            if number+1==7;{return 7*number;}
            return 0;
        }
    )");
        assert(std::any_of(operators.functions.begin(), operators.functions.end(),
                           [](const auto &function) {
                               return function.symbol.find("$self_left") != std::string::npos;
                           }));
        assert(std::any_of(operators.functions.begin(), operators.functions.end(),
                           [](const auto &function) {
                               return function.symbol.find("$self_right") != std::string::npos;
                           }));
        assert(std::get<std::int64_t>(axiom::VirtualMachine(std::move(operators)).call("main")) ==
               42);
        auto free_operators = axiom::compile_source(R"(
        class FreeNumber{
            value amount:private int;
            func init:public void(int value){member$amount=value;return;}
            func get:public int(){return member$amount;}
        }
        namespace arithmetic{
            func +:operator int(FreeNumber left,int right){return left.get()+right;}
        }
        func *:operator int(int left,FreeNumber right){return left*right.get();}
        func main:int(){
            value number:FreeNumber=FreeNumber(6);
            if number+1==7;{return 7*number;}
            return 0;
        }
    )");
        assert(std::any_of(free_operators.functions.begin(), free_operators.functions.end(),
                           [](const auto &function) {
                               return function.name == "nsp_arithmetic_+";
                           }));
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(free_operators)).call("main")) == 42);
        auto null_operators = axiom::compile_source(R"(
        func null:operator auto<int,float>(){
            compif Type()==int;{return 40;}
            else{return 40.0;}
        }
        func combine:auto(auto left,auto right){return left+right;}
        func main:int(){
            value inferred:int=null;
            value selected:float=null:float;
            if inferred==40 and selected==40.0;{return combine(2,null);}
            return 0;
        }
    )");
        assert(std::any_of(null_operators.functions.begin(), null_operators.functions.end(),
                           [](const auto &function) {
                               return function.symbol == "_Fnulli";
                           }));
        assert(std::any_of(null_operators.functions.begin(), null_operators.functions.end(),
                           [](const auto &function) {
                               return function.symbol == "_Fnullf";
                           }));
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(null_operators)).call("main")) == 42);
        axiom::bytecode::Program c_shorthand;
#ifdef _WIN32
        c_shorthand.dependencies = {"sample.dll"};
        const auto c_extension_directory = std::filesystem::current_path() / "Release";
#else
        c_shorthand.dependencies = {"libsample.so"};
        const auto c_extension_directory = std::filesystem::current_path();
#endif
        c_shorthand.constants = {std::int64_t{40}, std::int64_t{2}};
        c_shorthand.functions = {
            {"main", "_Fmaini", static_cast<std::uint32_t>(axiom::TypeKind::integer), 0, 0, 4, 0, 4,
             0},
            {"add", "_NI_Csample_____Faddiii", static_cast<std::uint32_t>(axiom::TypeKind::integer),
             2, 2, 0, 0, 0, 0x20000000u}};
        c_shorthand.code = {{axiom::bytecode::OpCode::constant, 0, 0, 0},
                            {axiom::bytecode::OpCode::constant, 0, 0, 1},
                            {axiom::bytecode::OpCode::call, 0, 0, 1, 2},
                            {axiom::bytecode::OpCode::RET, 0, 0, 1}};
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(c_shorthand), c_extension_directory)
                       .call("main")) == 42);
        auto qualified_callers = axiom::compile_source(R"(
        value score:const int=1;
        func helper:int(){return 2;}
        namespace math{
            value score:const int=20;
            func helper:int(){return 3;}
            func calculate:int(int input){
                value temporary:int=11;
                return namespace$score+static$score+argv$input+local$temporary+
                       namespace$helper()+static$helper();
            }
        }
        class Box{
            value number:private int;
            func init:public void(int number){member$number=argv$number;return;}
            func hidden:private int(){return member$number;}
            func read:public int(int extra){value local_value:int=1;return member$hidden()+argv$extra+local$local_value;}
        }
        func main:int(){value box:Box=Box(35);return math::calculate(5)+box.read(1)-37;}
    )");
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(qualified_callers)).call("main")) == 42);
        auto subtraction = axiom::compile_source(
            "func main:int(){value left:int=50;value right:int=8;return left-right;}");
        assert(std::any_of(subtraction.code.begin(), subtraction.code.end(),
                           [](const auto &instruction) {
                               return instruction.opcode == axiom::bytecode::OpCode::negate;
                           }));
        assert(std::any_of(subtraction.code.begin(), subtraction.code.end(),
                           [](const auto &instruction) {
                               return instruction.opcode == axiom::bytecode::OpCode::ADD;
                           }));
        assert(std::get<std::int64_t>(axiom::VirtualMachine(std::move(subtraction)).call("main")) ==
               42);
        auto instruction_set = axiom::compile_source(
            "func difference:int(int left,int right){return left-right;}func observe:void(int value){if value==0;{return;}return;}func main:int(){value base:int=50;value answer:int=difference(base,8);observe(answer);if answer==42;{return answer;}return 1;}");
        assert(instruction_set.minor == 3);
        assert(std::any_of(instruction_set.code.begin(), instruction_set.code.end(),
                           [](const auto &instruction) {
                               return instruction.opcode == axiom::bytecode::OpCode::LLCL;
                           }));
        assert(std::any_of(instruction_set.code.begin(), instruction_set.code.end(),
                           [](const auto &instruction) {
                               return instruction.opcode == axiom::bytecode::OpCode::SLCL;
                           }));
        assert(std::any_of(
            instruction_set.code.begin(), instruction_set.code.end(), [](const auto &instruction) {
                return instruction.opcode == axiom::bytecode::OpCode::RET && instruction.a == 0;
            }));
        assert(std::any_of(
            instruction_set.code.begin(), instruction_set.code.end(), [](const auto &instruction) {
                return instruction.opcode == axiom::bytecode::OpCode::RET && instruction.a == 1;
            }));
        for (std::size_t index = 1; index < instruction_set.code.size(); ++index)
            assert(!(instruction_set.code[index - 1].opcode == axiom::bytecode::OpCode::RET &&
                     instruction_set.code[index].opcode == axiom::bytecode::OpCode::jump));
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(instruction_set)).call("main")) == 42);
        auto local_slots = axiom::compile_source(R"(
        func add:int(int a,int b){value result:int=a+b;return result;}
        func subtract:int(int a,int b){value result:int=a-b;return result;}
        func multiply:int(int a,int b){value result:int=a*b;return result;}
        func divide:float(int a,int b){value result:float=a/b;return result;}
        func modulo:int(int a,int b){value result:int=a%b;return result;}
        func negative:int(int a){value result:int=0-a;return result;}
        func equal:bool(int a,int b){value result:bool=a==b;return result;}
        func unequal:bool(int a,int b){value result:bool=a!=b;return result;}
        func lower:bool(int a,int b){value result:bool=a<b;return result;}
        func lower_equal:bool(int a,int b){value result:bool=a<=b;return result;}
        func greater:bool(int a,int b){value result:bool=a>b;return result;}
        func greater_equal:bool(int a,int b){value result:bool=a>=b;return result;}
        func both:bool(bool a,bool b){value result:bool=a and b;return result;}
        func either:bool(bool a,bool b){value result:bool=a or b;return result;}
        func main:int(){value left:int=40;value right:int=2;value result:int=add(left,right);value expected:int=42;value ok:bool=result==expected;if ok;{return result;}return 0;}
    )");
        for (auto opcode : {axiom::bytecode::OpCode::LADD, axiom::bytecode::OpCode::LSUB,
                            axiom::bytecode::OpCode::LMUL, axiom::bytecode::OpCode::LDIV,
                            axiom::bytecode::OpCode::LMOD, axiom::bytecode::OpCode::LNEG,
                            axiom::bytecode::OpCode::LEQ, axiom::bytecode::OpCode::LNE,
                            axiom::bytecode::OpCode::LLT, axiom::bytecode::OpCode::LLE,
                            axiom::bytecode::OpCode::LGT, axiom::bytecode::OpCode::LGE,
                            axiom::bytecode::OpCode::LAND, axiom::bytecode::OpCode::LOR,
                            axiom::bytecode::OpCode::LCALL, axiom::bytecode::OpCode::LIFJUMP})
            assert(std::any_of(local_slots.code.begin(), local_slots.code.end(),
                               [&](const auto &instruction) {
                                   return instruction.opcode == opcode;
                               }));
        axiom::VirtualMachine local_vm(
            axiom::bytecode::decode(axiom::bytecode::encode(local_slots)));
        assert(std::get<std::int64_t>(local_vm.call("main")) == 42);
        assert(std::get<std::int64_t>(
                   local_vm.call("subtract", {std::int64_t{9}, std::int64_t{4}})) == 5);
        assert(std::get<std::int64_t>(
                   local_vm.call("multiply", {std::int64_t{6}, std::int64_t{7}})) == 42);
        assert(std::get<double>(local_vm.call("divide", {std::int64_t{84}, std::int64_t{2}})) ==
               42.0);
        assert(std::get<std::int64_t>(
                   local_vm.call("modulo", {std::int64_t{44}, std::int64_t{43}})) == 1);
        assert(std::get<std::int64_t>(local_vm.call("negative", {std::int64_t{42}})) == -42);
        assert(std::get<bool>(local_vm.call("equal", {std::int64_t{2}, std::int64_t{2}})));
        assert(std::get<bool>(local_vm.call("unequal", {std::int64_t{2}, std::int64_t{3}})));
        assert(std::get<bool>(local_vm.call("lower", {std::int64_t{2}, std::int64_t{3}})));
        assert(std::get<bool>(local_vm.call("lower_equal", {std::int64_t{2}, std::int64_t{2}})));
        assert(std::get<bool>(local_vm.call("greater", {std::int64_t{3}, std::int64_t{2}})));
        assert(std::get<bool>(local_vm.call("greater_equal", {std::int64_t{3}, std::int64_t{3}})));
        assert(std::get<bool>(local_vm.call("both", {true, true})));
        assert(std::get<bool>(local_vm.call("either", {false, true})));
        auto logical = axiom::compile_source(
            "func main:int(){value a:bool=true and not false;value b:bool=false or true;value c:bool=true and true;if a and b and c;{if false and (1/0==0);{return 1;}if true or (1/0==0);{return 42;}}return 0;}");
        assert(std::get<std::int64_t>(axiom::VirtualMachine(std::move(logical)).call("main")) ==
               42);
        auto overloads = axiom::compile_source(
            "func select:int(int value){return 40;}func select:int(float value){return 2;}func main:int(){return select(1)+select(1.0);}");
        assert(std::get<std::int64_t>(axiom::VirtualMachine(std::move(overloads)).call("main")) ==
               42);
        try {
            (void)axiom::compile_source(
                "func same:int(int value){return value;}func same:float(int value){return value;}func main:int(){return 0;}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.message().find("duplicate function overload: same") != std::string::npos);
        }
        auto void_program = axiom::compile_source(
            "func no_return:void(){}func empty_return:void(){return;}func main:int(){no_return();empty_return();return 42;}");
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(void_program)).call("main")) == 42);
        auto exceptions = axiom::compile_source(
            "func main:int(){try{throw Error(\"failure\");}catch{return 42;}return 0;}");
        assert(std::get<std::int64_t>(axiom::VirtualMachine(std::move(exceptions)).call("main")) ==
               42);
        try {
            (void)axiom::compile_source("func main:int(){throw \"failure\";}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.message().find("throw expression must be Error or a derived type") !=
                   std::string::npos);
        }
        auto derived_error = axiom::compile_source(
            "class DetailedError{extends Error;func init:public void(str text){self.message=text;return;}}func main:int(){throw DetailedError(\"details\");return 0;}");
        try {
            (void)axiom::VirtualMachine(std::move(derived_error)).call("main");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.original_message() == "details");
        }
        auto freed = axiom::compile_source(
            "func main:int(){value item:int=1;free item;value item:int=42;return item;}");
        assert(std::any_of(freed.code.begin(), freed.code.end(), [](const auto &instruction) {
            return instruction.opcode == axiom::bytecode::OpCode::free_local;
        }));
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(axiom::bytecode::decode(axiom::bytecode::encode(freed)))
                       .call("main")) == 42);
        auto byte_literals = axiom::compile_source(
            "func as_byte:byte(){return 255;}func main:int(){value scalar:byte=1;scalar=2;value buffer:byte[3]={1,2,3};return buffer.size()+1;}");
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(byte_literals)).call("main")) == 4);
        const auto binary_list_path = std::filesystem::current_path() / "axiom_file_list_test.bin";
        {
            std::ofstream output(binary_list_path, std::ios::binary | std::ios::trunc);
            output.put(static_cast<char>(40));
        }
        auto binary_lists = axiom::compile_source(R"(
        import std;
        func main:int(){
            value data:file=file("axiom_file_list_test.bin");
            value bytes:List<byte>=data.bread();
            bytes.new(2);
            data.boverwrite(bytes);
            return (int)(bytes[0])+(int)(bytes[1]);
        }
    )");
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(binary_lists)).call("main")) == 42);
        {
            std::ifstream input(binary_list_path, std::ios::binary);
            std::vector<unsigned char> stored{std::istreambuf_iterator<char>(input), {}};
            assert(stored == std::vector<unsigned char>({40, 2}));
        }
        std::filesystem::remove(binary_list_path);
        auto initialized_values = axiom::compile_source(
            "func main:int(){value scalar:int;scalar=40;value items:int[2];items[0]=scalar;items[1]=2;value index:int=1;if true;{scalar=42;}else{scalar=0;}return items[0]+items[index];}");
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(initialized_values)).call("main")) == 42);
        auto sized_uninitialized =
            axiom::compile_source("func main:int(){value items:int[3];return items.size()+39;}");
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(sized_uninitialized)).call("main")) == 42);
        try {
            (void)axiom::compile_source("func main:int(){value invalid:byte=256;return 0;}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.message().find("byte literal is out of range: 256") != std::string::npos);
        }
        try {
            (void)axiom::compile_source("func main:int(){value invalid:byte[2]={1,256};return 0;}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.message().find("byte literal is out of range: 256") != std::string::npos);
        }
        try {
            (void)axiom::compile_source("func main:int(){free missing;return 0;}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.message().find("cannot free undefined variable: missing") !=
                   std::string::npos);
        }
        try {
            (void)axiom::compile_source("func main:int(){value item:int=1;free item;return item;}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.message().find("undefined variable: item") != std::string::npos);
        }
        try {
            (void)axiom::compile_source(
                "func main:int(){value item:int=1;free item;free item;return 0;}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.message().find("cannot free undefined variable: item") !=
                   std::string::npos);
        }
        try {
            (void)axiom::compile_source(
                "func sink:void(){}func main:int(){value result:int=sink();return 0;}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.message().find("initializer type mismatch: result") != std::string::npos);
        }
        try {
            (void)axiom::compile_source(
                "func invalid:void(void input){}func main:int(){return 0;}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.message().find("parameter cannot have void type") != std::string::npos);
        }
        try {
            (void)axiom::compile_source(
                "class Invalid{value item:public void;}func main:int(){return 0;}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.message().find("member cannot have void type") != std::string::npos);
        }
        try {
            (void)axiom::compile_source(
                "func sink:void(){}func main:int(){if sink()==sink();{return 1;}return 0;}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.message().find("void expression cannot be used as an operand") !=
                   std::string::npos);
        }
        auto optimized = axiom::compile_source(
            "func main:int(){value base:const int=20+1;value answer:int=base*2;return answer;}");
        assert(
            std::none_of(optimized.code.begin(), optimized.code.end(), [](const auto &instruction) {
                return instruction.opcode == axiom::bytecode::OpCode::ADD ||
                       instruction.opcode == axiom::bytecode::OpCode::multiply;
            }));
        assert(std::get<std::int64_t>(axiom::VirtualMachine(std::move(optimized)).call("main")) ==
               42);
        auto deferred_error =
            axiom::compile_source("func risky:float(){return 1/0;}func main:int(){return 0;}");
        assert(std::any_of(deferred_error.code.begin(), deferred_error.code.end(),
                           [](const auto &instruction) {
                               return instruction.opcode == axiom::bytecode::OpCode::divide;
                           }));
        auto dead_code = axiom::compile_source(
            "func side:int(){return 1;}func main:int(){value dead:int=1;value chained:int=dead+1;value effect:int=side();if 1==1; {return 42;}else{return 0;}value unreachable:int=side();return 0;}");
        const auto &optimized_main = *std::find_if(
            dead_code.functions.begin(), dead_code.functions.end(), [](const auto &function) {
                return function.name == "main";
            });
        assert(optimized_main.local_count == 0);
        const auto main_begin = dead_code.code.begin() + optimized_main.code_offset,
                   main_end = main_begin + optimized_main.code_count;
        assert(std::count_if(main_begin, main_end, [](const auto &instruction) {
                   return instruction.opcode == axiom::bytecode::OpCode::call;
               }) == 1);
        assert(std::none_of(main_begin, main_end, [](const auto &instruction) {
            return instruction.opcode == axiom::bytecode::OpCode::jump ||
                   instruction.opcode == axiom::bytecode::OpCode::BR;
        }));
        assert(std::get<std::int64_t>(axiom::VirtualMachine(std::move(dead_code)).call("main")) ==
               42);
        try {
            (void)axiom::compile_source("func main:int(){value x:bool=1;return 0;}");
            assert(false);
        } catch (const axiom::SourceError &) {
        }
        try {
            (void)axiom::compile_source(
                "func main:int(){\n// diagnostic location\nvalue broken:flaot;\nreturn 0;\n}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.line() == 3 && error.column() == 1);
            assert(std::string(error.what()).find("3:1: unknown variable type: flaot") !=
                   std::string::npos);
        }
        try {
            (void)axiom::compile_source(
                "\nfunc broken:Missing(){return 0;}\nfunc main:int(){return 0;}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.line() == 2 &&
                   std::string(error.what()).find("unknown function result type: Missing") !=
                       std::string::npos);
        }
        try {
            (void)axiom::compile_source(
                "func helper:int(int ok,Missing bad){return ok;}\nfunc main:int(){return 0;}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.line() == 1 && error.column() > 1 &&
                   std::string(error.what()).find("unknown parameter type: Missing") !=
                       std::string::npos);
        }
        (void)axiom::compile_source(
            "func keep:int(int[4] values){return 1;}func main:int(){value fixed:int[4];value bytes:byte[8];return 0;}");
        try {
            (void)axiom::compile_source("func main:int(){value invalid:byte[];return 0;}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.message().find("array length is required") != std::string::npos);
        }
        try {
            (void)axiom::compile_source("func main:int(){value invalid:byte[2]={1,2,3};return 0;}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.message().find("initializer type mismatch: invalid") != std::string::npos);
        }
        try {
            (void)axiom::compile_source("func main:int(){value bad:int[0];return 0;}");
            assert(false);
        } catch (const axiom::SourceError &) {
        }
        auto statements = axiom::compile_source(R"(
        func once:int(){
            value i:int=0;
            loop { i=i+1; if i<3; { continue; } break; }
            return i;
        }
        func main:int(){
            value i:int=0;
            value total:int=0;
            while i<6; {
                i=i+1;
                if i==2; { continue; }
                elif i>=5; { break; }
                else { total=total+i; }
            }
            switch(total){
                case 8 { return 39+once(); }
                case default { return 0; }
            }
        }
    )");
        auto statement_value = axiom::VirtualMachine(std::move(statements)).call("main");
        assert(std::get<std::int64_t>(statement_value) == 42);

        axiom::bytecode::Program arrays;
        arrays.strings = {"main", "_Fmaini"};
        arrays.constants = {std::int64_t{1}, std::int64_t{2}, std::int64_t{0}};
        arrays.functions = {{"main", "_Fmaini", 0, 0, 0, 4, 0, 7, 0}};
        arrays.code = {{axiom::bytecode::OpCode::constant, 0, 0, 0},
                       {axiom::bytecode::OpCode::constant, 0, 0, 1},
                       {axiom::bytecode::OpCode::make_array, 0, 0, 2},
                       {axiom::bytecode::OpCode::make_array, 0, 0, 1},
                       {axiom::bytecode::OpCode::constant, 0, 0, 2},
                       {axiom::bytecode::OpCode::load_index},
                       {axiom::bytecode::OpCode::RET, 0, 0, 1}};
        auto nested =
            axiom::VirtualMachine(axiom::bytecode::decode(axiom::bytecode::encode(arrays)))
                .call("main");
        auto outer = std::get<std::shared_ptr<axiom::ArrayValue>>(nested);
        if (outer->elements.size() != 2 || std::get<std::int64_t>(outer->elements[1]) != 2)
            throw std::runtime_error("nested array result mismatch");

        axiom::bytecode::Program uninitialized_array;
        uninitialized_array.strings = {"main", "_Fmaini"};
        uninitialized_array.constants = {std::monostate{}, std::int64_t{0}};
        uninitialized_array.functions = {{"main", "_Fmaini", 0, 0, 0, 2, 0, 5, 0}};
        uninitialized_array.code = {{axiom::bytecode::OpCode::constant, 0, 0, 0},
                                    {axiom::bytecode::OpCode::make_array, 0, 0, 1},
                                    {axiom::bytecode::OpCode::constant, 0, 0, 1},
                                    {axiom::bytecode::OpCode::load_index},
                                    {axiom::bytecode::OpCode::RET, 0, 0, 1}};
        try {
            (void)axiom::VirtualMachine(std::move(uninitialized_array)).call("main");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.message().find("use of uninitialized array element") != std::string::npos);
        }

        axiom::bytecode::Program objects;
        objects.strings = {"main", "_Fmaini", "Box"};
        objects.constants = {std::int64_t{42}};
        objects.functions = {{"main", "_Fmaini", 0, 0, 1, 3, 0, 8, 0}};
        objects.code = {{axiom::bytecode::OpCode::new_object, 0, 0, 2, 1},
                        {axiom::bytecode::OpCode::SLCL, 0, 0, 0},
                        {axiom::bytecode::OpCode::LLCL, 0, 0, 0},
                        {axiom::bytecode::OpCode::constant, 0, 0, 0},
                        {axiom::bytecode::OpCode::store_member, 0, 0, 0},
                        {axiom::bytecode::OpCode::pop},
                        {axiom::bytecode::OpCode::LLCL, 0, 0, 0},
                        {axiom::bytecode::OpCode::load_member, 0, 0, 0},
                        {axiom::bytecode::OpCode::RET, 0, 0, 1}};
        objects.functions[0].code_count = static_cast<std::uint32_t>(objects.code.size());
        auto member =
            axiom::VirtualMachine(axiom::bytecode::decode(axiom::bytecode::encode(objects)))
                .call("main");
        if (std::get<std::int64_t>(member) != 42)
            throw std::runtime_error("object member result mismatch");
        auto array_source = axiom::compile_source(
            "func main:int(){value a:int[4]={1,2,3,4};return a[2]+a.size();}");
        auto array_result = axiom::VirtualMachine(std::move(array_source)).call("main");
        assert(std::get<std::int64_t>(array_result) == 7);
        auto object_source = axiom::compile_source(
            "class Box{value number:private int;func init:public int(int value){self.number=value;return 0;}func get:public int(){return self.number;}}func main:int(){value box:Box=Box(40);return box.get()+2;}");
        assert(std::find_if(object_source.code.begin(), object_source.code.end(),
                            [](const auto &instruction) {
                                return instruction.opcode == axiom::bytecode::OpCode::new_object;
                            }) != object_source.code.end());
        assert(std::find_if(object_source.code.begin(), object_source.code.end(),
                            [](const auto &instruction) {
                                return instruction.opcode == axiom::bytecode::OpCode::load_member;
                            }) != object_source.code.end());
        assert(std::find_if(object_source.code.begin(), object_source.code.end(),
                            [](const auto &instruction) {
                                return instruction.opcode == axiom::bytecode::OpCode::store_member;
                            }) != object_source.code.end());
        auto object_result =
            axiom::VirtualMachine(axiom::bytecode::decode(axiom::bytecode::encode(object_source)))
                .call("main");
        assert(std::get<std::int64_t>(object_result) == 42);
        auto namespaced = axiom::compile_source(R"(
        namespace math {
            func add:int(int left,int right){return left+right;}
            class Box{
                value number:private int;
                func init:public void(int value){self.number=value;return;}
                func get:public int(){return self.number;}
            }
            class Constants{
                func two:static int(){return 2;}
            }
        }
        func main:int(){value box:math::Box=math::Box(40);return math::add(box.get(),math::Constants::two());}
    )");
        assert(std::any_of(namespaced.functions.begin(), namespaced.functions.end(),
                           [](const auto &function) {
                               return function.name == "nsp_math_add";
                           }));
        assert(std::any_of(namespaced.strings.begin(), namespaced.strings.end(),
                           [](const auto &value) {
                               return value == "nsp_math_Box";
                           }));
        assert(std::none_of(namespaced.functions.begin(), namespaced.functions.end(),
                            [](const auto &function) {
                                return function.name.find("::") != std::string::npos ||
                                       function.symbol.find("::") != std::string::npos;
                            }));
        assert(std::get<std::int64_t>(axiom::VirtualMachine(std::move(namespaced)).call("main")) ==
               42);
        try {
            (void)axiom::compile_source(
                "namespace hidden{func answer:int(){return 42;}}func main:int(){return answer();}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.message().find("undefined function: answer") != std::string::npos);
        }
        auto complete_spaces = axiom::compile_source(R"(
        class Counter{
            value total:static int=5;
            value number:private int=7;
            func init:public void(int value){self.number=value;return;}
            func init:public void(str value){return;}
            func add:static void(int amount){Counter::total=Counter::total+amount;return;}
            func get:public int(){return self.number;}
        }
        func main:int(){
            Counter::add(2);
            value first:Counter=Counter(30);
            value second:Counter;
            second=("text");
            return Counter::total+first.get()+second.get();
        }
    )");
        auto complete_result =
            axiom::VirtualMachine(axiom::bytecode::decode(axiom::bytecode::encode(complete_spaces)))
                .call("main");
        assert(std::get<std::int64_t>(complete_result) == 44);
        auto same_class_private_access = axiom::compile_source(R"(
        class Vault{
            value secret:private int;
            func init:public void(int value){self.secret=value;return;}
            func read:private int(){return self.secret;}
            func read_member:public int(Vault other){return other.secret;}
            func read_method:public int(Vault other){return other.read();}
        }
        func main:int(){
            value first:Vault=Vault(40);
            value second:Vault=Vault(2);
            return first.read_member(second)+second.read_method(first);
        }
    )");
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(same_class_private_access)).call("main")) == 42);
        auto enumerations = axiom::compile_source(R"(
        enum Direction{North,East=4,South,West,}
        func score:int(Direction value){
            switch(value){
                case Direction::North{return 10;}
                case Direction::South{return 42;}
                case default{return 0;}
            }
            return -1;
        }
        func main:int(){
            value current:Direction=Direction::South;
            if current==Direction::South;{return score(current);}
            return 0;
        }
    )");
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(enumerations)).call("main")) == 42);
        auto inherited_space = axiom::compile_source(R"(
        class Base{
            value hidden:private int=7;
            value number:override int=1;
            func init:public void(){return;}
            func answer:override int(){return self.number+2;}
        }
        class Child{
            extends Base;
            func init:public void(){self.number=40;return;}
        }
        func main:int(){value child:Child=Child();return child.answer();}
    )");
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(inherited_space)).call("main")) == 42);
        auto multilevel_inheritance = axiom::compile_source(R"(
        class Root{value number:override int=1;func init:public void(){return;}func read:override int(){return self.number;}}
        class Middle{extends Root;func init:public void(){self.number=20;return;}}
        class Leaf{extends Middle;func init:public void(){self.number=42;return;}}
        func main:int(){value leaf:Leaf=Leaf();return leaf.read();}
    )");
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(multilevel_inheritance)).call("main")) == 42);
        try {
            (void)axiom::compile_source(
                "class Child{extends Missing;func init:public void(){return;}}func main:int(){return 0;}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(std::string(error.what()).find("unknown base space: Missing") !=
                   std::string::npos);
        }
        try {
            (void)axiom::compile_source(
                "class A{extends B;func init:public void(){return;}}class B{extends A;func init:public void(){return;}}func main:int(){return 0;}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(std::string(error.what()).find("circular space inheritance") !=
                   std::string::npos);
        }
        try {
            (void)axiom::compile_source(
                "class Base{func init:public void(){return;}func hidden:public int(){return 1;}}class Child{extends Base;func init:public void(){return;}}func main:int(){value child:Child=Child();return child.hidden();}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(std::string(error.what()).find("no matching method: Child.hidden") !=
                   std::string::npos);
        }
        try {
            (void)axiom::compile_source(
                "class Base{func init:public void(){return;}}class Child{extends Base;}func main:int(){value child:Child=Child();return 0;}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(std::string(error.what())
                       .find("non-type space cannot be used as a value type: Child") !=
                   std::string::npos);
        }
        try {
            (void)axiom::compile_source(
                "class Base{func init:override void(){return;}}func main:int(){return 0;}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(std::string(error.what()).find("init method cannot be inherited: Base.init") !=
                   std::string::npos);
        }
        auto native_std = axiom::compile_source(R"(
        import std;
        func main:int(){
            value text:string=string("hello");
            value number:string=string::int_str(37);
            value joined:string=text+number;
            if joined.size()!=7;{return 0;}
            return text.size()+(int)(number);
        }
    )");
        auto native_std_result =
            axiom::VirtualMachine(axiom::bytecode::decode(axiom::bytecode::encode(native_std)))
                .call("main");
        assert(std::get<std::int64_t>(native_std_result) == 42);
        auto string_members = axiom::compile_source(R"(
        import std;
        class IndexedText{
            value data:private string;
            func init:public void(string value){self.data=value;return;}
            func []:operator string(self,index:int){return self.data[index];}
        }
        func main:int(){
            value original:string=string("Alpha\nBeta\n");
            value indexed:IndexedText=IndexedText(original);
            value upper:string=original.upper();
            value lower:string=upper.lower();
            value pieces:List<string>=original.cut(string("\n"));
            value unicode_pieces:List<string>=string("甲分乙分").cut(string("分"));
            value first_character:string=original[0];
            if first_character!="A"S or original[5]!="\n"S or indexed[1]!="l"S;{return 0;}
            if (str)(upper)!="ALPHA\nBETA\n";{return 0;}
            if (str)(lower)!="alpha\nbeta\n";{return 0;}
            if pieces.size()!=3 or pieces[0].size()!=5 or pieces[1].size()!=4 or pieces[2].size()!=0;{return 0;}
            if unicode_pieces.size()!=3 or unicode_pieces[0]!="甲"S or unicode_pieces[1]!="乙"S or unicode_pieces[2].size()!=0;{return 0;}
            return 42;
        }
    )");
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(
                       axiom::bytecode::decode(axiom::bytecode::encode(string_members)))
                       .call("main")) == 42);
        for (const auto *separator : {"", "--"}) {
            auto invalid_cut = axiom::compile_source(
                std::string(
                    "import std;func main:int(){value text:string=\"a-b\"S;value parts:List<string>=text.cut(\"") +
                separator + "\"S);return parts.size();}");
            try {
                (void)axiom::VirtualMachine(std::move(invalid_cut)).call("main");
                assert(false);
            } catch (const axiom::SourceError &error) {
                assert(error.message().find("exactly one character") != std::string::npos);
            }
        }
        try {
            (void)axiom::compile_source(
                "import std;func main:int(){value text:string=\"A\"S;text[0]=\"B\"s;return 0;}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.message().find("index assignment requires an array") != std::string::npos);
        }
        auto equality_fallbacks = axiom::compile_source(R"(
        import std;
        func ==:operator bool(int left,bool right){return true;}
        func !=:operator bool(int left,bool right){return false;}
        func main:int(){
            value first:string="same"S;
            value second:string="same"S;
            value third:string="other"S;
            if first!=second or first==third;{return 0;}
            if 2==true;{if 2!=true;{return 0;}}
            else{return 0;}
            if 1=="1"s;{return 0;}
            if 1!="1"s;{return 42;}
            return 0;
        }
    )");
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(equality_fallbacks)).call("main")) == 42);
        auto builtin_nulls_and_string_suffixes = axiom::compile_source(R"(
        import std;
        func accept_file:int(file value){return 1;}
        func main:int(){
            value raw:str="axiom"s;
            value text:string="Axiom"S;
            value integer:int=null;
            value decimal:float=null;
            value flag:bool=null;
            value octet:byte=null;
            value zero_octet:byte=0;
            value empty_raw:str=null;
            value empty_text:string=null;
            value values:List<int>=null;
            if raw!="axiom"s or (str)(text.upper())!="AXIOM"s;{return 0;}
            if integer!=0 or decimal!=0.0 or flag or octet!=zero_octet;{return 0;}
            if empty_raw!=""s or empty_text.size()!=0 or values.size()!=0;{return 0;}
            return 41+accept_file(null:file);
        }
    )");
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(axiom::bytecode::decode(axiom::bytecode::encode(
                                             builtin_nulls_and_string_suffixes)))
                       .call("main")) == 42);
        auto native_os = axiom::compile_source(R"(
        import os;
        func main:int(){
            value arguments:List<str>=os::argv();
            value platform:str=os::platform();
            if arguments.size()!=2 or arguments[0]!="alpha"s or arguments[1]!="beta"s;{return 0;}
            if platform!="windows"s and platform!="linux"s and platform!="macos"s and platform!="unknown"s;{return 0;}
            return 42;
        }
    )");
        assert(
            std::get<std::int64_t>(
                axiom::VirtualMachine(axiom::bytecode::decode(axiom::bytecode::encode(native_os)),
                                      std::vector<std::string>{"alpha", "beta"})
                    .call("main")) == 42);
        auto native_cpp = axiom::compile_source(
            "import cpp;func main:int(){if cpp::sin(cpp::PI/2)>0.99; {if cpp::cos(cpp::PI)<0.0; {return cpp::max(40,2)+cpp::stoi(\"2\");}else{return 0;}}else{return 0;}}");
        auto native_cpp_result =
            axiom::VirtualMachine(axiom::bytecode::decode(axiom::bytecode::encode(native_cpp)))
                .call("main");
        assert(std::get<std::int64_t>(native_cpp_result) == 42);
        auto dynamic_lists = axiom::compile_source(R"(
        import cpp;
        import std;
        enum Flag{Waiting,Ready}
        class Box{value number:private int;func init:public void(int value){self.number=value;return;}func get:public int(){return self.number;}}
        func main:int(){
            value numbers:List<int>=List<int>();
            numbers.new(10);numbers.new(20);numbers.delete(0);numbers[0]=40;
            value boxes:List<Box>;boxes.new(Box(2));
            value texts:List<string>=List<string>();texts.new(string("ok"));
            value flags:List<Flag>=List<Flag>();flags.new(Flag::Ready);
            if numbers.size()==1 and boxes.size()==1 and texts[0].size()==2 and flags[0]==Flag::Ready;{
                return numbers[0]+boxes[0].get();
            }
            return 0;
        }
    )");
        assert(std::any_of(dynamic_lists.code.begin(), dynamic_lists.code.end(),
                           [](const auto &instruction) {
                               return instruction.opcode == axiom::bytecode::OpCode::list_new;
                           }));
        assert(std::any_of(dynamic_lists.code.begin(), dynamic_lists.code.end(),
                           [](const auto &instruction) {
                               return instruction.opcode == axiom::bytecode::OpCode::list_delete;
                           }));
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(
                       axiom::bytecode::decode(axiom::bytecode::encode(dynamic_lists)))
                       .call("main")) == 42);
        auto containers = axiom::compile_source(R"(
        func inspect:int(container<int,str> value){if value.type=="str";{return 42;}return 0;}
        func make:container<int,str>(){return "made";}
        value setting:const container<int,str>="global";
        class Holder{
            value item:private container<int,str>=1;
            func init:public void(){return;}
            func set:public void(){self.item="member";return;}
            func kind:public str(){return self.item.type;}
        }
        func main:int(){
            value any:container=1;
            if any.type!="int";{return 0;}
            any="text";
            if any.type!="str";{return 0;}
            if setting.type!="str";{return 0;}
            if make().type!="str";{return 0;}
            value holder:Holder=Holder();holder.set();
            if holder.kind()!="str";{return 0;}
            value limited:container<int,str>=40;
            limited="answer";
            if inspect(limited)!=42;{return 0;}
            return inspect("direct");
        }
    )");
        assert(std::any_of(containers.code.begin(), containers.code.end(),
                           [](const auto &instruction) {
                               return instruction.opcode == axiom::bytecode::OpCode::make_container;
                           }));
        assert(std::any_of(containers.code.begin(), containers.code.end(),
                           [](const auto &instruction) {
                               return instruction.opcode == axiom::bytecode::OpCode::container_type;
                           }));
        assert(
            std::get<std::int64_t>(
                axiom::VirtualMachine(axiom::bytecode::decode(axiom::bytecode::encode(containers)))
                    .call("main")) == 42);
        try {
            (void)axiom::compile_source(
                "func main:int(){value bad:container<int,str>=true;return 0;}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.message().find("initializer type mismatch: bad") != std::string::npos);
        }
        try {
            (void)axiom::compile_source(
                "func main:int(){value bad:container;return bad.type==\"int\";}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.message().find("use of uninitialized variable: bad") != std::string::npos);
        }
        try {
            (void)axiom::compile_source(
                "func main:int(){value item:container=1;item.type=\"int\";return 0;}");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.message().find("container.type is read-only") != std::string::npos);
        }
        auto integer_math = axiom::compile_source(
            "import cpp;import std;func main:int(){value angle:float=cpp::sin(67);value text:string=(string)(angle);oiput::printf(text);return 42;}");
        assert(std::any_of(
            integer_math.code.begin(), integer_math.code.end(), [&](const auto &instruction) {
                return (instruction.opcode == axiom::bytecode::OpCode::call ||
                        instruction.opcode == axiom::bytecode::OpCode::LCALL) &&
                       axiom::bytecode::instruction_annotation(integer_math, instruction)
                               .find("sin") != std::string::npos;
            }));
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(integer_math)).call("main")) == 42);
        auto native_file = axiom::compile_source(R"(
        import std;
        func main:int(){
            value first:file=file("native_std_test.txt");
            value second:file=file("native_std_test_second.txt");
            first.overwrite(string("abc"));
            second.overwrite(string("abcdef"));
            return first.size()*10+second.size();
        }
    )");
        auto native_file_result = axiom::VirtualMachine(std::move(native_file)).call("main");
        assert(std::get<std::int64_t>(native_file_result) == 36);
        std::filesystem::remove("native_std_test_second.txt");
        try {
            (void)axiom::compile_source(
                "class Secret{value number:private int;func init:public int(){return 0;}}func main:int(){value x:Secret=Secret();return x.number;}");
            assert(false);
        } catch (const axiom::SourceError &) {
        }
        try {
            (void)axiom::compile_source(
                "class Tools{func answer:static int(){return 42;}}func main:int(){value x:Tools;return 0;}");
            assert(false);
        } catch (const axiom::SourceError &) {
        }
        try {
            (void)axiom::compile_source(
                "class Pair{func init:public int(int n,str s){return n;}}func main:int(){value x:Pair=Pair(1,2);return 0;}");
            assert(false);
        } catch (const axiom::SourceError &) {
        }
        try {
            (void)axiom::compile_source("func main:int(){break;return 0;}");
            assert(false);
        } catch (const axiom::SourceError &) {
        }
        const auto library_directory = std::filesystem::current_path() / "library_pipeline_test";
        std::filesystem::remove_all(library_directory);
        std::filesystem::create_directories(library_directory);
        const auto standard_directory = library_directory / "std";
        std::filesystem::create_directories(standard_directory);
        {
            std::ofstream standard(standard_directory / "priority.ax");
            standard << "export\nfunc selected:public int(){return 42;}";
        }
        {
            std::ofstream local(library_directory / "priority.ax");
            local << "export\nfunc selected:public int(){return 1;}";
        }
        {
            std::ofstream application(library_directory / "priority_app.ax");
            application << "import priority;func main:int(){return selected();}";
        }
        auto priority_program =
            axiom::compile_file(library_directory / "priority_app.ax", {standard_directory});
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(priority_program)).call("main")) == 42);
        {
            std::ofstream standard(standard_directory / "standard_only.ax");
            standard << "export\nfunc standard_answer:public int(){return 42;}";
        }
        {
            std::ofstream application(library_directory / "standard_app.ax");
            application
                << "from std import standard_only;func main:int(){return standard_answer();}";
        }
        auto standard_program =
            axiom::compile_file(library_directory / "standard_app.ax", {standard_directory});
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(standard_program)).call("main")) == 42);
        {
            std::ofstream local(library_directory / "local_only.ax");
            local << "export\nfunc local_answer:public int(){return 42;}";
        }
        {
            std::ofstream application(library_directory / "local_app.ax");
            application << "from local import local_only;func main:int(){return local_answer();}";
        }
        auto local_program =
            axiom::compile_file(library_directory / "local_app.ax", {standard_directory});
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(local_program)).call("main")) == 42);
        {
            std::ofstream linked(library_directory / "linked_part.ax");
            linked << "func linked_answer:int(){return 42;}";
        }
        {
            std::ofstream application(library_directory / "linked_app.ax");
            application << "from file import linked_part;func main:int(){return linked_answer();}";
        }
        auto file_link_program =
            axiom::compile_file(library_directory / "linked_app.ax", {standard_directory});
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(file_link_program)).call("main")) == 42);
        {
            std::ofstream library(library_directory / "math.ax");
            library << "export\nfunc add:public int(int left,int right){return left+right;}";
        }
        {
            std::ofstream application(library_directory / "app.ax");
            application
                << "import math;func main:int(){value result:int=add(20,22);return result;}";
        }
        auto linked = axiom::compile_file(library_directory / "app.ax");
        auto linked_result =
            axiom::VirtualMachine(axiom::bytecode::decode(axiom::bytecode::encode(linked)))
                .call("main");
        assert(std::get<std::int64_t>(linked_result) == 42);
        auto library_artifacts = axiom::compile_library_file(library_directory / "math.ax");
        {
            std::ofstream library(library_directory / "switchlib.ax");
            library << "export;import std;func boot:int(){return pick(\"exit\"S);}"
                       "func pick:static int(text:string){switch(text){"
                       "case \"exit\"S{return 42;}case default{return 1;}}return 0;}";
        }
        auto switch_library = axiom::compile_library_file(library_directory / "switchlib.ax");
        auto switch_roundtrip =
            axiom::bytecode::decode(axiom::bytecode::encode(switch_library.program));
        assert(std::get<std::int64_t>(
                   axiom::VirtualMachine(std::move(switch_roundtrip)).call("boot")) == 42);
        auto decoded_library =
            axiom::bytecode::decode(axiom::bytecode::encode(library_artifacts.program));
        assert(decoded_library.functions.size() == 1 && decoded_library.functions[0].name == "add");
        assert(library_artifacts.symbols == "add|function|_Faddiii|int|int,int\n");
        axiom::bytecode::write_file(library_artifacts.program, library_directory / "math.axbin");
        {
            std::ofstream symbols(library_directory / "math.symbol", std::ios::binary);
            symbols << library_artifacts.symbols;
        }
        std::filesystem::remove(library_directory / "math.ax");
        auto external_app = axiom::compile_file(library_directory / "app.ax");
        assert(external_app.dependencies == std::vector<std::string>{"math.axbin"});
        assert(std::any_of(external_app.code.begin(), external_app.code.end(),
                           [](const auto &instruction) {
                               return instruction.opcode == axiom::bytecode::OpCode::LCALL;
                           }));
        auto external_bytes = axiom::bytecode::encode(external_app);
        auto external_result =
            axiom::VirtualMachine(axiom::bytecode::decode(external_bytes), library_directory)
                .call("main");
        assert(std::get<std::int64_t>(external_result) == 42);
        {
            std::ofstream operator_library(library_directory / "operatorlib.ax");
            operator_library << "export\nfunc +:operator int(int left,int right){return 42;}";
        }
        auto operator_artifacts = axiom::compile_library_file(library_directory / "operatorlib.ax");
        assert(operator_artifacts.symbols.find("|free_operator|") != std::string::npos);
        axiom::bytecode::write_file(operator_artifacts.program,
                                    library_directory / "operatorlib.axbin");
        {
            std::ofstream symbols(library_directory / "operatorlib.symbol", std::ios::binary);
            symbols << operator_artifacts.symbols;
        }
        std::filesystem::remove(library_directory / "operatorlib.ax");
        {
            std::ofstream operator_app(library_directory / "operator_app.ax");
            operator_app << "import operatorlib;func main:int(){return 1+2;}";
        }
        auto operator_app_program = axiom::compile_file(library_directory / "operator_app.ax");
        auto operator_app_result =
            axiom::VirtualMachine(
                axiom::bytecode::decode(axiom::bytecode::encode(operator_app_program)),
                library_directory)
                .call("main");
        assert(std::get<std::int64_t>(operator_app_result) == 42);
        {
            std::ofstream null_library(library_directory / "nulllib.ax");
            null_library << "export\nfunc null:operator int(){return 42;}";
        }
        auto null_artifacts = axiom::compile_library_file(library_directory / "nulllib.ax");
        axiom::bytecode::write_file(null_artifacts.program, library_directory / "nulllib.axbin");
        {
            std::ofstream symbols(library_directory / "nulllib.symbol", std::ios::binary);
            symbols << null_artifacts.symbols;
        }
        std::filesystem::remove(library_directory / "nulllib.ax");
        {
            std::ofstream null_app(library_directory / "null_app.ax");
            null_app << "import nulllib;func main:int(){value result:int=null;return result;}";
        }
        auto null_app_program = axiom::compile_file(library_directory / "null_app.ax");
        auto null_app_result = axiom::VirtualMachine(axiom::bytecode::decode(
                                                         axiom::bytecode::encode(null_app_program)),
                                                     library_directory)
                                   .call("main");
        assert(std::get<std::int64_t>(null_app_result) == 42);
        {
            std::ofstream box_library(library_directory / "boxlib.ax");
            box_library
                << "export\npublic class Box{value number:private int;func init:public void(int value){self.number=value;return;}func get:public int(){return self.number;}}";
        }
        auto box_artifacts = axiom::compile_library_file(library_directory / "boxlib.ax");
        axiom::bytecode::write_file(box_artifacts.program, library_directory / "boxlib.axbin");
        {
            std::ofstream symbols(library_directory / "boxlib.symbol", std::ios::binary);
            symbols << box_artifacts.symbols;
        }
        std::filesystem::remove(library_directory / "boxlib.ax");
        {
            std::ofstream box_app(library_directory / "box_app.ax");
            box_app << "import boxlib;func main:int(){value box:Box=Box(42);return box.get();}";
        }
        auto box_program = axiom::compile_file(library_directory / "box_app.ax");
        auto box_result =
            axiom::VirtualMachine(axiom::bytecode::decode(axiom::bytecode::encode(box_program)),
                                  library_directory)
                .call("main");
        assert(std::get<std::int64_t>(box_result) == 42);
        {
            std::ofstream enum_library(library_directory / "enumlib.ax");
            enum_library
                << "export\nenum Answer{Wrong=1,Right=42}\nfunc keep:public int(){return 0;}";
        }
        auto enum_artifacts = axiom::compile_library_file(library_directory / "enumlib.ax");
        axiom::bytecode::write_file(enum_artifacts.program, library_directory / "enumlib.axbin");
        {
            std::ofstream symbols(library_directory / "enumlib.symbol", std::ios::binary);
            symbols << enum_artifacts.symbols;
        }
        std::filesystem::remove(library_directory / "enumlib.ax");
        {
            std::ofstream enum_app(library_directory / "enum_app.ax");
            enum_app
                << "import enumlib;func main:int(){value answer:Answer=Answer::Right;switch(answer){case Answer::Right{return 42;}case default{return 0;}}return 0;}";
        }
        auto enum_program = axiom::compile_file(library_directory / "enum_app.ax");
        auto enum_result =
            axiom::VirtualMachine(axiom::bytecode::decode(axiom::bytecode::encode(enum_program)),
                                  library_directory)
                .call("main");
        assert(std::get<std::int64_t>(enum_result) == 42);
        {
            std::ofstream inheritance_library(library_directory / "inheritance.ax");
            inheritance_library
                << "export\npublic class Base{value number:override int=1;func init:public void(){return;}func answer:override int(){return self.number;}}public class Child{extends Base;func init:public void(int value){self.number=value;return;}}";
        }
        auto inheritance_artifacts =
            axiom::compile_library_file(library_directory / "inheritance.ax");
        axiom::bytecode::write_file(inheritance_artifacts.program,
                                    library_directory / "inheritance.axbin");
        {
            std::ofstream symbols(library_directory / "inheritance.symbol", std::ios::binary);
            symbols << inheritance_artifacts.symbols;
        }
        std::filesystem::remove(library_directory / "inheritance.ax");
        {
            std::ofstream inheritance_app(library_directory / "inheritance_app.ax");
            inheritance_app
                << "import inheritance;func main:int(){value child:Child=Child(42);return child.answer();}";
        }
        auto inheritance_program = axiom::compile_file(library_directory / "inheritance_app.ax");
        auto inheritance_result =
            axiom::VirtualMachine(
                axiom::bytecode::decode(axiom::bytecode::encode(inheritance_program)),
                library_directory)
                .call("main");
        assert(std::get<std::int64_t>(inheritance_result) == 42);
        for (const auto &item :
             std::array<std::pair<std::string, int>, 2>{{{"alpha", 40}, {"beta", 2}}}) {
            const auto source = library_directory / (item.first + ".ax"),
                       binary = library_directory / (item.first + ".axbin"),
                       symbols = library_directory / (item.first + ".symbol");
            {
                std::ofstream library(source);
                library << "export\nvalue base:const int=" << item.second
                        << ";func choose:public int(){return base;}";
            }
            auto artifacts = axiom::compile_library_file(source);
            axiom::bytecode::write_file(artifacts.program, binary);
            {
                std::ofstream output(symbols, std::ios::binary);
                output << artifacts.symbols;
            }
            std::filesystem::remove(source);
        }
        {
            std::ofstream application(library_directory / "qualified_app.ax");
            application
                << "import alpha;import beta;value base:const int=0;func choose:int(){return 0;}func main:int(){return lib_alpha$base+lib_beta$base+lib_alpha$choose()+lib_beta$choose()+static$base+static$choose()-42;}";
        }
        auto qualified_program = axiom::compile_file(library_directory / "qualified_app.ax");
        auto qualified_result =
            axiom::VirtualMachine(
                axiom::bytecode::decode(axiom::bytecode::encode(qualified_program)),
                library_directory)
                .call("main");
        assert(std::get<std::int64_t>(qualified_result) == 42);
        {
            std::ofstream application(library_directory / "ambiguous_app.ax");
            application << "import alpha;import beta;func main:int(){return choose();}";
        }
        try {
            (void)axiom::compile_file(library_directory / "ambiguous_app.ax");
            assert(false);
        } catch (const axiom::SourceError &error) {
            assert(error.message().find("ambiguous function reference: choose") !=
                   std::string::npos);
        }
        {
            std::ofstream first(library_directory / "first.ax");
            first << "export\nimport second;func one:public int(){return 1;}";
        }
        {
            std::ofstream second(library_directory / "second.ax");
            second << "export\nimport first;func two:public int(){return 2;}";
        }
        {
            std::ofstream cycle(library_directory / "cycle.ax");
            cycle << "import first;func main:int(){return one();}";
        }
        try {
            (void)axiom::compile_file(library_directory / "cycle.ax");
            assert(false);
        } catch (const axiom::SourceError &) {
        }
        std::cout << "native lexer/parser/checker/compiler/vm: OK\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
