#include "mclang/language.hpp"
#include <algorithm>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
int main(){
    auto valid_names=mclang::Lexer("func _Main2:int(){value Alpha_9:int=0;return Alpha_9;}").scan();assert(!valid_names.empty());
    try{(void)mclang::Lexer("func 1main:int(){return 0;}").scan();assert(false);}catch(const mclang::SourceError&error){assert(error.line()==1&&error.column()==6);assert(error.message().find("identifier cannot start with a digit")!=std::string::npos);}
    try{(void)mclang::Lexer("func 中文:int(){return 0;}").scan();assert(false);}catch(const mclang::SourceError&error){assert(error.line()==1&&error.column()==6);assert(error.message().find("ASCII")!=std::string::npos);}
    mclang::Parser space_parser(mclang::Lexer("class Box{value number:public int;func init:public int(int value){return value;}func get:private int(){return 1;}}func main:int(){return 0;}").scan());
    auto space_module=space_parser.parse();
    assert(space_module.spaces.size()==1&&space_module.spaces[0].name=="Box");
    assert(space_module.spaces[0].members.size()==1&&space_module.spaces[0].members[0].name=="number");
    assert(space_module.spaces[0].methods.size()==2&&space_module.spaces[0].methods[0].owner=="Box");
    assert(space_module.spaces[0].methods[0].visibility==mclang::Visibility::public_access);
    assert(space_module.spaces[0].methods[1].visibility==mclang::Visibility::private_access);
    assert(!space_module.spaces[0].non_type);
    auto fixed=mclang::Type::array(mclang::Type::integer,4);
    auto dynamic=mclang::Type::array(mclang::Type::byte);
    assert(fixed.display()=="int[4]" && fixed.element_type()==mclang::Type::integer);
    assert(dynamic.display()=="byte[]" && !dynamic.length.has_value());
    assert(mclang::Type::custom("Box").display()=="Box");
    assert(mclang::type_code(mclang::Type::array(mclang::Type::integer,4))=="ia");
    assert(mclang::function_symbol("add",{mclang::Type::integer,mclang::Type::integer},mclang::Type::integer)=="_Faddiii");
    assert(mclang::function_symbol("convert",{mclang::Type::integer,mclang::Type::string},mclang::Type::integer)=="_Fconvertisi");
    assert(mclang::space_symbol("Box")=="_CBox");
    assert(mclang::function_symbol("get",{},mclang::Type::integer,"Box")=="_CBox@_Fgeti");
    assert(mclang::function_symbol("answer",{},mclang::Type::integer,"Tools",true)=="_NI_CTools@_Fansweri");
    auto program=mclang::compile_source(R"(
        func add:int(int a,int b){ return a+b; }
        func main:int(){ value n:int=add(20,22); if n==42; { return n; } else { return 0; } }
    )");
    auto bytes=mclang::bytecode::encode(program);
    assert(program.functions.at(0).symbol=="_Faddiii");
    assert(program.functions.at(1).symbol=="_Fmaini");
    auto value=mclang::VirtualMachine(mclang::bytecode::decode(bytes)).call("main");
    assert(std::get<std::int64_t>(value)==42);
    auto void_program=mclang::compile_source("func no_return:void(){}func empty_return:void(){return;}func main:int(){no_return();empty_return();return 42;}");
    assert(std::get<std::int64_t>(mclang::VirtualMachine(std::move(void_program)).call("main"))==42);
    try{(void)mclang::compile_source("func sink:void(){}func main:int(){value result:int=sink();return 0;}");assert(false);}
    catch(const mclang::SourceError&error){assert(error.message().find("void expression cannot initialize variable")!=std::string::npos);}
    try{(void)mclang::compile_source("func invalid:void(void input){}func main:int(){return 0;}");assert(false);}
    catch(const mclang::SourceError&error){assert(error.message().find("parameter cannot have void type")!=std::string::npos);}
    try{(void)mclang::compile_source("class Invalid{value item:public void;}func main:int(){return 0;}");assert(false);}
    catch(const mclang::SourceError&error){assert(error.message().find("member cannot have void type")!=std::string::npos);}
    try{(void)mclang::compile_source("func sink:void(){}func main:int(){if sink()==sink();{return 1;}return 0;}");assert(false);}
    catch(const mclang::SourceError&error){assert(error.message().find("void expression cannot be used as an operand")!=std::string::npos);}
    auto optimized=mclang::compile_source("func main:int(){value base:const int=20+1;value answer:int=base*2;return answer;}");
    assert(std::none_of(optimized.code.begin(),optimized.code.end(),[](const auto&instruction){return instruction.opcode==mclang::bytecode::OpCode::add||instruction.opcode==mclang::bytecode::OpCode::multiply;}));
    assert(std::get<std::int64_t>(mclang::VirtualMachine(std::move(optimized)).call("main"))==42);
    auto deferred_error=mclang::compile_source("func risky:float(){return 1/0;}func main:int(){return 0;}");
    assert(std::any_of(deferred_error.code.begin(),deferred_error.code.end(),[](const auto&instruction){return instruction.opcode==mclang::bytecode::OpCode::divide;}));
    auto dead_code=mclang::compile_source("func side:int(){return 1;}func main:int(){value dead:int=1;value chained:int=dead+1;value effect:int=side();if 1==1; {return 42;}else{return 0;}value unreachable:int=side();return 0;}");
    const auto&optimized_main=*std::find_if(dead_code.functions.begin(),dead_code.functions.end(),[](const auto&function){return function.name=="main";});
    assert(optimized_main.local_count==0);
    const auto main_begin=dead_code.code.begin()+optimized_main.code_offset,main_end=main_begin+optimized_main.code_count;
    assert(std::count_if(main_begin,main_end,[](const auto&instruction){return instruction.opcode==mclang::bytecode::OpCode::call;})==1);
    assert(std::none_of(main_begin,main_end,[](const auto&instruction){return instruction.opcode==mclang::bytecode::OpCode::jump||instruction.opcode==mclang::bytecode::OpCode::jump_if_false;}));
    assert(std::get<std::int64_t>(mclang::VirtualMachine(std::move(dead_code)).call("main"))==42);
    try{(void)mclang::compile_source("func main:int(){value x:bool=1;return 0;}");assert(false);}
    catch(const mclang::SourceError&){}
    try{(void)mclang::compile_source("func main:int(){\n// diagnostic location\nvalue broken:flaot;\nreturn 0;\n}");assert(false);}
    catch(const mclang::SourceError&error){assert(error.line()==3&&error.column()==1);assert(std::string(error.what()).find("3:1: unknown variable type: flaot")!=std::string::npos);}
    try{(void)mclang::compile_source("\nfunc broken:Missing(){return 0;}\nfunc main:int(){return 0;}");assert(false);}
    catch(const mclang::SourceError&error){assert(error.line()==2&&std::string(error.what()).find("unknown function result type: Missing")!=std::string::npos);}
    try{(void)mclang::compile_source("func helper:int(int ok,Missing bad){return ok;}\nfunc main:int(){return 0;}");assert(false);}
    catch(const mclang::SourceError&error){assert(error.line()==1&&error.column()>1&&std::string(error.what()).find("unknown parameter type: Missing")!=std::string::npos);}
    (void)mclang::compile_source("func keep:int(int[4] values){return 1;}func main:int(){value fixed:int[4];value bytes:byte[];return 0;}");
    try{(void)mclang::compile_source("func main:int(){value bad:int[0];return 0;}");assert(false);}
    catch(const mclang::SourceError&){}
    auto statements=mclang::compile_source(R"(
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
    auto statement_value=mclang::VirtualMachine(std::move(statements)).call("main");
    assert(std::get<std::int64_t>(statement_value)==42);

    mclang::bytecode::Program arrays;
    arrays.strings={"main","_Fmaini"}; arrays.constants={std::int64_t{1},std::int64_t{2},std::int64_t{0}};
    arrays.functions={{"main","_Fmaini",0,0,0,4,0,7,0}};
    arrays.code={{mclang::bytecode::OpCode::constant,0,0,0},{mclang::bytecode::OpCode::constant,0,0,1},
        {mclang::bytecode::OpCode::make_array,0,0,2},{mclang::bytecode::OpCode::make_array,0,0,1},
        {mclang::bytecode::OpCode::constant,0,0,2},{mclang::bytecode::OpCode::load_index},{mclang::bytecode::OpCode::return_value}};
    auto nested=mclang::VirtualMachine(mclang::bytecode::decode(mclang::bytecode::encode(arrays))).call("main");
    auto outer=std::get<std::shared_ptr<mclang::ArrayValue>>(nested);
    if(outer->elements.size()!=2 || std::get<std::int64_t>(outer->elements[1])!=2)throw std::runtime_error("nested array result mismatch");

    mclang::bytecode::Program objects;
    objects.strings={"main","_Fmaini","Box"}; objects.constants={std::int64_t{42}};
    objects.functions={{"main","_Fmaini",0,0,1,3,0,8,0}};
    objects.code={{mclang::bytecode::OpCode::new_object,0,0,2,1},{mclang::bytecode::OpCode::store_local,0,0,0},
        {mclang::bytecode::OpCode::load_local,0,0,0},{mclang::bytecode::OpCode::constant,0,0,0},
        {mclang::bytecode::OpCode::store_member,0,0,0},{mclang::bytecode::OpCode::pop},
        {mclang::bytecode::OpCode::load_local,0,0,0},{mclang::bytecode::OpCode::load_member,0,0,0},
        {mclang::bytecode::OpCode::return_value}};
    objects.functions[0].code_count=static_cast<std::uint32_t>(objects.code.size());
    auto member=mclang::VirtualMachine(mclang::bytecode::decode(mclang::bytecode::encode(objects))).call("main");
    if(std::get<std::int64_t>(member)!=42)throw std::runtime_error("object member result mismatch");
    auto array_source=mclang::compile_source("func main:int(){value a:int[4]={1,2,3,4};return a[2]+a.size();}");
    auto array_result=mclang::VirtualMachine(std::move(array_source)).call("main");
    assert(std::get<std::int64_t>(array_result)==7);
    auto object_source=mclang::compile_source("class Box{value number:private int;func init:public int(int value){self.number=value;return 0;}func get:public int(){return self.number;}}func main:int(){value box:Box=Box(40);return box.get()+2;}");
    assert(std::find_if(object_source.code.begin(),object_source.code.end(),[](const auto&instruction){return instruction.opcode==mclang::bytecode::OpCode::new_object;})!=object_source.code.end());
    assert(std::find_if(object_source.code.begin(),object_source.code.end(),[](const auto&instruction){return instruction.opcode==mclang::bytecode::OpCode::load_member;})!=object_source.code.end());
    assert(std::find_if(object_source.code.begin(),object_source.code.end(),[](const auto&instruction){return instruction.opcode==mclang::bytecode::OpCode::store_member;})!=object_source.code.end());
    auto object_result=mclang::VirtualMachine(mclang::bytecode::decode(mclang::bytecode::encode(object_source))).call("main");
    assert(std::get<std::int64_t>(object_result)==42);
    auto complete_spaces=mclang::compile_source(R"(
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
    auto complete_result=mclang::VirtualMachine(mclang::bytecode::decode(mclang::bytecode::encode(complete_spaces))).call("main");
    assert(std::get<std::int64_t>(complete_result)==44);
    auto inherited_space=mclang::compile_source(R"(
        class Base{
            value hidden:private int=7;
            value number:override int=1;
            func init:public void(){return;}
            func answer:override int(){return self.number+2;}
        }
        class Child{
            override Base;
            func init:public void(){self.number=40;return;}
        }
        func main:int(){value child:Child=Child();return child.answer();}
    )");
    assert(std::get<std::int64_t>(mclang::VirtualMachine(std::move(inherited_space)).call("main"))==42);
    auto multilevel_inheritance=mclang::compile_source(R"(
        class Root{value number:override int=1;func init:public void(){return;}func read:override int(){return self.number;}}
        class Middle{override Root;func init:public void(){self.number=20;return;}}
        class Leaf{override Middle;func init:public void(){self.number=42;return;}}
        func main:int(){value leaf:Leaf=Leaf();return leaf.read();}
    )");
    assert(std::get<std::int64_t>(mclang::VirtualMachine(std::move(multilevel_inheritance)).call("main"))==42);
    try{(void)mclang::compile_source("class Child{override Missing;func init:public void(){return;}}func main:int(){return 0;}");assert(false);}catch(const mclang::SourceError&error){assert(std::string(error.what()).find("unknown base space: Missing")!=std::string::npos);}
    try{(void)mclang::compile_source("class A{override B;func init:public void(){return;}}class B{override A;func init:public void(){return;}}func main:int(){return 0;}");assert(false);}catch(const mclang::SourceError&error){assert(std::string(error.what()).find("circular space inheritance")!=std::string::npos);}
    try{(void)mclang::compile_source("class Base{func init:public void(){return;}func hidden:public int(){return 1;}}class Child{override Base;func init:public void(){return;}}func main:int(){value child:Child=Child();return child.hidden();}");assert(false);}catch(const mclang::SourceError&error){assert(std::string(error.what()).find("no matching method: Child.hidden")!=std::string::npos);}
    try{(void)mclang::compile_source("class Base{func init:public void(){return;}}class Child{override Base;}func main:int(){value child:Child=Child();return 0;}");assert(false);}catch(const mclang::SourceError&error){assert(std::string(error.what()).find("non-type space cannot be used as a value type: Child")!=std::string::npos);}
    auto native_std=mclang::compile_source(R"(
        import std;
        func main:int(){
            value text:string=string("hello");
            value number:string=string::int_str(37);
            return text.size()+object::string_int(number);
        }
    )");
    auto native_std_result=mclang::VirtualMachine(mclang::bytecode::decode(mclang::bytecode::encode(native_std))).call("main");
    assert(std::get<std::int64_t>(native_std_result)==42);
    auto native_cpp=mclang::compile_source("import cpp;func main:int(){if cpp::sin(cpp::PI)>0.99; {if cpp::cos(cpp::PI)<0.0; {return cpp::max(40,2)+cpp::stoi(\"2\");}else{return 0;}}else{return 0;}}");
    auto native_cpp_result=mclang::VirtualMachine(mclang::bytecode::decode(mclang::bytecode::encode(native_cpp))).call("main");
    assert(std::get<std::int64_t>(native_cpp_result)==42);
    auto integer_math=mclang::compile_source("import cpp;import std;func main:int(){value angle:float=cpp::sin(67);value text:string=object::float_string(angle);ioput::printf(text);return 42;}");
    assert(integer_math.functions.size()==4);
    assert(std::get<std::int64_t>(mclang::VirtualMachine(std::move(integer_math)).call("main"))==42);
    auto native_file=mclang::compile_source(R"(
        import std;
        func main:int(){
            file::init("native_std_test.txt");
            file::overwrite(string("abc"));
            return file::size();
        }
    )");
    auto native_file_result=mclang::VirtualMachine(std::move(native_file)).call("main");
    assert(std::get<std::int64_t>(native_file_result)==3);
    try{(void)mclang::compile_source("class Secret{value number:private int;func init:public int(){return 0;}}func main:int(){value x:Secret=Secret();return x.number;}");assert(false);}
    catch(const mclang::SourceError&){}
    try{(void)mclang::compile_source("class Tools{func answer:static int(){return 42;}}func main:int(){value x:Tools;return 0;}");assert(false);}
    catch(const mclang::SourceError&){}
    try{(void)mclang::compile_source("class Pair{func init:public int(int n,str s){return n;}}func main:int(){value x:Pair=Pair(1,2);return 0;}");assert(false);}
    catch(const mclang::SourceError&){}
    try{(void)mclang::compile_source("func main:int(){break;return 0;}");assert(false);}
    catch(const mclang::SourceError&){}
    const auto library_directory=std::filesystem::current_path()/"library_pipeline_test";std::filesystem::remove_all(library_directory);std::filesystem::create_directories(library_directory);
    {std::ofstream library(library_directory/"math.lang");library<<"export\nfunc add:public int(int left,int right){return left+right;}";}
    {std::ofstream application(library_directory/"app.lang");application<<"import math;func main:int(){return add(20,22);}";}
    auto linked=mclang::compile_file(library_directory/"app.lang");auto linked_result=mclang::VirtualMachine(mclang::bytecode::decode(mclang::bytecode::encode(linked))).call("main");assert(std::get<std::int64_t>(linked_result)==42);
    auto library_artifacts=mclang::compile_library_file(library_directory/"math.lang");auto decoded_library=mclang::bytecode::decode(mclang::bytecode::encode(library_artifacts.program));assert(decoded_library.functions.size()==1&&decoded_library.functions[0].name=="add");assert(library_artifacts.symbols=="add|function|_Faddiii|int|int,int\n");
    mclang::bytecode::write_file(library_artifacts.program,library_directory/"math.lbc");{std::ofstream symbols(library_directory/"math.symbol",std::ios::binary);symbols<<library_artifacts.symbols;}std::filesystem::remove(library_directory/"math.lang");
    auto external_app=mclang::compile_file(library_directory/"app.lang");assert(external_app.dependencies==std::vector<std::string>{"math.lbc"});auto external_bytes=mclang::bytecode::encode(external_app);
    auto external_result=mclang::VirtualMachine(mclang::bytecode::decode(external_bytes),library_directory).call("main");assert(std::get<std::int64_t>(external_result)==42);
    {std::ofstream box_library(library_directory/"boxlib.lang");box_library<<"export\npublic class Box{value number:private int;func init:public void(int value){self.number=value;return;}func get:public int(){return self.number;}}";}
    auto box_artifacts=mclang::compile_library_file(library_directory/"boxlib.lang");mclang::bytecode::write_file(box_artifacts.program,library_directory/"boxlib.lbc");{std::ofstream symbols(library_directory/"boxlib.symbol",std::ios::binary);symbols<<box_artifacts.symbols;}std::filesystem::remove(library_directory/"boxlib.lang");
    {std::ofstream box_app(library_directory/"box_app.lang");box_app<<"import boxlib;func main:int(){value box:Box=Box(42);return box.get();}";}
    auto box_program=mclang::compile_file(library_directory/"box_app.lang");auto box_result=mclang::VirtualMachine(mclang::bytecode::decode(mclang::bytecode::encode(box_program)),library_directory).call("main");assert(std::get<std::int64_t>(box_result)==42);
    {std::ofstream inheritance_library(library_directory/"inheritance.lang");inheritance_library<<"export\npublic class Base{value number:override int=1;func init:public void(){return;}func answer:override int(){return self.number;}}public class Child{override Base;func init:public void(int value){self.number=value;return;}}";}
    auto inheritance_artifacts=mclang::compile_library_file(library_directory/"inheritance.lang");mclang::bytecode::write_file(inheritance_artifacts.program,library_directory/"inheritance.lbc");{std::ofstream symbols(library_directory/"inheritance.symbol",std::ios::binary);symbols<<inheritance_artifacts.symbols;}std::filesystem::remove(library_directory/"inheritance.lang");
    {std::ofstream inheritance_app(library_directory/"inheritance_app.lang");inheritance_app<<"import inheritance;func main:int(){value child:Child=Child(42);return child.answer();}";}
    auto inheritance_program=mclang::compile_file(library_directory/"inheritance_app.lang");auto inheritance_result=mclang::VirtualMachine(mclang::bytecode::decode(mclang::bytecode::encode(inheritance_program)),library_directory).call("main");assert(std::get<std::int64_t>(inheritance_result)==42);
    {std::ofstream first(library_directory/"first.lang");first<<"export\nimport second;func one:public int(){return 1;}";}
    {std::ofstream second(library_directory/"second.lang");second<<"export\nimport first;func two:public int(){return 2;}";}
    {std::ofstream cycle(library_directory/"cycle.lang");cycle<<"import first;func main:int(){return one();}";}
    try{(void)mclang::compile_file(library_directory/"cycle.lang");assert(false);}catch(const mclang::SourceError&){}
    std::cout<<"native lexer/parser/checker/compiler/vm: OK\n";
}
