#include "mclang/language.hpp"
#include <algorithm>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
int main(){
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
    try{(void)mclang::compile_source("func main:int(){value x:bool=1;return 0;}");assert(false);}
    catch(const mclang::SourceError&){}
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
    auto native_cpp=mclang::compile_source("import cpp;func main:int(){return cpp::max(40,2)+cpp::stoi(\"2\");}");
    auto native_cpp_result=mclang::VirtualMachine(mclang::bytecode::decode(mclang::bytecode::encode(native_cpp))).call("main");
    assert(std::get<std::int64_t>(native_cpp_result)==42);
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
    const auto library_directory=std::filesystem::current_path()/"library_pipeline_test";std::filesystem::create_directories(library_directory);
    {std::ofstream library(library_directory/"math.lang");library<<"export\nfunc add:public int(int left,int right){return left+right;}";}
    {std::ofstream application(library_directory/"app.lang");application<<"import math;func main:int(){return add(20,22);}";}
    auto linked=mclang::compile_file(library_directory/"app.lang");auto linked_result=mclang::VirtualMachine(mclang::bytecode::decode(mclang::bytecode::encode(linked))).call("main");assert(std::get<std::int64_t>(linked_result)==42);
    {std::ofstream first(library_directory/"first.lang");first<<"export\nimport second;func one:public int(){return 1;}";}
    {std::ofstream second(library_directory/"second.lang");second<<"export\nimport first;func two:public int(){return 2;}";}
    {std::ofstream cycle(library_directory/"cycle.lang");cycle<<"import first;func main:int(){return one();}";}
    try{(void)mclang::compile_file(library_directory/"cycle.lang");assert(false);}catch(const mclang::SourceError&){}
    std::cout<<"native lexer/parser/checker/compiler/vm: OK\n";
}
