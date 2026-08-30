#include "axiom/aot.hpp"
#include <fstream>
#include <iostream>
int main(){
    try{
        const auto root=std::filesystem::path(AXIOM_TEST_SOURCE_DIR);
        auto program=axiom::compile_file(root/"examples"/"basic.ax");
        auto artifacts=axiom::generate_aot(program,"basic.hpp");
        if(artifacts.source.find("int main()") == std::string::npos||artifacts.source.find("axbin[]") == std::string::npos||artifacts.header.find("long long run()") == std::string::npos)throw std::runtime_error("generated AOT artifacts are incomplete");
        const auto directory=std::filesystem::temp_directory_path();auto binary=directory/"axiom_aot_basic.axbin",cpp=directory/"axiom_aot_basic.cpp",header=directory/"axiom_aot_basic.hpp";
        axiom::bytecode::write_file(program,binary);axiom::generate_aot_files(binary,cpp,header);
        if(!std::filesystem::is_regular_file(cpp)||!std::filesystem::is_regular_file(header))throw std::runtime_error("AOT output pair was not written");
        std::error_code cleanup_error;std::filesystem::remove(binary,cleanup_error);std::filesystem::remove(cpp,cleanup_error);std::filesystem::remove(header,cleanup_error);
        std::cout<<"AOT generation passed\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
