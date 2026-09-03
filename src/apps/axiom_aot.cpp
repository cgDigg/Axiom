#include "axiom/aot.hpp"
#include <iostream>

int main(int argc,char**argv){
    if(argc<2){std::cerr<<"usage: axiom-aot <input.axbin> [--library|-LIB] [-o output.cpp] [--header output.hpp] [-I|--header-dir directory]\n";return 2;}
    try{
        std::filesystem::path input,output,header;std::vector<std::filesystem::path>header_directories;bool library_mode{};
        for(int index=1;index<argc;++index){
            std::string argument=argv[index];
            if(argument=="--library"||argument=="-LIB")library_mode=true;
            else if(argument=="-o"){if(++index>=argc)throw axiom::SourceError("-o requires a path");output=argv[index];}
            else if(argument=="--header"){if(++index>=argc)throw axiom::SourceError("--header requires a path");header=argv[index];}
            else if(argument=="-I"||argument=="--header-dir"){if(++index>=argc)throw axiom::SourceError(argument+" requires a directory");header_directories.emplace_back(argv[index]);}
            else if(input.empty())input=argument;
            else throw axiom::SourceError("unexpected argument: "+argument);
        }
        if(input.empty())throw axiom::SourceError("missing input source file");
        if(input.extension()!=".axbin")throw axiom::SourceError("Axiom-AOT accepts precompiled .axbin files; compile source with axiomc first");
        if(output.empty())output=input,output.replace_extension(".cpp");
        if(output.extension()!=".cpp")throw axiom::SourceError("AOT output must use the .cpp extension");
        if(header.empty())header=output,header.replace_extension(".hpp");
        axiom::generate_aot_files(input,output,header,header_directories,library_mode);std::cout<<"generated "<<output.string()<<" and "<<header.string()<<(library_mode?" (library)":"")<<'\n';return 0;
    }catch(const std::exception&e){std::cerr<<"AOT error: "<<e.what()<<'\n';return 1;}
}
