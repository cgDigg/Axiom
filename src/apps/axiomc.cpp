#include "axiom/language.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <vector>
namespace {
std::string read_source(const std::filesystem::path&path){
    if(path.empty())return{};
    std::ifstream input(path,std::ios::binary);
    if(!input)return{};
    std::ostringstream text;text<<input.rdbuf();return text.str();
}
void print_warning(const std::string&source,const axiom::Diagnostic&diagnostic){
    std::cerr<<"warning: "<<diagnostic.message<<'\n';
    if(diagnostic.line&&!source.empty())std::cerr<<axiom::render_source_marker(source,diagnostic.line,{{diagnostic.column,diagnostic.length,'~'}})<<'\n';
}
void print_error(const std::string&source,const axiom::SourceError&error){
    for(const auto&diagnostic:axiom::pending_diagnostics())
        if(!error.has_location()||diagnostic.line!=error.line())print_warning(source,diagnostic);
    std::cerr<<"compile error: "<<error.what()<<'\n';
    if(error.has_location()&&!source.empty()){
        std::vector<axiom::MarkerSpan>spans{{error.column(),0,'^'}};
        for(const auto&diagnostic:axiom::pending_diagnostics())
            if(diagnostic.line==error.line())spans.push_back({diagnostic.column,diagnostic.length,'~'});
        std::cerr<<axiom::render_source_marker(source,error.line(),spans)<<'\n';
    }
}
}
int main(int argc,char**argv){
    if(argc<2){std::cerr<<"usage: axiomc <input.ax> [--library] [-o output.axbin] [-I directory|--library-path directory]\n";return 2;}
    std::filesystem::path input,output;std::vector<std::filesystem::path>libraries;bool library_mode{};
    try{
        for(int index=1;index<argc;++index){std::string argument=argv[index];if(argument=="--library")library_mode=true;else if(argument=="-o"){if(++index>=argc)throw axiom::SourceError("-o requires a path");output=argv[index];}else if(argument=="-I"||argument=="--library-path"){if(++index>=argc)throw axiom::SourceError(argument+" requires a directory");libraries.emplace_back(argv[index]);}else if(input.empty())input=argument;else throw axiom::SourceError("unexpected argument: "+argument);}
        if(input.empty())throw axiom::SourceError("missing input source file");if(input.extension()!=".ax")throw axiom::SourceError("Axiom source file must use the .ax extension");if(output.empty())output=input,output.replace_extension(".axbin");if(output.extension()!=".axbin")throw axiom::SourceError("Axiom bytecode output must use the .axbin extension");
        axiom::pending_diagnostics().clear();
        if(library_mode){auto artifacts=axiom::compile_library_file(input,libraries);axiom::bytecode::write_file(artifacts.program,output);auto symbol_path=output;symbol_path.replace_extension(".symbol");std::ofstream symbols(symbol_path,std::ios::binary|std::ios::trunc);if(!symbols)throw axiom::SourceError("cannot write symbol file: "+symbol_path.string());symbols<<artifacts.symbols;if(!symbols)throw axiom::SourceError("cannot finish symbol file: "+symbol_path.string());std::cout<<"generated "<<output.string()<<" and "<<symbol_path.string()<<'\n';}
        else{axiom::bytecode::write_file(axiom::compile_file(input,libraries),output);std::cout<<"generated "<<output.string()<<'\n';}
        for(const auto&diagnostic:axiom::pending_diagnostics())print_warning(read_source(input),diagnostic);
        return 0;
    }catch(const axiom::SourceError&e){
        print_error(read_source(input),e);return 1;
    }catch(const std::exception&e){
        std::cerr<<"compile error: "<<e.what()<<'\n';return 1;
    }
}
