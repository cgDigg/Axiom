#include "axiom/language.hpp"
#include <fstream>
#include <iostream>
#include <vector>
int main(int argc,char**argv){
    if(argc<2){std::cerr<<"usage: axiomc <input.ax> [--library] [-o output.axbin] [-I directory|--library-path directory]\n";return 2;}
    std::filesystem::path input;
    try{
        std::filesystem::path output;std::vector<std::filesystem::path>libraries;bool library_mode{};
        for(int index=1;index<argc;++index){std::string argument=argv[index];if(argument=="--library")library_mode=true;else if(argument=="-o"){if(++index>=argc)throw axiom::SourceError("-o requires a path");output=argv[index];}else if(argument=="-I"||argument=="--library-path"){if(++index>=argc)throw axiom::SourceError(argument+" requires a directory");libraries.emplace_back(argv[index]);}else if(input.empty())input=argument;else throw axiom::SourceError("unexpected argument: "+argument);}
        if(input.empty())throw axiom::SourceError("missing input source file");if(input.extension()!=".ax")throw axiom::SourceError("Axiom source file must use the .ax extension");if(output.empty())output=input,output.replace_extension(".axbin");if(output.extension()!=".axbin")throw axiom::SourceError("Axiom bytecode output must use the .axbin extension");
        if(library_mode){auto artifacts=axiom::compile_library_file(input,libraries);axiom::bytecode::write_file(artifacts.program,output);auto symbol_path=output;symbol_path.replace_extension(".symbol");std::ofstream symbols(symbol_path,std::ios::binary|std::ios::trunc);if(!symbols)throw axiom::SourceError("cannot write symbol file: "+symbol_path.string());symbols<<artifacts.symbols;if(!symbols)throw axiom::SourceError("cannot finish symbol file: "+symbol_path.string());std::cout<<"generated "<<output.string()<<" and "<<symbol_path.string()<<'\n';}
        else{axiom::bytecode::write_file(axiom::compile_file(input,libraries),output);std::cout<<"generated "<<output.string()<<'\n';}return 0;
    }catch(const axiom::SourceError&e){
        if(e.has_location()&&!input.empty()){std::ifstream source(input,std::ios::binary);std::string text(std::istreambuf_iterator<char>(source),{});std::cerr<<axiom::format_source_diagnostic(text,e,input.string())<<'\n';}
        else std::cerr<<"compile error: "<<e.what()<<'\n';return 1;
    }catch(const std::exception&e){std::cerr<<"compile error: "<<e.what()<<'\n';return 1;}
}
