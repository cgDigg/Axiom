#include "axiom/aot.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
int main(){
    try{
        const auto root=std::filesystem::path(AXIOM_TEST_SOURCE_DIR);
        auto program=axiom::compile_file(root/"examples"/"basic.ax");
        auto artifacts=axiom::generate_aot(program,"basic.hpp");
        if(artifacts.source.find("int main()") == std::string::npos||artifacts.source.find("static const Instruction code[]") == std::string::npos||artifacts.source.find("axiom/language.hpp") != std::string::npos||artifacts.header.find("long long run()") == std::string::npos)throw std::runtime_error("generated AOT artifacts are incomplete or not standalone");
        auto file_program=axiom::compile_source("import std;func main:int(){value first:file=file(\"a.txt\");value second:file=file(\"b.txt\");return first.size()+second.size();}");
        auto file_artifacts=axiom::generate_aot(file_program,"file.hpp");
        if(file_artifacts.source.find("static std::string file_path")!=std::string::npos||file_artifacts.source.find("object_of(args.at(0))->state")==std::string::npos)throw std::runtime_error("bytecode AOT file objects do not keep independent state");
        auto empty_header_artifacts=axiom::generate_aot(file_program,"file.hpp",{std::filesystem::path{}});
        if(empty_header_artifacts.source.find("#include \"\"")!=std::string::npos)throw std::runtime_error("AOT emitted an empty include path");
        program.strings.push_back(std::string("\xE6\x88\x91\xE6\x98\xAF\xE7\x8C\xAA"));program.constants.push_back(program.strings.back());
        auto unicode=axiom::generate_aot(program,"unicode.hpp");
        if(std::any_of(unicode.source.begin(),unicode.source.end(),[](unsigned char value){return value>=0x80;}))throw std::runtime_error("generated AOT source is not ASCII-safe");
        auto library=axiom::generate_aot(program,"math.hpp",{},true,{program.functions.front().symbol});
        if(library.source.find("int main()")!=std::string::npos||library.header.find("AXIOM_AOT_EXPORT") == std::string::npos||library.source.find(program.functions.front().symbol)==std::string::npos||library.header.find("namespace axiom_aot_math") == std::string::npos)throw std::runtime_error("AOT library exports are incomplete");
        const auto directory=std::filesystem::temp_directory_path();auto binary=directory/"axiom_aot_basic.axbin",cpp=directory/"axiom_aot_basic.cpp",header=directory/"axiom_aot_basic.hpp",file_source=directory/"axiom_aot_file.ax",library_source=directory/"axiom_aot_math.ax",library_binary=directory/"axiom_aot_math.axbin",library_symbols=directory/"axiom_aot_math.symbol",library_cpp=directory/"axiom_aot_math.cpp",library_header=directory/"axiom_aot_math.hpp",dependency_binary=directory/"axiom_aot_dependency.axbin",dependency_cpp=directory/"axiom_aot_dependency.cpp",dependency_header=directory/"axiom_aot_dependency.hpp",imported_header=directory/"helper.hpp",alpha_source=directory/"aot_alpha.ax",beta_source=directory/"aot_beta.ax",qualified_source=directory/"aot_qualified.ax";
        axiom::bytecode::write_file(program,binary);axiom::generate_aot_files(binary,cpp,header);
        if(!std::filesystem::is_regular_file(cpp)||!std::filesystem::is_regular_file(header))throw std::runtime_error("AOT output pair was not written");
        {std::ofstream source(library_source);source<<"export;func add:int(int left,int right){return left+right;}";}
        auto compiled_library=axiom::compile_library_file(library_source);axiom::bytecode::write_file(compiled_library.program,library_binary);{std::ofstream symbols(library_symbols);symbols<<compiled_library.symbols;}
        axiom::generate_aot_files(library_binary,library_cpp,library_header,{},true);{std::ifstream generated(library_cpp);std::string text(std::istreambuf_iterator<char>(generated),{});if(text.find("int main()")!=std::string::npos||text.find("_Faddiii")==std::string::npos)throw std::runtime_error("file AOT library mode did not export public symbols");}
        auto dependency_program=program;dependency_program.dependencies={"helper.axbin"};axiom::bytecode::write_file(dependency_program,dependency_binary);{std::ofstream imported(imported_header);imported<<"#pragma once\n";}axiom::generate_aot_files(dependency_binary,dependency_cpp,dependency_header);{std::ifstream generated(dependency_cpp);std::string text(std::istreambuf_iterator<char>(generated),{});if(text.find("#include \"helper.hpp\"")==std::string::npos)throw std::runtime_error("AOT did not quote-include the dependency header");}
        {std::ofstream source(file_source);source<<"import std;import cpp;value offset:const int=2;enum Mode{Read,Write=4}func main:int(){value selected:Mode=Mode::Write;value values:List<int>=List<int>();values.new(1);values.delete(0);value handle:file=file(\"a.txt\");if selected==Mode::Read;{return 0;}return handle.size()+values.size()+offset;}";}
        auto file_module=axiom::load_aot_module_file(file_source);auto file_cpp=axiom::generate_cpp(file_module);
        if(file_cpp.find("struct ax_type_file")==std::string::npos||file_cpp.find("std::string native_state")==std::string::npos||file_cpp.find("ax_file_size")==std::string::npos)throw std::runtime_error("source AOT file type support is incomplete");
        if(file_cpp.find("long long ax_static_Mode_Read = 0LL")==std::string::npos||file_cpp.find("std::shared_ptr<ax_type_Mode>")!=std::string::npos)throw std::runtime_error("source AOT enum support is incomplete");
        if(file_cpp.find("std::vector<long long>")==std::string::npos||file_cpp.find("ax_list_new")==std::string::npos||file_cpp.find("ax_list_delete")==std::string::npos)throw std::runtime_error("source AOT List support is incomplete");
        if(file_cpp.find("const long long ax_global___root_offset = 2LL;")==std::string::npos)throw std::runtime_error("source AOT global const support is incomplete");
        {std::ofstream source(alpha_source);source<<"export\nfunc choose:public int(){return 40;}";}{std::ofstream source(beta_source);source<<"export\nfunc choose:public int(){return 2;}";}{std::ofstream source(qualified_source);source<<"import aot_alpha;import aot_beta;func main:int(){return lib_aot_alpha$choose()+lib_aot_beta$choose();}";}
        auto qualified_module=axiom::load_aot_module_file(qualified_source);auto qualified_cpp=axiom::generate_cpp(qualified_module);if(qualified_cpp.find("ax_fn__Fchoosei_from_aot_alpha")==std::string::npos||qualified_cpp.find("ax_fn__Fchoosei_from_aot_beta")==std::string::npos)throw std::runtime_error("source AOT caller qualifier support is incomplete");
        std::error_code cleanup_error;for(const auto&path:{binary,cpp,header,file_source,library_source,library_binary,library_symbols,library_cpp,library_header,dependency_binary,dependency_cpp,dependency_header,imported_header,alpha_source,beta_source,qualified_source})std::filesystem::remove(path,cleanup_error);
        std::cout<<"AOT generation passed\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
