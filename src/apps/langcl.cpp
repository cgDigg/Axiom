#include "mclang/language.hpp"
#include <fstream>
#include <iostream>
#include <vector>
int main(int argc,char**argv){
    if(argc<2){std::cerr<<"usage: langcl <input.lang> [--library] [-o output.mclbc|output.lbc] [-I directory|--library-path directory]\n";return 2;}
    try{
        std::filesystem::path input,output;std::vector<std::filesystem::path>libraries;bool library_mode{};
        for(int index=1;index<argc;++index){std::string argument=argv[index];if(argument=="--library")library_mode=true;else if(argument=="-o"){if(++index>=argc)throw mclang::SourceError("-o requires a path");output=argv[index];}else if(argument=="-I"||argument=="--library-path"){if(++index>=argc)throw mclang::SourceError(argument+" requires a directory");libraries.emplace_back(argv[index]);}else if(input.empty())input=argument;else throw mclang::SourceError("unexpected argument: "+argument);}
        if(input.empty())throw mclang::SourceError("missing input source file");if(output.empty())output=input,output.replace_extension(library_mode?".lbc":".mclbc");
        if(library_mode){auto artifacts=mclang::compile_library_file(input,libraries);mclang::bytecode::write_file(artifacts.program,output);auto symbol_path=output;symbol_path.replace_extension(".symbol");std::ofstream symbols(symbol_path,std::ios::binary|std::ios::trunc);if(!symbols)throw mclang::SourceError("cannot write symbol file: "+symbol_path.string());symbols<<artifacts.symbols;if(!symbols)throw mclang::SourceError("cannot finish symbol file: "+symbol_path.string());std::cout<<"generated "<<output.string()<<" and "<<symbol_path.string()<<'\n';}
        else{mclang::bytecode::write_file(mclang::compile_file(input,libraries),output);std::cout<<"generated "<<output.string()<<'\n';}return 0;
    }catch(const std::exception&e){std::cerr<<"compile error: "<<e.what()<<'\n';return 1;}
}
