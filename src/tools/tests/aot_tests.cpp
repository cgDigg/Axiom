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
        const auto directory=std::filesystem::temp_directory_path();auto binary=directory/"axiom_aot_basic.axbin",cpp=directory/"axiom_aot_basic.cpp",header=directory/"axiom_aot_basic.hpp",file_source=directory/"axiom_aot_file.ax";
        axiom::bytecode::write_file(program,binary);axiom::generate_aot_files(binary,cpp,header);
        if(!std::filesystem::is_regular_file(cpp)||!std::filesystem::is_regular_file(header))throw std::runtime_error("AOT output pair was not written");
        {std::ofstream source(file_source);source<<"import std;import cpp;enum Mode{Read,Write=4}func main:int(){value selected:Mode=Mode::Write;value values:List<int>=List<int>();values.new(1);values.delete(0);value handle:file=file(\"a.txt\");if selected==Mode::Read;{return 0;}return handle.size()+values.size();}";}
        auto file_module=axiom::load_aot_module_file(file_source);auto file_cpp=axiom::generate_cpp(file_module);
        if(file_cpp.find("struct ax_type_file")==std::string::npos||file_cpp.find("std::string native_state")==std::string::npos||file_cpp.find("ax_file_size")==std::string::npos)throw std::runtime_error("source AOT file type support is incomplete");
        if(file_cpp.find("long long ax_static_Mode_Read = 0LL")==std::string::npos||file_cpp.find("std::shared_ptr<ax_type_Mode>")!=std::string::npos)throw std::runtime_error("source AOT enum support is incomplete");
        if(file_cpp.find("std::vector<long long>")==std::string::npos||file_cpp.find("ax_list_new")==std::string::npos||file_cpp.find("ax_list_delete")==std::string::npos)throw std::runtime_error("source AOT List support is incomplete");
        std::error_code cleanup_error;std::filesystem::remove(binary,cleanup_error);std::filesystem::remove(cpp,cleanup_error);std::filesystem::remove(header,cleanup_error);std::filesystem::remove(file_source,cleanup_error);
        std::cout<<"AOT generation passed\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
