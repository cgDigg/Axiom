#include "axiom/aot.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace axiom {
namespace {
std::string cpp_id(std::string_view text){
    std::ostringstream out;
    for(unsigned char c:text){
        if(std::isalnum(c)||c=='_')out<<static_cast<char>(c);
        else out<<'_'<<std::hex<<std::setw(2)<<std::setfill('0')<<static_cast<unsigned>(c)<<'_';
    }
    return out.str();
}
std::string fn_id(std::string_view symbol){return "ax_fn_"+cpp_id(symbol);}
std::string fn_id(std::string_view symbol,std::string_view origin){return origin.empty()?fn_id(symbol):fn_id(std::string(symbol)+"_from_"+std::string(origin));}
std::string type_id(std::string_view name){return "ax_type_"+cpp_id(name);}
std::string static_id(std::string_view owner,std::string_view name){return "ax_static_"+cpp_id(owner)+"_"+cpp_id(name);}
std::string global_id(std::string_view origin,std::string_view name){return "ax_global_"+cpp_id(origin)+"_"+cpp_id(name);}
std::string function_key(const std::string&symbol,const std::string&origin){return symbol+'\x1f'+origin;}
std::string cpp_type(const Type&type){
    if(type.is_container())return "AxContainer";
    if(type.is_handle())return "std::shared_ptr<"+cpp_type(type.element_type())+">";
    if(type.is_array()){
        auto element=cpp_type(type.element_type());
        return type.length?"std::array<"+element+", "+std::to_string(*type.length)+">":"std::vector<"+element+">";
    }
    switch(type.kind){
    case TypeKind::integer:return "long long";
    case TypeKind::floating:return "long double";
    case TypeKind::boolean:return "bool";
    case TypeKind::string:return "std::string";
    case TypeKind::byte:return "std::uint8_t";
    case TypeKind::void_type:return "void";
    case TypeKind::custom:
        if(type.name=="string")return "std::string";
        return "std::shared_ptr<"+type_id(type.name)+">";
    case TypeKind::array:case TypeKind::list:case TypeKind::generic:case TypeKind::handle:case TypeKind::container:break;
    }
    throw SourceError("unsupported AOT type: "+type.display());
}
std::string cpp_quote(const std::string&value){
    std::ostringstream out;out<<'"';
    for(unsigned char c:value)switch(c){
    case '\\':out<<"\\\\";break;case '"':out<<"\\\"";break;
    case '\n':out<<"\\n";break;case '\r':out<<"\\r";break;case '\t':out<<"\\t";break;
    default:
        // Keep generated files ASCII-only. MSVC otherwise reads UTF-8 without a BOM
        // using the active code page and may consume a quote as a DBCS trail byte.
        if(c<0x20||c>=0x7f)out<<'\\'<<static_cast<char>('0'+((c>>6)&7))<<static_cast<char>('0'+((c>>3)&7))<<static_cast<char>('0'+(c&7));
        else out<<static_cast<char>(c);
    }
    out<<'"';return out.str();
}
std::string bytecode_type_code(std::uint32_t type){
    switch(static_cast<TypeKind>(type)){
    case TypeKind::integer:return "i";
    case TypeKind::floating:return "f";
    case TypeKind::boolean:return "b";
    case TypeKind::string:return "s";
    case TypeKind::byte:return "y";
    case TypeKind::custom:return "string";
    case TypeKind::void_type:return "v";
    case TypeKind::array:case TypeKind::list:case TypeKind::generic:case TypeKind::handle:case TypeKind::container:break;
    }
    throw SourceError("unsupported external AOT type");
}
std::vector<std::string> c_parameter_codes(const bytecode::Function&function){
    auto marker=function.symbol.rfind("_F"+function.name);
    if(marker==std::string::npos)throw SourceError("invalid C extension symbol: "+function.symbol);
    auto codes=function.symbol.substr(marker+2+function.name.size());
    auto result_code=bytecode_type_code(function.return_type);
    if(!codes.ends_with(result_code))throw SourceError("invalid C extension return type in symbol: "+function.symbol);
    codes.resize(codes.size()-result_code.size());
    std::vector<std::string>result;
    for(std::uint32_t index=0;index<function.parameter_count;++index){
        if(codes.starts_with("string")){result.emplace_back("string");codes.erase(0,6);}
        else if(!codes.empty()&&std::string_view("ifbsy").find(codes.front())!=std::string_view::npos){result.emplace_back(1,codes.front());codes.erase(0,1);}
        else throw SourceError("unsupported C extension parameter type in symbol: "+function.symbol);
    }
    if(!codes.empty())throw SourceError("invalid C extension signature: "+function.symbol);
    return result;
}
std::vector<Type> parameter_types(const FunctionAst&function){
    std::vector<Type>result;for(const auto&parameter:function.parameters)result.push_back(parameter.type);return result;
}
std::string source_function_symbol(const FunctionAst&function){return ast_function_symbol(function);}

class CppEmitter {
public:
    explicit CppEmitter(ModuleAst&module):module_(module){
        for(auto&space:module.spaces){
            spaces_[space.name]=&space;
            for(auto&method:space.methods){auto symbol=source_function_symbol(method);functions_.emplace(symbol,&method);functions_[function_key(symbol,method.origin)]=&method;}
        }
        for(auto&function:module.functions){auto symbol=source_function_symbol(function);functions_.emplace(symbol,&function);functions_[function_key(symbol,function.origin)]=&function;}
    }
    std::string emit(const std::vector<std::filesystem::path>&headers){
        out_<<"// Generated by Axiom-AOT. Requires C++20.\n"
            <<"#include <any>\n#include <array>\n#include <algorithm>\n#include <cctype>\n#include <cmath>\n#include <cstdint>\n"
            <<"#include <filesystem>\n#include <fstream>\n#include <iostream>\n#include <memory>\n#include <stdexcept>\n"
            <<"#include <string>\n#include <type_traits>\n#include <vector>\n";
        for(const auto&header:headers)out_<<"#include "<<cpp_quote(header.generic_string())<<"\n";
        out_<<"\nnamespace axiom_generated {\n";
        for(auto&space:module_.spaces)if(is_data_space(space))out_<<"struct "<<type_id(space.name)<<";\n";
        emit_runtime();
        for(auto&space:module_.spaces)if(is_data_space(space))emit_space(space);
        emit_statics();
        emit_prototypes();
        emit_factories();
        for(auto&space:module_.spaces)for(auto&method:space.methods)if(has_body(method))emit_function(method);
        for(auto&function:module_.functions)if(has_body(function))emit_function(function);
        out_<<"}\n\n";
        auto main=std::find_if(module_.functions.begin(),module_.functions.end(),
            [](const FunctionAst&f){return f.name=="main"&&f.parameters.empty();});
        if(main==module_.functions.end())throw SourceError("AOT executable requires main");
        auto symbol=function_symbol(main->name,{},main->result);
        out_<<"int main(int argc,char** argv){try{axiom_generated::ax_process_arguments.assign(argv+1,argv+argc);";
        if(main->result==Type::void_type)out_<<"axiom_generated::"<<fn_id(symbol,main->origin)<<"();return 0;";
        else out_<<"return static_cast<int>(axiom_generated::"<<fn_id(symbol,main->origin)<<"());";
        out_<<"}catch(const std::exception& e){std::cerr<<\"Axiom runtime error: \"<<e.what()<<'\\n';return 1;}}\n";
        return out_.str();
    }
private:
    ModuleAst&module_;
    std::ostringstream out_;
    std::unordered_map<std::string,SpaceAst*>spaces_;
    std::unordered_map<std::string,FunctionAst*>functions_;
    std::unordered_map<std::string,unsigned>versions_;
    Type current_result_{Type::void_type};
    unsigned indent_{},temporary_{};

    bool is_data_space(const SpaceAst&s)const{return !s.non_type&&s.name!="string";}
    static bool has_body(const FunctionAst&f){return !f.body.empty()&&!f.c_external&&f.native_name.empty();}
    std::string pad()const{return std::string(indent_*4,' ');}
    std::string emitted_type(const Type&type)const{
        if(type.is_array()){
            auto element=emitted_type(type.element_type());
            return type.length?"std::array<"+element+", "+std::to_string(*type.length)+">":"std::vector<"+element+">";
        }
        if(type.is_custom()){auto found=spaces_.find(type.name);if(found!=spaces_.end()&&found->second->enumeration)return "long long";}
        return cpp_type(type);
    }
    void emit_runtime(){
        out_<<R"CPP(
inline std::vector<std::string> ax_process_arguments;
inline std::string ax_platform(){
#if defined(_WIN32)
    return "windows";
#elif defined(__APPLE__)
    return "macos";
#elif defined(__linux__)
    return "linux";
#else
    return "unknown";
#endif
}
inline std::string ax_to_string(const std::string& value){return value;}
struct AxContainer { std::any value; std::string type; };
template<class T> AxContainer ax_make_container(T value,const char* type){return AxContainer{std::any(std::move(value)),type};}
inline std::string ax_to_string(bool value){return value?"true":"false";}
template<class T> std::string ax_to_string(T value){
    if constexpr(std::is_floating_point_v<T>)return std::to_string(static_cast<long double>(value));
    else return std::to_string(value);
}
inline long long ax_print(const std::string& value){std::cout<<value;return 0;}
inline std::string ax_input(const std::string& prompt){
    std::cout<<prompt;std::string value;std::getline(std::cin,value);return value;
}
inline long long ax_file_init(std::string& state,const std::string& path){
    state=path;std::ofstream stream(state,std::ios::app);
    if(!stream)throw std::runtime_error("cannot initialize file: "+state);return 0;
}
inline std::string ax_file_read(const std::string& path){
    std::ifstream stream(path,std::ios::binary);if(!stream)throw std::runtime_error("cannot read file");
    return std::string(std::istreambuf_iterator<char>(stream),{});
}
inline long long ax_file_write(const std::string& path,const std::string& value,bool append){
    std::ofstream stream(path,std::ios::binary|(append?std::ios::app:std::ios::trunc));
    if(!stream)throw std::runtime_error("cannot write file");
    stream.write(value.data(),static_cast<std::streamsize>(value.size()));return static_cast<long long>(value.size());
}
inline long long ax_file_size(const std::string& path){return static_cast<long long>(std::filesystem::file_size(path));}
inline bool ax_file_binary(const std::string& path){
    std::ifstream stream(path,std::ios::binary);for(char value;stream.get(value);)if(value=='\0')return true;return false;
}
inline std::vector<std::uint8_t> ax_file_bread(const std::string& path){
    std::vector<std::uint8_t> result;std::ifstream stream(path,std::ios::binary);
    for(char value;stream.get(value);)result.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(value)));return result;
}
inline long long ax_file_bwrite(const std::string& path,const std::vector<std::uint8_t>& values,bool append){
    std::ofstream stream(path,std::ios::binary|(append?std::ios::app:std::ios::trunc));
    if(!stream)throw std::runtime_error("cannot write file");
    for(auto value:values)stream.put(static_cast<char>(value));return static_cast<long long>(values.size());
}
inline std::size_t ax_index(long long index,std::size_t size){
    if(index<0||static_cast<std::size_t>(index)>=size)throw std::out_of_range("array index out of range");
    return static_cast<std::size_t>(index);
}
template<class T> long long ax_list_new(std::vector<T>& values,T value){values.push_back(std::move(value));return static_cast<long long>(values.size());}
template<class T> long long ax_list_delete(std::vector<T>& values,long long index){
    auto position=ax_index(index,values.size());values.erase(values.begin()+static_cast<std::ptrdiff_t>(position));return static_cast<long long>(values.size());
}
inline std::string ax_string_case(std::string value,bool upper){
    for(char& item:value){auto byte=static_cast<unsigned char>(item);item=static_cast<char>(upper?std::toupper(byte):std::tolower(byte));}return value;
}
inline std::vector<std::string> ax_string_cut(const std::string& value,const std::string& word){
    if(word.empty())throw std::runtime_error("string.cut word cannot be empty");std::vector<std::string> result;std::size_t begin=0;
    for(;;){auto end=value.find(word,begin);result.push_back(value.substr(begin,end==std::string::npos?end:end-begin));if(end==std::string::npos)break;begin=end+word.size();}return result;
}
)CPP";
    }
    void emit_space(SpaceAst&space){
        out_<<"struct "<<type_id(space.name);
        if(!space.base_name.empty())out_<<" : "<<type_id(space.base_name);
        out_<<" {\n";
        for(auto&member:space.members)if(member.visibility!=Visibility::static_access){
            out_<<"    "<<emitted_type(member.type)<<" m_"<<cpp_id(member.name);
            if(member.initializer){auto value=expr(*member.initializer);if(member.type.is_container()&&!member.initializer->inferred.is_container())value="ax_make_container("+value+","+cpp_quote(member.initializer->inferred.display())+")";out_<<" = "<<value;}else out_<<"{}";
            out_<<";\n";
        }
        if(space.name=="file")out_<<"    std::string native_state;\n";
        out_<<"};\n";
    }
    void emit_statics(){
        for(auto&space:module_.spaces)for(auto&member:space.members)
            if(member.visibility==Visibility::static_access){
                out_<<emitted_type(member.type)<<' '<<static_id(space.name,member.name);
                if(member.initializer){auto value=expr(*member.initializer);if(member.type.is_container()&&!member.initializer->inferred.is_container())value="ax_make_container("+value+","+cpp_quote(member.initializer->inferred.display())+")";out_<<" = "<<value;}else out_<<"{}";
                out_<<";\n";
            }
        for(auto&global:module_.globals){auto value=expr(*global.initializer);if(global.type.is_container()&&!global.initializer->inferred.is_container())value="ax_make_container("+value+","+cpp_quote(global.initializer->inferred.display())+")";out_<<"const "<<emitted_type(global.type)<<' '<<global_id(global.origin,global.name)<<" = "<<value<<";\n";}
    }
    std::string signature(const FunctionAst&f,bool prototype){
        auto symbol=source_function_symbol(f);
        std::ostringstream result;result<<emitted_type(f.result)<<' '<<fn_id(symbol,f.origin)<<'(';
        bool comma=false;
        if(!f.owner.empty()&&!f.non_type_owner&&f.visibility!=Visibility::static_access){
            result<<"std::shared_ptr<"<<type_id(f.owner)<<"> self";comma=true;
        }
        for(auto&parameter:f.parameters){
            if(comma)result<<", ";
            result<<emitted_type(parameter.type)<<" v_"<<cpp_id(parameter.name)<<"_0";comma=true;
        }
        result<<')';if(prototype)result<<';';return result.str();
    }
    void emit_prototypes(){
        for(auto&space:module_.spaces)for(auto&method:space.methods)if(has_body(method))out_<<signature(method,true)<<"\n";
        for(auto&function:module_.functions)if(has_body(function))out_<<signature(function,true)<<"\n";
    }
    std::string factory_name(const FunctionAst&method)const{
        return "ax_make_"+cpp_id(source_function_symbol(method));
    }
    void emit_factories(){
        for(auto&space:module_.spaces)if(is_data_space(space))
            for(auto&method:space.methods)if(method.name=="init"&&method.visibility==Visibility::public_access){
                out_<<"std::shared_ptr<"<<type_id(space.name)<<"> "<<factory_name(method)<<'(';
                for(std::size_t i=0;i<method.parameters.size();++i){
                    if(i)out_<<", ";out_<<emitted_type(method.parameters[i].type)<<" a"<<i;
                }
                out_<<"){auto value=std::make_shared<"<<type_id(space.name)<<">();";
                if(method.native_name=="Error.init"){
                    if(!method.parameters.empty())out_<<"value->m_message=a0;";
                }else if(method.native_name=="file.init"){
                    if(!method.parameters.empty())out_<<"ax_file_init(value->native_state,a0);";
                }else{
                    auto symbol=source_function_symbol(method);
                    out_<<fn_id(symbol,method.origin)<<"(value";
                    for(std::size_t i=0;i<method.parameters.size();++i)out_<<",a"<<i;
                    out_<<");";
                }
                out_<<"return value;}\n";
            }
    }
    std::string variable(std::string_view name)const{
        auto found=versions_.find(std::string(name));
        return "v_"+cpp_id(name)+"_"+std::to_string(found==versions_.end()?0:found->second);
    }
    std::string member_owner(const MemberExpr&member)const{
        auto owner=member.value->inferred.name;
        for(;;){auto found=spaces_.find(owner);if(found==spaces_.end())break;
            auto*space=found->second;
            if(std::any_of(space->members.begin(),space->members.end(),
                [&](const SpaceMember&candidate){return candidate.name==member.name;}))return owner;
            if(space->base_name.empty())break;owner=space->base_name;
        }
        return member.value->inferred.name;
    }
    std::string native_call(const FunctionAst&f,const std::string&receiver,const std::vector<std::string>&arguments){
        const auto&n=f.native_name;auto arg=[&](std::size_t i)->std::string{return i<arguments.size()?arguments[i]:"";};
        if(n=="string.size")return "static_cast<long long>(("+receiver+").size())";
        if(n=="string.index")return "std::string(1,("+receiver+").at(ax_index("+arg(0)+",("+receiver+").size())))";
        if(n=="string.paste")return "("+arg(0)+" + "+arg(1)+")";
        if(n=="string.equal")return "("+arg(0)+" == "+arg(1)+")";
        if(n=="string.not_equal")return "("+arg(0)+" != "+arg(1)+")";
        if(n=="string.int_str")return "ax_to_string("+arg(0)+")";
        if(n=="string.upper")return "ax_string_case("+receiver+",true)";
        if(n=="string.lower")return "ax_string_case("+receiver+",false)";
        if(n=="string.cut")return "ax_string_cut("+receiver+","+arg(0)+")";
        if(n=="os.argv")return "ax_process_arguments";
        if(n=="os.platform")return "ax_platform()";
        if(n=="file.init")return "ax_file_init(("+receiver+")->native_state,"+arg(0)+")";
        if(n=="file.read")return "ax_file_read(("+receiver+")->native_state)";
        if(n=="file.write")return "ax_file_write(("+receiver+")->native_state,"+arg(0)+",true)";
        if(n=="file.overwrite")return "ax_file_write(("+receiver+")->native_state,"+arg(0)+",false)";
        if(n=="file.size")return "ax_file_size(("+receiver+")->native_state)";
        if(n=="file.binary")return "ax_file_binary(("+receiver+")->native_state)";
        if(n=="file.bread")return "ax_file_bread(("+receiver+")->native_state)";
        if(n=="file.bwrite")return "ax_file_bwrite(("+receiver+")->native_state,"+arg(0)+",true)";
        if(n=="file.boverwrite")return "ax_file_bwrite(("+receiver+")->native_state,"+arg(0)+",false)";
        if(n=="oiput.printf")return "ax_print("+arg(0)+")";
        if(n=="oiput.input")return "ax_input("+arg(0)+")";
        if(n=="cpp.abs")return "std::llabs("+arg(0)+")";
        if(n=="cpp.sqrt")return "std::sqrt(static_cast<long double>("+arg(0)+"))";
        if(n=="cpp.pow")return "std::pow(static_cast<long double>("+arg(0)+"),static_cast<long double>("+arg(1)+"))";
        if(n=="cpp.min")return "std::min("+arg(0)+","+arg(1)+")";
        if(n=="cpp.max")return "std::max("+arg(0)+","+arg(1)+")";
        if(n=="cpp.to_string")return "ax_to_string("+arg(0)+")";
        if(n=="cpp.stoi")return "std::stoll("+arg(0)+")";
        if(n=="cpp.stod")return "std::stold("+arg(0)+")";
        if(n=="cpp.sin")return "std::sin(static_cast<long double>("+arg(0)+"))";
        if(n=="cpp.cos")return "std::cos(static_cast<long double>("+arg(0)+"))";
        if(n.starts_with("object.convert.")){
            auto target=n.substr(n.rfind('.')+1);
            if(target=="str"||target=="string")return "ax_to_string("+arg(0)+")";
            if(target=="float")return "static_cast<long double>("+arg(0)+")";
            if(target=="int")return "static_cast<long long>("+arg(0)+")";
            if(target=="byte")return "static_cast<std::uint8_t>("+arg(0)+")";
            if(target=="bool")return "static_cast<bool>("+arg(0)+")";
        }
        throw SourceError("AOT native function is not implemented: "+n);
    }
    std::string call(const std::string&symbol,const std::string&origin,const std::string&receiver,const std::vector<ExprPtr>&arguments){
        auto found=functions_.find(origin.empty()?symbol:function_key(symbol,origin));if(found==functions_.end())throw SourceError("unresolved AOT call: "+symbol);
        auto&function=*found->second;
        std::vector<std::string>values;for(std::size_t i=0;i<arguments.size();++i){auto value=expr(*arguments[i]);if(i<function.parameters.size()&&function.parameters[i].type.is_container()&&!arguments[i]->inferred.is_container())value="ax_make_container("+value+","+cpp_quote(arguments[i]->inferred.display())+")";values.push_back(std::move(value));}
        if(!function.native_name.empty())return native_call(function,receiver,values);
        if(!function.external_library.empty())throw SourceError("AOT requires source for imported function: "+function.name);
        std::ostringstream result;result<<fn_id(symbol,function.origin)<<'(';bool comma=false;
        if(!receiver.empty()){result<<receiver;comma=true;}
        for(auto&value:values){if(comma)result<<',';result<<value;comma=true;}
        result<<')';return result.str();
    }
    std::string factory(std::string_view space,std::string_view symbol,const std::vector<ExprPtr>&arguments){
        if(space=="string"){
            if(arguments.size()!=1)throw SourceError("string construction requires one argument");
            return expr(*arguments.front());
        }
        auto found=functions_.find(std::string(symbol));if(found==functions_.end())throw SourceError("unresolved AOT init: "+std::string(symbol));
        std::ostringstream result;result<<"ax_make_"<<cpp_id(symbol)<<'(';
        for(std::size_t i=0;i<arguments.size();++i){if(i)result<<',';auto value=expr(*arguments[i]);if(i<found->second->parameters.size()&&found->second->parameters[i].type.is_container()&&!arguments[i]->inferred.is_container())value="ax_make_container("+value+","+cpp_quote(arguments[i]->inferred.display())+")";result<<value;}
        result<<')';return result.str();
    }
    std::string expr(Expr&expression){
        if(auto*x=dynamic_cast<LiteralExpr*>(&expression)){
            if(auto*v=std::get_if<std::int64_t>(&x->value))return std::to_string(*v)+"LL";
            if(auto*v=std::get_if<double>(&x->value)){std::ostringstream result;result<<std::setprecision(17)<<*v<<"L";return result.str();}
            if(auto*v=std::get_if<bool>(&x->value))return *v?"true":"false";
            return cpp_quote(std::get<std::string>(x->value));
        }
        if(auto*x=dynamic_cast<NameExpr*>(&expression))return x->global?global_id(x->resolved_origin,x->name):variable(x->name);
        if(auto*x=dynamic_cast<NullExpr*>(&expression)){if(x->builtin_default){const auto&type=*x->explicit_type;if(type.is_custom()&&type.name!="string")return "std::make_shared<"+type_id(type.name)+">()";return emitted_type(type)+"{}";}return fn_id(x->resolved_symbol,x->resolved_origin)+"()";}
        if(dynamic_cast<ListExpr*>(&expression))return emitted_type(expression.inferred)+"{}";
        if(auto*x=dynamic_cast<HandleExpr*>(&expression))return "std::make_shared<"+emitted_type(x->element)+">("+expr(*x->value)+")";
        if(auto*x=dynamic_cast<DerefExpr*>(&expression))return "(*("+expr(*x->value)+"))";
        if(auto*x=dynamic_cast<BinaryExpr*>(&expression)){
            if(x->overloaded){auto&receiver=x->receiver_right?*x->right:*x->left;auto&argument=x->receiver_right?*x->left:*x->right;auto found=functions_.find(x->resolved_symbol);if(found!=functions_.end()&&!found->second->native_name.empty())return native_call(*found->second,"",{expr(receiver),expr(argument)});return fn_id(x->resolved_symbol)+"("+expr(receiver)+","+expr(argument)+")";}
            auto op=x->op;op=op=="and"?"&&":op=="or"?"||":op=="=<"?"<=":op=="=>"?">=":op;
            return "("+expr(*x->left)+" "+op+" "+expr(*x->right)+")";
        }
        if(auto*x=dynamic_cast<ArrayLiteralExpr*>(&expression)){
            std::ostringstream result;result<<emitted_type(expression.inferred)<<'{';
            for(std::size_t i=0;i<x->values.size();++i){if(i)result<<',';result<<expr(*x->values[i]);}
            result<<'}';return result.str();
        }
        if(auto*x=dynamic_cast<IndexExpr*>(&expression)){
            if(x->overloaded)return fn_id(x->resolved_symbol)+"("+expr(*x->value)+","+expr(*x->index)+")";
            auto value=expr(*x->value),indexed="("+value+").at(ax_index("+expr(*x->index)+",("+value+").size()))";return x->value->inferred==Type::custom("string")?"std::string(1,"+indexed+")":indexed;
        }
        if(auto*x=dynamic_cast<SizeExpr*>(&expression))return "static_cast<long long>(("+expr(*x->value)+").size())";
        if(auto*x=dynamic_cast<MemberExpr*>(&expression)){
            if(x->container_type)return "("+expr(*x->value)+").type";
            if(x->static_member)return static_id(member_owner(*x),x->name);
            return "("+expr(*x->value)+")->m_"+cpp_id(x->name);
        }
        if(auto*x=dynamic_cast<CallExpr*>(&expression)){
            if(x->constructs_space)return factory(x->name,x->resolved_symbol,x->arguments);
            return call(x->resolved_symbol,x->resolved_origin,"",x->arguments);
        }
        if(auto*x=dynamic_cast<InitListExpr*>(&expression))return factory(x->space_name,x->resolved_symbol,x->arguments);
        if(auto*x=dynamic_cast<MethodCallExpr*>(&expression)){
            if(x->resolved_symbol=="$array.size")return "static_cast<long long>(("+expr(*x->receiver)+").size())";
            if(x->resolved_symbol=="$list.new")return "ax_list_new("+expr(*x->receiver)+","+expr(*x->arguments.front())+")";
            if(x->resolved_symbol=="$list.delete")return "ax_list_delete("+expr(*x->receiver)+","+expr(*x->arguments.front())+")";
            if(x->resolved_symbol=="$handle.agree")return "((void)0)";
            if(x->resolved_symbol=="$handle.free")return "("+expr(*x->receiver)+").reset()";
            if(x->resolved_symbol=="$handle.point")return expr(*x->receiver)+" = std::make_shared<"+emitted_type(x->receiver->inferred.element_type())+">("+expr(*x->arguments.front())+")";
            return call(x->resolved_symbol,"",x->static_call?"":expr(*x->receiver),x->arguments);
        }
        throw SourceError("unsupported expression in AOT backend");
    }
    void block(const std::vector<StmtPtr>&body){
        auto saved=versions_;++indent_;for(auto&statement:body)emit_statement(*statement);--indent_;versions_=std::move(saved);
    }
    void emit_statement(Statement&statement){
        if(auto*x=dynamic_cast<VariableStmt*>(&statement)){
            out_<<pad();if(x->constant)out_<<"const ";
            out_<<emitted_type(x->type)<<' '<<variable(x->name);
            if(x->initializer){auto value=expr(*x->initializer);if(x->type.is_container()&&!x->initializer->inferred.is_container())value="ax_make_container("+value+","+cpp_quote(x->initializer->inferred.display())+")";out_<<" = "<<value;}else out_<<"{}";
            out_<<";\n";return;
        }
        if(auto*x=dynamic_cast<FreeStmt*>(&statement)){++versions_[x->name];return;}
        if(auto*x=dynamic_cast<AssignStmt*>(&statement)){auto value=expr(*x->value);if(x->target->inferred.is_container()&&!x->value->inferred.is_container())value="ax_make_container("+value+","+cpp_quote(x->value->inferred.display())+")";out_<<pad()<<expr(*x->target)<<" = "<<value<<";\n";return;}
        if(auto*x=dynamic_cast<ReturnStmt*>(&statement)){out_<<pad()<<"return";if(x->value){auto value=expr(*x->value);if(current_result_.is_container()&&!x->value->inferred.is_container())value="ax_make_container("+value+","+cpp_quote(x->value->inferred.display())+")";out_<<' '<<value;}out_<<";\n";return;}
        if(auto*x=dynamic_cast<ExprStmt*>(&statement)){out_<<pad()<<expr(*x->value)<<";\n";return;}
        if(auto*x=dynamic_cast<IfStmt*>(&statement)){
            out_<<pad()<<"if("<<expr(*x->condition)<<"){\n";block(x->then_body);out_<<pad()<<'}';
            if(!x->else_body.empty()){out_<<"else{\n";block(x->else_body);out_<<pad()<<'}';}
            out_<<"\n";return;
        }
        if(auto*x=dynamic_cast<WhileStmt*>(&statement)){out_<<pad()<<"while("<<expr(*x->condition)<<"){\n";block(x->body);out_<<pad()<<"}\n";return;}
        if(auto*x=dynamic_cast<LoopStmt*>(&statement)){out_<<pad()<<"for(;;){\n";block(x->body);out_<<pad()<<"}\n";return;}
        if(dynamic_cast<BreakStmt*>(&statement)){out_<<pad()<<"break;\n";return;}
        if(dynamic_cast<ContinueStmt*>(&statement)){out_<<pad()<<"continue;\n";return;}
        if(dynamic_cast<ThrowStmt*>(&statement)){out_<<pad()<<"throw std::runtime_error(\"Axiom exception\");\n";return;}
        if(auto*x=dynamic_cast<TryStmt*>(&statement)){out_<<pad()<<"try{\n";block(x->body);out_<<pad()<<"}catch(...){\n";block(x->catch_body);out_<<pad()<<"}\n";return;}
        if(auto*x=dynamic_cast<SwitchStmt*>(&statement)){
            auto temporary="ax_choice_"+std::to_string(temporary_++);
            out_<<pad()<<"auto "<<temporary<<" = "<<expr(*x->value)<<";\n";
            for(std::size_t i=0;i<x->cases.size();++i){
                out_<<pad()<<(i?"else if(":"if(")<<temporary<<" == "<<expr(*x->cases[i].value)<<"){\n";
                block(x->cases[i].body);out_<<pad()<<'}';
            }
            if(!x->default_body.empty()){out_<<"else{\n";block(x->default_body);out_<<pad()<<'}';}
            out_<<"\n";return;
        }
        throw SourceError("unsupported statement in AOT backend");
    }
    void emit_function(FunctionAst&function){
        versions_.clear();current_result_=function.result;for(auto&parameter:function.parameters)versions_[parameter.name]=0;
        out_<<signature(function,false)<<"{\n";++indent_;
        for(auto&statement:function.body)emit_statement(*statement);
        --indent_;out_<<"}\n";
    }
};

std::vector<std::filesystem::path> find_headers(
    const std::vector<std::filesystem::path>&directories,const std::filesystem::path&output){
    std::vector<std::filesystem::path>result;
    const auto output_directory=output.parent_path().empty()?std::filesystem::current_path():output.parent_path();
    for(auto directory:directories){
        if(!std::filesystem::is_directory(directory))throw SourceError("header directory not found: "+directory.string());
        for(auto it=std::filesystem::recursive_directory_iterator(directory);
            it!=std::filesystem::recursive_directory_iterator();++it)if(it->is_regular_file()){
            auto extension=it->path().extension().string();
            if(extension==".h"||extension==".hh"||extension==".hpp"||extension==".hxx"){
                std::error_code error;auto relative=std::filesystem::relative(it->path(),output_directory,error);
                result.push_back(error?it->path():relative);
            }
        }
    }
    std::sort(result.begin(),result.end());return result;
}
std::vector<std::filesystem::path> find_dependency_headers(const std::vector<std::filesystem::path>&directories,const std::vector<std::string>&dependencies,const std::filesystem::path&output){
    std::vector<std::filesystem::path>result;const std::array extensions{".hpp",".h",".hh",".hxx"};
    for(const auto&dependency:dependencies){
        auto name=std::filesystem::path(dependency).stem().string();std::filesystem::path found;
        for(const auto&directory:directories){
            if(!std::filesystem::is_directory(directory))continue;
            for(auto extension:extensions){auto candidate=directory/(name+extension);if(std::filesystem::is_regular_file(candidate)){found=candidate;break;}}
            if(!found.empty())break;
            for(auto it=std::filesystem::recursive_directory_iterator(directory);it!=std::filesystem::recursive_directory_iterator()&&found.empty();++it)if(it->is_regular_file()&&it->path().stem()==name&&std::find(extensions.begin(),extensions.end(),it->path().extension().string())!=extensions.end())found=it->path();
            if(!found.empty())break;
        }
        if(found.empty())throw SourceError("AOT header not found for dependency: "+dependency);
        std::error_code error;auto relative=std::filesystem::relative(found,output.parent_path(),error);result.push_back(error?found:relative);
    }
    return result;
}
}

std::string generate_cpp(ModuleAst&module,const std::vector<std::filesystem::path>&headers){
    return CppEmitter(module).emit(headers);
}
void generate_cpp_file(const std::filesystem::path&source,const std::filesystem::path&output,const AotOptions&options){
    auto module=load_aot_module_file(source,options.library_paths);
    auto directories=options.header_directories;
    auto automatic=output.parent_path()/"header";
    if(std::filesystem::is_directory(automatic))directories.push_back(automatic);
    auto text=generate_cpp(module,find_headers(directories,output));
    if(!output.parent_path().empty())std::filesystem::create_directories(output.parent_path());
    std::ofstream file(output,std::ios::binary|std::ios::trunc);
    if(!file)throw SourceError("cannot write C++ output: "+output.string());
    file<<text;if(!file)throw SourceError("cannot finish C++ output: "+output.string());
}

AotArtifacts generate_aot(const bytecode::Program&program,std::string_view header_name,const std::vector<std::filesystem::path>&imported_headers,bool library_mode,const std::vector<std::string>&exported_symbols){
    AotArtifacts result;
    const auto library_namespace="axiom_aot_"+cpp_id(std::filesystem::path(header_name).stem().string());
    std::vector<std::size_t>exports;
    if(library_mode){
        std::unordered_set<std::string>visible(exported_symbols.begin(),exported_symbols.end());
        for(std::size_t index=0;index<program.functions.size();++index){const auto&function=program.functions[index];if(function.code_count&&((visible.empty()&&function.flags==0)||visible.contains(function.symbol)))exports.push_back(index);}
        if(!exported_symbols.empty()&&exports.empty())throw SourceError("AXBIN and symbol file do not contain matching public functions");
    }
    if(library_mode){
        result.header="#pragma once\n#include <cstddef>\n#include <cstdint>\n#include <string>\n\n#if defined(AXIOM_AOT_BUILD_LIBRARY) && defined(_WIN32)\n#define AXIOM_AOT_EXPORT __declspec(dllexport)\n#elif defined(AXIOM_AOT_BUILD_LIBRARY)\n#define AXIOM_AOT_EXPORT __attribute__((visibility(\"default\")))\n#else\n#define AXIOM_AOT_EXPORT\n#endif\n\nnamespace "+library_namespace+" {\nstruct value;\nAXIOM_AOT_EXPORT const char* symbols();\nAXIOM_AOT_EXPORT value* make_int(long long input);\nAXIOM_AOT_EXPORT value* make_float(long double input);\nAXIOM_AOT_EXPORT value* make_bool(bool input);\nAXIOM_AOT_EXPORT value* make_str(const char* input);\nAXIOM_AOT_EXPORT value* invoke(const char* symbol, const value* const* arguments, std::size_t count);\nAXIOM_AOT_EXPORT long long get_int(const value* input);\nAXIOM_AOT_EXPORT long double get_float(const value* input);\nAXIOM_AOT_EXPORT bool get_bool(const value* input);\nAXIOM_AOT_EXPORT const char* get_str(const value* input);\nAXIOM_AOT_EXPORT void release(value* result);\nAXIOM_AOT_EXPORT const char* last_error();\n";
        for(auto index:exports){
            const auto&function=program.functions[index];if(!function.symbol.starts_with("_F")||!std::all_of(function.symbol.begin(),function.symbol.end(),[](unsigned char value){return std::isalnum(value)||value=='_';}))continue;
            std::vector<std::string>codes;try{codes=c_parameter_codes(function);}catch(const SourceError&){continue;}
            auto type=[](std::string_view code){if(code=="i")return std::string("long long");if(code=="f")return std::string("long double");if(code=="b")return std::string("bool");if(code=="y")return std::string("std::uint8_t");return std::string("std::string");};
            auto result_code=bytecode_type_code(function.return_type);result.header+="extern \"C\" AXIOM_AOT_EXPORT "+(result_code=="v"?std::string("void"):type(result_code))+" "+function.symbol+"(";
            for(std::size_t position=0;position<codes.size();++position){if(position)result.header+=", ";result.header+=type(codes[position])+" arg"+std::to_string(position);}result.header+=");\n";
        }
        result.header+="}\n";
    }else result.header="#pragma once\n\nnamespace axiom_aot {\nlong long run();\n}\n";
    std::ostringstream source;
    source<<"// Generated from AXBIN by Axiom-AOT.\n";if(library_mode)source<<"#define AXIOM_AOT_BUILD_LIBRARY 1\n";source<<"#include \""<<header_name<<"\"\n";
    for(const auto&header:imported_headers)if(!header.empty())source<<"#include \""<<header.generic_string()<<"\"\n";
    source<<R"CPP(#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace axiom_aot {
struct Array;
struct Object;
struct Value {
    enum Kind { none, boolean, integer, floating, text, array, object } kind;
    bool b; long long i; long double f; std::string s;
    std::shared_ptr<Array> a; std::shared_ptr<Object> o;
    Value():kind(none),b(false),i(0),f(0){}
    Value(bool value):kind(boolean),b(value),i(0),f(0){}
    Value(long long value):kind(integer),b(false),i(value),f(0){}
    Value(long double value):kind(floating),b(false),i(0),f(value){}
    Value(const std::string& value):kind(text),b(false),i(0),f(0),s(value){}
    Value(const char* value):kind(text),b(false),i(0),f(0),s(value){}
    Value(const std::shared_ptr<Array>& value):kind(array),b(false),i(0),f(0),a(value){}
    Value(const std::shared_ptr<Object>& value):kind(object),b(false),i(0),f(0),o(value){}
};
struct Array { std::vector<Value> values; };
struct Object { std::string type, state; std::vector<Value> members; };
struct Instruction { unsigned short op; unsigned a,b,c; };
struct Function { unsigned parameters,locals,offset,count,flags; };
)CPP";
    source<<"static const char* strings[]={";
    if(program.strings.empty())source<<"\"\"";
    for(std::size_t i=0;i<program.strings.size();++i){if(i)source<<',';source<<cpp_quote(program.strings[i]);}
    source<<"};\nstatic const Function functions[]={";
    for(std::size_t i=0;i<program.functions.size();++i){const auto&f=program.functions[i];if(i)source<<',';source<<'{'<<f.parameter_count<<','<<f.local_count<<','<<f.code_offset<<','<<f.code_count<<','<<f.flags<<'}';}
    source<<"};\nstatic const Instruction code[]={";
    for(std::size_t i=0;i<program.code.size();++i){const auto&x=program.code[i];if(i)source<<',';source<<'{'<<static_cast<unsigned>(x.opcode)<<','<<x.a<<','<<x.b<<','<<x.c<<'}';}
    source<<"};\nstatic Value constant(unsigned index){switch(index){";
    for(std::size_t i=0;i<program.constants.size();++i){source<<"case "<<i<<":return ";
        const auto&c=program.constants[i];
        if(std::holds_alternative<std::monostate>(c))source<<"Value()";
        else if(auto boolean=std::get_if<bool>(&c))source<<"Value("<<(*boolean?"true":"false")<<')';
        else if(auto integer=std::get_if<std::int64_t>(&c))source<<"Value("<<*integer<<"LL)";
        else if(auto floating=std::get_if<double>(&c)){source<<std::setprecision(17)<<"Value(static_cast<long double>("<<*floating<<"))";}
        else source<<"Value("<<cpp_quote(std::get<std::string>(c))<<')';
        source<<";";
    }
    source<<"default:throw std::runtime_error(\"bad constant index\");}}\n";
    source<<R"CPP(
static std::vector<Value> statics;
static std::vector<std::string> process_arguments;
static std::string platform_name(){
#if defined(_WIN32)
    return "windows";
#elif defined(__APPLE__)
    return "macos";
#elif defined(__linux__)
    return "linux";
#else
    return "unknown";
#endif
}
static Value pop(std::vector<Value>& stack){if(stack.empty())throw std::runtime_error("stack underflow");Value value=stack.back();stack.pop_back();return value;}
static long double number(const Value& value){if(value.kind==Value::integer)return static_cast<long double>(value.i);if(value.kind==Value::floating)return value.f;throw std::runtime_error("number required");}
static long long integer_of(const Value& value){if(value.kind!=Value::integer)throw std::runtime_error("int required");return value.i;}
static bool boolean_of(const Value& value){if(value.kind!=Value::boolean)throw std::runtime_error("bool required");return value.b;}
static std::shared_ptr<Array> array_of(const Value& value){if(value.kind!=Value::array||!value.a)throw std::runtime_error("array required");return value.a;}
static std::shared_ptr<Object> object_of(const Value& value){if(value.kind!=Value::object||!value.o)throw std::runtime_error("object required");return value.o;}
static std::string text_of(const Value& value){
    if(value.kind==Value::text)return value.s;
    if(value.kind==Value::object&&value.o&&value.o->type=="string")return value.o->state;
    throw std::runtime_error("string required");
}
static Value make_string(const std::string& value){std::shared_ptr<Object> result(new Object);result->type="string";result->state=value;return Value(result);}
static bool equal_value(const Value& l,const Value& r){
    if(l.kind==Value::boolean&&r.kind==Value::boolean)return l.b==r.b;
    if(l.kind==Value::text&&r.kind==Value::text)return l.s==r.s;
    if((l.kind==Value::integer||l.kind==Value::floating)&&(r.kind==Value::integer||r.kind==Value::floating))return number(l)==number(r);
    if(l.kind==Value::object&&r.kind==Value::object)return l.o==r.o;
    if(l.kind==Value::array&&r.kind==Value::array)return l.a==r.a;
    return l.kind==Value::none&&r.kind==Value::none;
}
static std::string scalar_text(const Value& value){
    if(value.kind==Value::text)return value.s;
    if(value.kind==Value::object)return text_of(value);
    if(value.kind==Value::integer)return std::to_string(value.i);
    if(value.kind==Value::floating)return std::to_string(static_cast<long double>(value.f));
    if(value.kind==Value::boolean)return value.b?"true":"false";
    throw std::runtime_error("value cannot be converted to text");
}
static Value native_call(unsigned id,const std::vector<Value>& args){
    if(id==0){std::shared_ptr<Object> self=object_of(args.at(0));self->state=args.at(1).s;return Value(0LL);}
    if(id==1)return Value(static_cast<long long>(text_of(args.at(0)).size()));
    if(id==2){std::string value=text_of(args.at(0));long long index=integer_of(args.at(1));if(index<0||static_cast<std::size_t>(index)>=value.size())throw std::runtime_error("string index out of bounds");return Value(std::string(1,value[static_cast<std::size_t>(index)]));}
    if(id==3)return make_string(text_of(args.at(0))+text_of(args.at(1)));
    if(id==4)return make_string(std::to_string(integer_of(args.at(0))));
    if(id==5){std::shared_ptr<Object> self=object_of(args.at(0));self->state=args.at(1).s;std::ofstream stream(self->state.c_str(),std::ios::app);if(!stream)throw std::runtime_error("cannot initialize file");return Value(0LL);}
    if(id==6){std::ifstream stream(object_of(args.at(0))->state.c_str(),std::ios::binary);return make_string(std::string(std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>()));}
    if(id==7||id==8){std::string value=text_of(args.at(1));std::ofstream stream(object_of(args.at(0))->state.c_str(),std::ios::binary|(id==7?std::ios::app:std::ios::trunc));stream.write(value.data(),static_cast<std::streamsize>(value.size()));return Value(static_cast<long long>(value.size()));}
    if(id==9){std::ifstream stream(object_of(args.at(0))->state.c_str(),std::ios::binary|std::ios::ate);return Value(static_cast<long long>(stream.tellg()));}
    if(id==10){std::ifstream stream(object_of(args.at(0))->state.c_str(),std::ios::binary);for(char c;stream.get(c);)if(c=='\0')return Value(true);return Value(false);}
    if(id==11){std::shared_ptr<Array> result(new Array);std::ifstream stream(object_of(args.at(0))->state.c_str(),std::ios::binary);for(char c;stream.get(c);)result->values.push_back(Value(static_cast<long long>(static_cast<unsigned char>(c))));return Value(result);}
    if(id==12||id==13){std::shared_ptr<Array> values=array_of(args.at(1));std::ofstream stream(object_of(args.at(0))->state.c_str(),std::ios::binary|(id==12?std::ios::app:std::ios::trunc));for(std::size_t i=0;i<values->values.size();++i)stream.put(static_cast<char>(integer_of(values->values[i])));return Value(static_cast<long long>(values->values.size()));}
    if(id==14){std::string value=text_of(args.at(0));std::cout<<value;return Value(static_cast<long long>(value.size()));}
    if(id==15){std::cout<<text_of(args.at(0));std::string value;std::getline(std::cin,value);return make_string(value);}
    if(id==16)return Value(std::llabs(integer_of(args.at(0))));
    if(id==17)return Value(std::sqrt(number(args.at(0))));
    if(id==18)return Value(std::pow(number(args.at(0)),number(args.at(1))));
    if(id==19)return Value(std::min(integer_of(args.at(0)),integer_of(args.at(1))));
    if(id==20)return Value(std::max(integer_of(args.at(0)),integer_of(args.at(1))));
    if(id==21)return Value(std::to_string(integer_of(args.at(0))));
    if(id==22)return Value(std::stoll(args.at(0).s));
    if(id==23)return Value(std::stold(args.at(0).s));
    if(id>=24&&id<54){
        static const char* types[]={"int","float","str","bool","byte","string"};
        unsigned item=id-24,source=item/5,target_index=item%5;if(target_index>=source)++target_index;
        std::string target=types[target_index],value=scalar_text(args.at(0));
        if(target=="string")return make_string(value);if(target=="str")return Value(value);
        if(target=="int"||target=="byte")return Value(std::stoll(value));
        if(target=="float")return Value(std::stold(value));if(target=="bool")return Value(value=="true");
    }
    if(id==54)return Value(std::sin(number(args.at(0))));
    if(id==55)return Value(std::cos(number(args.at(0))));
    if(id==56){std::shared_ptr<Object> self=object_of(args.at(0));self->members.at(0)=args.at(1);return Value();}
    if(id==57||id==58){std::string value=text_of(args.at(0));for(char& item:value){unsigned char byte=static_cast<unsigned char>(item);item=static_cast<char>(id==57?std::toupper(byte):std::tolower(byte));}return make_string(value);}
    if(id==59){std::string value=text_of(args.at(0)),word=text_of(args.at(1));if(word.empty())throw std::runtime_error("string.cut word cannot be empty");std::shared_ptr<Array> result(new Array);std::size_t begin=0;for(;;){std::size_t end=value.find(word,begin);result->values.push_back(make_string(value.substr(begin,end==std::string::npos?end:end-begin)));if(end==std::string::npos)break;begin=end+word.size();}return Value(result);}
    if(id==60){std::shared_ptr<Array> result(new Array);for(const auto& argument:process_arguments)result->values.emplace_back(argument);return Value(result);}
    if(id==61)return Value(platform_name());
    throw std::runtime_error("unsupported native function");
}
)CPP";
    source<<"static Value external_call(unsigned function_index,const std::vector<Value>& args){switch(function_index){";
    constexpr std::uint32_t external_flag=0x40000000u,c_external_flag=0x20000000u,dependency_mask=0x1fffffffu;
    for(std::size_t index=0;index<program.functions.size();++index){
        const auto&function=program.functions[index];
        if((function.flags&(external_flag|c_external_flag))==0)continue;
        auto dependency=function.flags&dependency_mask;
        if(dependency>=program.dependencies.size())throw SourceError("external function has invalid dependency: "+function.symbol);
        source<<"case "<<index<<":{";
        if((function.flags&c_external_flag)!=0){
            auto codes=c_parameter_codes(function);
            auto argument=[&](std::size_t position){
                const auto&code=codes[position];auto item="args.at("+std::to_string(position)+")";
                if(code=="i")return "static_cast<Axiom::Int>(integer_of("+item+"))";
                if(code=="y")return "static_cast<Axiom::Byte>(integer_of("+item+"))";
                if(code=="f")return "static_cast<Axiom::Float>(number("+item+"))";
                if(code=="b")return "static_cast<Axiom::Bool>(boolean_of("+item+"))";
                return "text_of("+item+").c_str()";
            };
            auto marker=function.symbol.rfind("_F"+function.name);if(marker==std::string::npos)throw SourceError("invalid C extension symbol: "+function.symbol);auto call="::"+function.symbol.substr(marker)+"(";for(std::size_t position=0;position<codes.size();++position){if(position)call+=",";call+=argument(position);}call+=")";
            switch(static_cast<TypeKind>(function.return_type)){
            case TypeKind::void_type:source<<call<<";return Value();";break;
            case TypeKind::integer:case TypeKind::byte:source<<"return Value(static_cast<long long>("<<call<<"));";break;
            case TypeKind::floating:source<<"return Value(static_cast<long double>("<<call<<"));";break;
            case TypeKind::boolean:source<<"return Value(static_cast<bool>("<<call<<"));";break;
            case TypeKind::string:source<<"{auto result="<<call<<";return Value(std::string(result?result:\"\"));}";break;
            case TypeKind::custom:source<<"{auto result="<<call<<";return make_string(result?result:\"\");}";break;
            case TypeKind::array:case TypeKind::list:case TypeKind::handle:case TypeKind::generic:case TypeKind::container:throw SourceError("C extension aggregate types are not supported by AOT: "+function.symbol);
            }
        }else{
            auto dependency_namespace="axiom_aot_"+cpp_id(std::filesystem::path(program.dependencies[dependency]).stem().string());
            std::vector<std::string>codes;bool direct_symbol=function.symbol.starts_with("_F")&&std::all_of(function.symbol.begin(),function.symbol.end(),[](unsigned char value){return std::isalnum(value)||value=='_';});
            if(direct_symbol)try{codes=c_parameter_codes(function);}catch(const SourceError&){direct_symbol=false;}
            if(direct_symbol){
                auto argument=[&](std::size_t position){const auto&code=codes[position];auto item="args.at("+std::to_string(position)+")";if(code=="i")return "integer_of("+item+")";if(code=="y")return "static_cast<std::uint8_t>(integer_of("+item+"))";if(code=="f")return "number("+item+")";if(code=="b")return "boolean_of("+item+")";return "text_of("+item+")";};
                auto call=dependency_namespace+"::"+function.symbol+"(";for(std::size_t position=0;position<codes.size();++position){if(position)call+=",";call+=argument(position);}call+=")";
                switch(static_cast<TypeKind>(function.return_type)){
                case TypeKind::void_type:source<<call<<";return Value();";break;
                case TypeKind::integer:case TypeKind::byte:source<<"return Value(static_cast<long long>("<<call<<"));";break;
                case TypeKind::floating:source<<"return Value(static_cast<long double>("<<call<<"));";break;
                case TypeKind::boolean:source<<"return Value(static_cast<bool>("<<call<<"));";break;
                case TypeKind::string:source<<"return Value("<<call<<");";break;
                case TypeKind::custom:source<<"return make_string("<<call<<");";break;
                case TypeKind::array:case TypeKind::list:case TypeKind::handle:case TypeKind::generic:case TypeKind::container:throw SourceError("AOT library aggregate types are not supported across generated modules: "+function.symbol);
                }
            }else source<<"std::vector<"<<dependency_namespace<<"::value*> owned;std::vector<const "<<dependency_namespace<<"::value*> values;"<<dependency_namespace<<"::value* result=0;"
                  <<"try{for(const auto& argument:args){"<<dependency_namespace<<"::value* converted=0;switch(argument.kind){"
                  <<"case Value::integer:converted="<<dependency_namespace<<"::make_int(argument.i);break;"
                  <<"case Value::floating:converted="<<dependency_namespace<<"::make_float(argument.f);break;"
                  <<"case Value::boolean:converted="<<dependency_namespace<<"::make_bool(argument.b);break;"
                  <<"case Value::text:converted="<<dependency_namespace<<"::make_str(argument.s.c_str());break;"
                  <<"case Value::object:if(argument.o&&argument.o->type==\"string\")converted="<<dependency_namespace<<"::make_str(argument.o->state.c_str());break;"
                  <<"default:break;}if(!converted)throw std::runtime_error(\"AOT library arguments currently support scalar and string values\");owned.push_back(converted);values.push_back(converted);}"
                  <<"result="<<dependency_namespace<<"::invoke("<<cpp_quote(function.symbol)<<",values.empty()?0:values.data(),values.size());"
                  <<"if(!result)throw std::runtime_error("<<dependency_namespace<<"::last_error());Value converted;";
            if(!direct_symbol)switch(static_cast<TypeKind>(function.return_type)){
            case TypeKind::void_type:source<<"converted=Value();";break;
            case TypeKind::integer:case TypeKind::byte:source<<"converted=Value("<<dependency_namespace<<"::get_int(result));";break;
            case TypeKind::floating:source<<"converted=Value("<<dependency_namespace<<"::get_float(result));";break;
            case TypeKind::boolean:source<<"converted=Value("<<dependency_namespace<<"::get_bool(result));";break;
            case TypeKind::string:source<<"converted=Value(std::string("<<dependency_namespace<<"::get_str(result)));";break;
            case TypeKind::custom:source<<"converted=make_string("<<dependency_namespace<<"::get_str(result));";break;
            case TypeKind::array:case TypeKind::list:case TypeKind::handle:case TypeKind::generic:case TypeKind::container:throw SourceError("AOT library aggregate types are not supported across generated modules: "+function.symbol);
            }
            if(!direct_symbol)source<<dependency_namespace<<"::release(result);result=0;for(auto item:owned)"<<dependency_namespace<<"::release(item);return converted;}catch(...){if(result)"<<dependency_namespace<<"::release(result);for(auto item:owned)"<<dependency_namespace<<"::release(item);throw;}";
        }
        source<<"}";
    }
    source<<"default:throw std::runtime_error(\"unknown external AOT function\");}}\n";
    source<<R"CPP(
static Value execute(unsigned function_index,const std::vector<Value>& arguments){
    const unsigned native_flag=0x80000000u,external_flag=0x40000000u,c_external_flag=0x20000000u;
    const Function& function=functions[function_index];
    if(arguments.size()!=function.parameters)throw std::runtime_error("argument count mismatch");
    if(function.flags&native_flag)return native_call(function.flags&~native_flag,arguments);
    if(function.flags&(external_flag|c_external_flag))return external_call(function_index,arguments);
    std::vector<Value> locals(function.locals),stack;std::copy(arguments.begin(),arguments.end(),locals.begin());
    std::vector<unsigned> handlers;unsigned pc=function.offset,end=function.offset+function.count;
    while(pc<end){Instruction instruction=code[pc++];try{switch(instruction.op){
    case 0:break;
    case 1:stack.push_back(constant(instruction.a));break;
    case 2:if(locals.at(instruction.a).kind==Value::none)throw std::runtime_error("uninitialized local");stack.push_back(locals.at(instruction.a));break;
    case 3:locals.at(instruction.a)=pop(stack);break;
    case 4:pop(stack);break;
    case 5:{Value r=pop(stack),l=pop(stack);if(l.kind==Value::text){stack.push_back(Value(l.s+r.s));break;}if(l.kind==Value::integer&&r.kind==Value::integer)stack.push_back(Value(l.i+r.i));else stack.push_back(Value(number(l)+number(r)));break;}
    case 6:{Value r=pop(stack),l=pop(stack);if(l.kind==Value::integer&&r.kind==Value::integer)stack.push_back(Value(l.i*r.i));else stack.push_back(Value(number(l)*number(r)));break;}
    case 7:{Value r=pop(stack),l=pop(stack);if(number(r)==0)throw std::runtime_error("division by zero");stack.push_back(Value(number(l)/number(r)));break;}
    case 8:{long long r=integer_of(pop(stack)),l=integer_of(pop(stack));if(!r)throw std::runtime_error("modulo by zero");stack.push_back(Value(l%r));break;}
    case 9:{Value value=pop(stack);if(value.kind==Value::integer)stack.push_back(Value(-value.i));else stack.push_back(Value(-number(value)));break;}
    case 10:{Value r=pop(stack),l=pop(stack);stack.push_back(Value(equal_value(l,r)));break;}
    case 11:{Value r=pop(stack),l=pop(stack);stack.push_back(Value(!equal_value(l,r)));break;}
    case 12:case 13:case 14:case 15:{Value r=pop(stack),l=pop(stack);long double a=number(l),b=number(r);bool v=instruction.op==12?a<b:instruction.op==13?a<=b:instruction.op==14?a>b:a>=b;stack.push_back(Value(v));break;}
    case 16:pc=instruction.a;break;
    case 17:pc=boolean_of(pop(stack))?instruction.a:instruction.b;break;
    case 18:{std::vector<Value> values(instruction.b);for(unsigned i=instruction.b;i>0;--i)values[i-1]=pop(stack);stack.push_back(execute(instruction.a,values));break;}
    case 19:return instruction.a?pop(stack):Value();
    case 20:{std::shared_ptr<Array> value(new Array);value->values.resize(instruction.a);for(unsigned i=instruction.a;i>0;--i)value->values[i-1]=pop(stack);stack.push_back(Value(value));break;}
    case 21:{long long index=integer_of(pop(stack));Value value=pop(stack);if(index<0)throw std::runtime_error("array index must be a non-negative int");if(value.kind==Value::object&&value.o&&value.o->type=="string"){if(static_cast<std::size_t>(index)>=value.o->state.size())throw std::runtime_error("string index out of bounds");stack.push_back(make_string(std::string(1,value.o->state[static_cast<std::size_t>(index)])));break;}std::shared_ptr<Array> array=array_of(value);if(static_cast<std::size_t>(index)>=array->values.size())throw std::runtime_error("array index out of bounds");stack.push_back(array->values[static_cast<std::size_t>(index)]);break;}
    case 22:{Value value=pop(stack);long long index=integer_of(pop(stack));std::shared_ptr<Array> array=array_of(pop(stack));if(index<0||static_cast<std::size_t>(index)>=array->values.size())throw std::runtime_error("array index out of bounds");array->values[static_cast<std::size_t>(index)]=value;stack.push_back(value);break;}
    case 23:{std::shared_ptr<Array> value=array_of(pop(stack));stack.push_back(Value(static_cast<long long>(value->values.size())));break;}
    case 24:{std::shared_ptr<Object> value(new Object);value->type=strings[instruction.a];value->members.resize(instruction.b);stack.push_back(Value(value));break;}
    case 25:{std::shared_ptr<Object> value=object_of(pop(stack));stack.push_back(value->members.at(instruction.a));break;}
    case 26:{Value member=pop(stack);std::shared_ptr<Object> value=object_of(pop(stack));value->members.at(instruction.a)=member;stack.push_back(member);break;}
    case 27:if(instruction.a>=statics.size()||statics[instruction.a].kind==Value::none)throw std::runtime_error("static is uninitialized");stack.push_back(statics[instruction.a]);break;
    case 28:{Value value=pop(stack);if(instruction.a>=statics.size())statics.resize(instruction.a+1);statics[instruction.a]=value;stack.push_back(value);break;}
    case 29:handlers.push_back(instruction.a);break;
    case 30:if(handlers.empty())throw std::runtime_error("invalid try");handlers.pop_back();break;
    case 31:{std::shared_ptr<Object> value=object_of(pop(stack));throw std::runtime_error(value->members.empty()?"Axiom exception":scalar_text(value->members[0]));}
    case 32:locals.at(instruction.a)=Value();break;
    case 33:{Value value=pop(stack);std::shared_ptr<Array> array=array_of(pop(stack));array->values.push_back(value);stack.push_back(Value(static_cast<long long>(array->values.size())));break;}
    case 34:{long long index=integer_of(pop(stack));std::shared_ptr<Array> array=array_of(pop(stack));if(index<0||static_cast<std::size_t>(index)>=array->values.size())throw std::runtime_error("List.delete index out of bounds");array->values.erase(array->values.begin()+index);stack.push_back(Value(static_cast<long long>(array->values.size())));break;}
    case 35:{const Value& l=locals.at(instruction.a);const Value& r=locals.at(instruction.b);if(l.kind==Value::text)locals.at(instruction.c)=Value(l.s+r.s);else if(l.kind==Value::integer&&r.kind==Value::integer)locals.at(instruction.c)=Value(l.i+r.i);else locals.at(instruction.c)=Value(number(l)+number(r));break;}
    case 36:{const Value& l=locals.at(instruction.a);const Value& r=locals.at(instruction.b);if(l.kind==Value::integer&&r.kind==Value::integer)locals.at(instruction.c)=Value(l.i-r.i);else locals.at(instruction.c)=Value(number(l)-number(r));break;}
    case 37:{const Value& l=locals.at(instruction.a);const Value& r=locals.at(instruction.b);if(l.kind==Value::integer&&r.kind==Value::integer)locals.at(instruction.c)=Value(l.i*r.i);else locals.at(instruction.c)=Value(number(l)*number(r));break;}
    case 38:{const Value& l=locals.at(instruction.a);const Value& r=locals.at(instruction.b);if(number(r)==0)throw std::runtime_error("division by zero");locals.at(instruction.c)=Value(number(l)/number(r));break;}
    case 39:{long long l=integer_of(locals.at(instruction.a)),r=integer_of(locals.at(instruction.b));if(!r)throw std::runtime_error("modulo by zero");locals.at(instruction.c)=Value(l%r);break;}
    case 40:{const Value& value=locals.at(instruction.a);locals.at(instruction.c)=value.kind==Value::integer?Value(-value.i):Value(-number(value));break;}
    case 41:locals.at(instruction.c)=Value(equal_value(locals.at(instruction.a),locals.at(instruction.b)));break;
    case 42:locals.at(instruction.c)=Value(!equal_value(locals.at(instruction.a),locals.at(instruction.b)));break;
    case 43:case 44:case 45:case 46:{long double a=number(locals.at(instruction.a)),b=number(locals.at(instruction.b));bool value=instruction.op==43?a<b:instruction.op==44?a<=b:instruction.op==45?a>b:a>=b;locals.at(instruction.c)=Value(value);break;}
    case 47:locals.at(instruction.c)=Value(boolean_of(locals.at(instruction.a))&&boolean_of(locals.at(instruction.b)));break;
    case 48:locals.at(instruction.c)=Value(boolean_of(locals.at(instruction.a))||boolean_of(locals.at(instruction.b)));break;
    case 49:{std::vector<Value> values(instruction.b);for(unsigned i=instruction.b;i>0;--i)values[i-1]=pop(stack);locals.at(instruction.c)=execute(instruction.a,values);break;}
    case 50:pc=boolean_of(locals.at(instruction.a))?instruction.b:instruction.c;break;
    case 51:{std::shared_ptr<Object> value(new Object);value->type="container";value->state=strings[instruction.a];value->members.push_back(pop(stack));stack.push_back(Value(value));break;}
    case 52:{std::shared_ptr<Object> value=object_of(pop(stack));if(value->type!="container")throw std::runtime_error("container required");stack.push_back(Value(value->state));break;}
    default:throw std::runtime_error("unknown AXBIN opcode");
    }}catch(const std::exception&){if(handlers.empty())throw;pc=handlers.back();handlers.pop_back();stack.clear();}}
    throw std::runtime_error("function ended without return");
}
)CPP";
    if(library_mode){
        source<<"}\n\nnamespace "<<library_namespace<<" {\nstruct value { axiom_aot::Value storage; explicit value(const axiom_aot::Value& input):storage(input){} };\nstatic std::string error_text;\n";
        source<<"const char* symbols(){return "<<cpp_quote([&]{std::string text;for(auto index:exports){if(!text.empty())text+='\n';text+=program.functions[index].symbol;}return text;}())<<";}\nvalue* make_int(long long input){return new value(axiom_aot::Value(input));}\nvalue* make_float(long double input){return new value(axiom_aot::Value(input));}\nvalue* make_bool(bool input){return new value(axiom_aot::Value(input));}\nvalue* make_str(const char* input){return new value(axiom_aot::Value(input?input:\"\"));}\n";
        source<<"value* invoke(const char* symbol,const value* const* arguments,std::size_t count){try{if(!symbol)throw std::runtime_error(\"symbol is null\");std::vector<axiom_aot::Value> values;values.reserve(count);for(std::size_t i=0;i<count;++i){if(!arguments||!arguments[i])throw std::runtime_error(\"argument is null\");values.push_back(arguments[i]->storage);}";
        for(std::size_t position=0;position<exports.size();++position){auto index=exports[position];source<<(position?"else ":"")<<"if(std::string(symbol)=="<<cpp_quote(program.functions[index].symbol)<<")return new value(axiom_aot::execute("<<index<<",values));";}
        source<<"throw std::runtime_error(\"unknown exported Axiom symbol\");}catch(const std::exception& error){error_text=error.what();return 0;}}\nlong long get_int(const value* input){if(!input)return 0;return axiom_aot::integer_of(input->storage);}\nlong double get_float(const value* input){if(!input)return 0;return axiom_aot::number(input->storage);}\nbool get_bool(const value* input){if(!input)return false;return axiom_aot::boolean_of(input->storage);}\nconst char* get_str(const value* input){if(!input)return \"\";return input->storage.kind==axiom_aot::Value::text?input->storage.s.c_str():input->storage.o->state.c_str();}\nvoid release(value* result){delete result;}\nconst char* last_error(){return error_text.c_str();}\n";
        for(auto index:exports){
            const auto&function=program.functions[index];if(!function.symbol.starts_with("_F")||!std::all_of(function.symbol.begin(),function.symbol.end(),[](unsigned char value){return std::isalnum(value)||value=='_';}))continue;
            std::vector<std::string>codes;try{codes=c_parameter_codes(function);}catch(const SourceError&){continue;}
            auto type=[](std::string_view code){if(code=="i")return std::string("long long");if(code=="f")return std::string("long double");if(code=="b")return std::string("bool");if(code=="y")return std::string("std::uint8_t");return std::string("std::string");};
            auto result_code=bytecode_type_code(function.return_type);source<<"extern \"C\" "<<(result_code=="v"?std::string("void"):type(result_code))<<' '<<function.symbol<<'(';
            for(std::size_t position=0;position<codes.size();++position){if(position)source<<',';source<<type(codes[position])<<" arg"<<position;}source<<"){std::vector<axiom_aot::Value> arguments;arguments.reserve("<<codes.size()<<");";
            for(std::size_t position=0;position<codes.size();++position){if(codes[position]=="y")source<<"arguments.emplace_back(static_cast<long long>(arg"<<position<<"));";else if(codes[position]=="string")source<<"arguments.push_back(axiom_aot::make_string(arg"<<position<<"));";else source<<"arguments.emplace_back(arg"<<position<<");";}
            if(result_code=="v")source<<"(void)axiom_aot::execute("<<index<<",arguments);return;";
            else{source<<"auto result=axiom_aot::execute("<<index<<",arguments);return ";if(result_code=="i")source<<"axiom_aot::integer_of(result)";else if(result_code=="y")source<<"static_cast<std::uint8_t>(axiom_aot::integer_of(result))";else if(result_code=="f")source<<"axiom_aot::number(result)";else if(result_code=="b")source<<"axiom_aot::boolean_of(result)";else source<<"axiom_aot::text_of(result)";source<<';';}source<<"}\n";
        }
        source<<"}\n";
    }else{
        source<<"long long run(){Value value=execute("<<program.entry_function<<",std::vector<Value>());if(value.kind==Value::none)return 0;if(value.kind==Value::integer)return value.i;throw std::runtime_error(\"Axiom entry must return int, byte, or void\");}\n"
              <<"}\n\nint main(int argc,char** argv){try{axiom_aot::process_arguments.assign(argv+1,argv+argc);return static_cast<int>(axiom_aot::run());}catch(const std::exception& error){std::cerr<<\"Axiom runtime error: \"<<error.what()<<'\\n';return 1;}}\n";
    }
    result.source=source.str();return result;
}
void generate_aot_files(const std::filesystem::path&input,const std::filesystem::path&cpp_output,const std::filesystem::path&header_output,const std::vector<std::filesystem::path>&header_directories,bool library_mode){
    if(input.extension()!=".axbin")throw SourceError("Axiom-AOT input must use the .axbin extension");
    if(cpp_output.extension()!=".cpp")throw SourceError("Axiom-AOT source output must use the .cpp extension");
    if(header_output.extension()!=".hpp"&&header_output.extension()!=".h")throw SourceError("Axiom-AOT header output must use .hpp or .h");
    auto program=bytecode::read_file(input);
    auto symbol_path=input;symbol_path.replace_extension(".symbol");
    if(!library_mode&&std::filesystem::is_regular_file(symbol_path))throw SourceError("symbol file found beside AXBIN; generate this library with --library or -LIB: "+symbol_path.string());
    auto directories=header_directories;directories.insert(directories.begin(),input.parent_path());auto automatic=cpp_output.parent_path()/"header";
    if(std::filesystem::is_directory(automatic))directories.push_back(automatic);
    auto headers=find_dependency_headers(directories,program.dependencies,cpp_output);
    std::vector<std::string>exported_symbols;
    if(library_mode){
        std::ifstream symbols(symbol_path,std::ios::binary);
        if(!symbols)throw SourceError("AOT library mode requires symbol file: "+symbol_path.string());
        for(std::string line;std::getline(symbols,line);){if(!line.empty()&&line.back()=='\r')line.pop_back();std::size_t first=line.find('|'),second=first==std::string::npos?first:line.find('|',first+1),third=second==std::string::npos?second:line.find('|',second+1);if(second!=std::string::npos&&third!=std::string::npos)exported_symbols.push_back(line.substr(second+1,third-second-1));}
    }
    auto artifacts=generate_aot(program,header_output.filename().generic_string(),headers,library_mode,exported_symbols);
    if(!cpp_output.parent_path().empty())std::filesystem::create_directories(cpp_output.parent_path());
    if(!header_output.parent_path().empty())std::filesystem::create_directories(header_output.parent_path());
    std::ofstream header(header_output,std::ios::binary|std::ios::trunc);if(!header)throw SourceError("cannot write AOT header: "+header_output.string());header<<artifacts.header;
    std::ofstream source(cpp_output,std::ios::binary|std::ios::trunc);if(!source)throw SourceError("cannot write AOT source: "+cpp_output.string());source<<artifacts.source;
    if(!header||!source)throw SourceError("cannot finish AOT output files");
}
} // namespace axiom
