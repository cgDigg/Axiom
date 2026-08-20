#include "mclang/language.hpp"
#include <iostream>
#include <vector>
int main(int argc,char**argv){
    if(argc<2){std::cerr<<"usage: langcl <input.lang> [-o output.mclbc] [-I directory|--library-path directory]\n";return 2;}
    try{
        std::filesystem::path input,output;std::vector<std::filesystem::path>libraries;
        for(int index=1;index<argc;++index){std::string argument=argv[index];if(argument=="-o"){if(++index>=argc)throw mclang::SourceError("-o requires a path");output=argv[index];}else if(argument=="-I"||argument=="--library-path"){if(++index>=argc)throw mclang::SourceError(argument+" requires a directory");libraries.emplace_back(argv[index]);}else if(input.empty())input=argument;else throw mclang::SourceError("unexpected argument: "+argument);}
        if(input.empty())throw mclang::SourceError("missing input source file");if(output.empty())output=input,output.replace_extension(".mclbc");
        mclang::bytecode::write_file(mclang::compile_file(input,libraries),output);std::cout<<"generated "<<output.string()<<'\n';return 0;
    }catch(const std::exception&e){std::cerr<<"compile error: "<<e.what()<<'\n';return 1;}
}
