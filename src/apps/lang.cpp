#include "mclang/language.hpp"
#include <iostream>
int main(int argc,char**argv){if(argc!=2){std::cerr<<"usage: lang <input.mclbc>\n";return 2;}try{auto path=std::filesystem::path(argv[1]);auto value=mclang::VirtualMachine(mclang::bytecode::read_file(path),std::filesystem::absolute(path).parent_path()).call("main");std::visit([](const auto&v){using T=std::decay_t<decltype(v)>;if constexpr(!std::is_same_v<T,std::monostate>)std::cout<<v<<'\n';},value);return 0;}catch(const std::exception&e){std::cerr<<"runtime error: "<<e.what()<<'\n';return 1;}}
