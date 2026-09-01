#include "axiom/language.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <functional>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <optional>
#include <regex>
#include <sstream>
#include <unordered_set>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#include <csignal>
#include <csetjmp>
#endif

namespace axiom {
const Type Type::integer{TypeKind::integer,"int",std::nullopt};
const Type Type::floating{TypeKind::floating,"float",std::nullopt};
const Type Type::boolean{TypeKind::boolean,"bool",std::nullopt};
const Type Type::string{TypeKind::string,"str",std::nullopt};
const Type Type::byte{TypeKind::byte,"byte",std::nullopt};
const Type Type::void_type{TypeKind::void_type,"void",std::nullopt};
Type Type::custom(std::string value){if(value.empty())throw SourceError("custom type name is empty");return {TypeKind::custom,std::move(value),std::nullopt};}
Type Type::array(Type element,std::optional<std::uint32_t> size){if(element.kind==TypeKind::void_type)throw SourceError("void array is invalid");return {TypeKind::array,element.display(),size};}
Type Type::list(Type element){if(element.kind==TypeKind::void_type)throw SourceError("void list is invalid");if(element.is_list())throw SourceError("nested List is not allowed");return {TypeKind::list,element.display(),std::nullopt};}
Type Type::element_type()const{if(!is_array())throw SourceError("type is not an array");std::function<Type(std::string)>parse=[&](std::string value)->Type{if(value.starts_with("List<")&&value.ends_with(">"))return list(parse(value.substr(5,value.size()-6)));if(value.ends_with("]")){auto open=value.rfind('[');if(open==std::string::npos)throw SourceError("invalid array element type");auto size=value.substr(open+1,value.size()-open-2);return array(parse(value.substr(0,open)),size.empty()?std::nullopt:std::optional<std::uint32_t>{static_cast<std::uint32_t>(std::stoul(size))});}if(value=="int")return integer;if(value=="float")return floating;if(value=="bool")return boolean;if(value=="str")return string;if(value=="byte")return byte;return custom(std::move(value));};return parse(name);}
std::string Type::display()const{if(kind==TypeKind::array)return name+"["+(length?std::to_string(*length):std::string{})+"]";if(kind==TypeKind::list)return "List<"+name+">";return name;}
std::string type_code(const Type&type){
    if(type.is_list())return type_code(type.element_type())+"l";if(type.kind==TypeKind::array)return type_code(type.element_type())+"a";
    switch(type.kind){case TypeKind::integer:return "i";case TypeKind::floating:return "f";case TypeKind::boolean:return "b";case TypeKind::string:return "s";case TypeKind::byte:return "y";case TypeKind::custom:return type.name;case TypeKind::void_type:return "v";case TypeKind::array:case TypeKind::list:break;}
    throw SourceError("unsupported symbol type: "+type.display());
}
std::string space_symbol(std::string_view name){if(name.empty())throw SourceError("space symbol requires a name");return "_C"+std::string(name);}
std::string function_symbol(std::string_view name,const std::vector<Type>&parameters,const Type&result,std::string_view owner,bool non_type_owner){
    if(name.empty())throw SourceError("function symbol requires a name");std::string symbol="_F"+std::string(name);for(const auto&type:parameters)symbol+=type_code(type);symbol+=type_code(result);if(owner.empty())return symbol;return std::string(non_type_owner?"_NI":"")+space_symbol(owner)+"@"+symbol;
}
namespace {
constexpr std::int64_t axiom_int_min=-4294967296LL;
constexpr std::int64_t axiom_int_max=4294967296LL;
constexpr std::size_t axiom_str_max=512;
constexpr std::size_t axiom_call_depth_max=32;
std::int64_t checked_axiom_int(long double value){if(!std::isfinite(value)||value<axiom_int_min||value>axiom_int_max)throw SourceError("int value out of range");return static_cast<std::int64_t>(value);}
std::string lower_namespace_name(std::string name){if(name.find("::")==std::string::npos)return name;std::string result="nsp_";for(std::size_t position{};position<name.size();){if(position+1<name.size()&&name[position]==':'&&name[position+1]==':'){result.push_back('_');position+=2;}else result.push_back(name[position++]);}return result;}
constexpr std::uint32_t native_flag=0x80000000u;
constexpr std::uint32_t external_flag=0x40000000u;
constexpr std::uint32_t c_external_flag=0x20000000u;
const std::vector<std::string>&native_names(){static const std::vector<std::string>names=[](){std::vector<std::string>result{"string.init","string.size","string.index","string.paste","string.int_str","file.init","file.read","file.write","file.overwrite","file.size","file.binary","file.bread","file.bwrite","file.boverwrite","oiput.printf","oiput.input","cpp.abs","cpp.sqrt","cpp.pow","cpp.min","cpp.max","cpp.to_string","cpp.stoi","cpp.stod"};const std::array types{"int","float","str","bool","byte","string"};for(auto source:types)for(auto target:types)if(source!=target)result.push_back(std::string("object.convert.")+source+"."+target);result.push_back("cpp.sin");result.push_back("cpp.cos");result.push_back("Error.init");return result;}();return names;}
std::uint32_t native_id(const std::string&name){auto found=std::find(native_names().begin(),native_names().end(),name);if(found==native_names().end())throw SourceError("unknown native function: "+name);return static_cast<std::uint32_t>(std::distance(native_names().begin(),found));}
Type named_type(std::string_view name){if(name=="int")return Type::integer;if(name=="float")return Type::floating;if(name=="str")return Type::string;if(name=="bool")return Type::boolean;if(name=="byte")return Type::byte;if(name=="string")return Type::custom("string");throw SourceError("unknown native type");}
void install_std(ModuleAst&module){if(std::any_of(module.spaces.begin(),module.spaces.end(),[](const SpaceAst&space){return space.name=="string";}))return;auto method=[](std::string owner,std::string name,Type result,std::vector<Type>types,std::string native,Visibility visibility){FunctionAst function;function.owner=std::move(owner);function.name=std::move(name);function.result=std::move(result);function.native_name=std::move(native);function.visibility=visibility;for(std::size_t index=0;index<types.size();++index)function.parameters.push_back({"arg"+std::to_string(index),std::move(types[index])});return function;};
    SpaceAst string_space;string_space.name="string";string_space.methods.push_back(method("string","init",Type::integer,{Type::string},"string.init",Visibility::public_access));string_space.methods.push_back(method("string","size",Type::integer,{},"string.size",Visibility::public_access));string_space.methods.push_back(method("string","index",Type::string,{Type::integer},"string.index",Visibility::public_access));string_space.methods.push_back(method("string","paste",Type::custom("string"),{Type::custom("string"),Type::custom("string")},"string.paste",Visibility::static_access));string_space.methods.push_back(method("string","int_str",Type::custom("string"),{Type::integer},"string.int_str",Visibility::static_access));
    SpaceAst file;file.name="file";file.methods.push_back(method("file","init",Type::integer,{Type::string},"file.init",Visibility::public_access));file.methods.push_back(method("file","read",Type::custom("string"),{},"file.read",Visibility::public_access));file.methods.push_back(method("file","write",Type::integer,{Type::custom("string")},"file.write",Visibility::public_access));file.methods.push_back(method("file","overwrite",Type::integer,{Type::custom("string")},"file.overwrite",Visibility::public_access));file.methods.push_back(method("file","size",Type::integer,{},"file.size",Visibility::public_access));file.methods.push_back(method("file","binary",Type::boolean,{},"file.binary",Visibility::public_access));file.methods.push_back(method("file","bread",Type::array(Type::byte),{},"file.bread",Visibility::public_access));file.methods.push_back(method("file","bwrite",Type::integer,{Type::array(Type::byte)},"file.bwrite",Visibility::public_access));file.methods.push_back(method("file","boverwrite",Type::integer,{Type::array(Type::byte)},"file.boverwrite",Visibility::public_access));
    SpaceAst output;output.name="oiput";output.non_type=true;output.methods.push_back(method("oiput","printf",Type::integer,{Type::custom("string")},"oiput.printf",Visibility::static_access));output.methods.push_back(method("oiput","input",Type::custom("string"),{Type::custom("string")},"oiput.input",Visibility::static_access));
    SpaceAst input_output;input_output.name="ioput";input_output.non_type=true;input_output.methods.push_back(method("ioput","printf",Type::integer,{Type::custom("string")},"oiput.printf",Visibility::static_access));input_output.methods.push_back(method("ioput","input",Type::custom("string"),{Type::custom("string")},"oiput.input",Visibility::static_access));
    SpaceAst object;object.name="object";object.non_type=true;const std::array names{"int","float","str","bool","byte","string"};for(auto source:names)for(auto target:names)if(source!=target)object.methods.push_back(method("object",std::string(source)+"_"+target,named_type(target),{named_type(source)},std::string("object.convert.")+source+"."+target,Visibility::static_access));
    module.spaces.push_back(std::move(string_space));module.spaces.push_back(std::move(file));module.spaces.push_back(std::move(output));module.spaces.push_back(std::move(input_output));module.spaces.push_back(std::move(object));for(auto&space:module.spaces)for(auto&function:space.methods)function.non_type_owner=space.non_type;
}
void install_cpp(ModuleAst&module){
    if(std::any_of(module.spaces.begin(),module.spaces.end(),[](const SpaceAst&space){return space.name=="cpp";}))return;
    auto method=[](std::string name,Type result,std::vector<Type>types,std::string native){FunctionAst function;function.owner="cpp";function.name=std::move(name);function.result=std::move(result);function.native_name=std::move(native);function.visibility=Visibility::static_access;function.non_type_owner=true;for(std::size_t index=0;index<types.size();++index)function.parameters.push_back({"arg"+std::to_string(index),std::move(types[index])});return function;};
    SpaceAst cpp;cpp.name="cpp";cpp.non_type=true;
    SpaceMember pi;pi.name="PI";pi.type=Type::floating;pi.visibility=Visibility::static_access;pi.constant=true;auto pi_value=std::make_unique<LiteralExpr>();pi_value->value=3.1415926535;pi.initializer=std::move(pi_value);cpp.members.push_back(std::move(pi));
    cpp.methods.push_back(method("abs",Type::integer,{Type::integer},"cpp.abs"));cpp.methods.push_back(method("sqrt",Type::floating,{Type::floating},"cpp.sqrt"));cpp.methods.push_back(method("sqrt",Type::floating,{Type::integer},"cpp.sqrt"));for(const auto&left:std::array{Type::integer,Type::floating})for(const auto&right:std::array{Type::integer,Type::floating})cpp.methods.push_back(method("pow",Type::floating,{left,right},"cpp.pow"));cpp.methods.push_back(method("min",Type::integer,{Type::integer,Type::integer},"cpp.min"));cpp.methods.push_back(method("max",Type::integer,{Type::integer,Type::integer},"cpp.max"));cpp.methods.push_back(method("to_string",Type::string,{Type::integer},"cpp.to_string"));cpp.methods.push_back(method("stoi",Type::integer,{Type::string},"cpp.stoi"));cpp.methods.push_back(method("stod",Type::floating,{Type::string},"cpp.stod"));cpp.methods.push_back(method("sin",Type::floating,{Type::floating},"cpp.sin"));cpp.methods.push_back(method("sin",Type::floating,{Type::integer},"cpp.sin"));cpp.methods.push_back(method("cos",Type::floating,{Type::floating},"cpp.cos"));cpp.methods.push_back(method("cos",Type::floating,{Type::integer},"cpp.cos"));SpaceAst list;list.name="List";list.non_type=true;list.list_template=true;module.spaces.push_back(std::move(cpp));module.spaces.push_back(std::move(list));
}

void install_core(ModuleAst&module){
    auto core=Parser(Lexer("class Error{value message:override str;func init:public void(str message){self.message=message;return;}}").scan()).parse();
    core.spaces.front().methods.front().native_name="Error.init";
    core.spaces.front().methods.front().body.clear();
    module.spaces.push_back(std::move(core.spaces.front()));
}
}

Lexer::Lexer(std::string_view source):source_(source){}
std::vector<Token> Lexer::scan(){
    std::vector<Token> out; auto add=[&](TokenKind k,std::string s,std::uint32_t l,std::uint32_t c){out.push_back({k,std::move(s),l,c});};
    const auto ascii_letter=[](char value){return (value>='a'&&value<='z')||(value>='A'&&value<='Z');};
    const auto ascii_digit=[](char value){return value>='0'&&value<='9';};
    const auto identifier_part=[&](char value){return ascii_letter(value)||ascii_digit(value)||value=='_';};
    auto advance=[&](){char c=source_[position_++];if(c=='\n'){++line_;column_=1;}else ++column_;return c;};
    while(position_<source_.size()){
        char c=source_[position_];if(std::isspace(static_cast<unsigned char>(c))){advance();continue;}
        auto line=line_,column=column_;
        if(c=='#'||(c=='/'&&position_+1<source_.size()&&source_[position_+1]=='/')){while(position_<source_.size()&&source_[position_]!='\n')advance();continue;}
        if(ascii_letter(c)||c=='_'){std::string s;while(position_<source_.size()&&identifier_part(source_[position_]))s+=advance();add(TokenKind::identifier,std::move(s),line,column);continue;}
        if(ascii_digit(c)){std::string s;while(position_<source_.size()&&ascii_digit(source_[position_]))s+=advance();bool f=false;if(position_<source_.size()&&source_[position_]=='.'){f=true;s+=advance();while(position_<source_.size()&&ascii_digit(source_[position_]))s+=advance();}if(position_<source_.size()&&(ascii_letter(source_[position_])||source_[position_]=='_')){while(position_<source_.size()&&identifier_part(source_[position_]))s+=advance();throw SourceError("identifier cannot start with a digit: "+s,line,column);}if(!f){try{if(std::stoull(s)>static_cast<unsigned long long>(axiom_int_max))throw SourceError("int literal out of range: "+s,line,column);}catch(const std::out_of_range&){throw SourceError("int literal out of range: "+s,line,column);}}add(f?TokenKind::floating:TokenKind::integer,std::move(s),line,column);continue;}
        if(c=='"'||c=='\''){char quote=advance();std::string s;while(position_<source_.size()&&source_[position_]!=quote){char v=advance();if(v=='\\'&&position_<source_.size()){char e=advance();s+=e=='n'?'\n':e=='t'?'\t':e;}else s+=v;}if(position_>=source_.size())throw SourceError("unterminated string",line,column);advance();if(s.size()>axiom_str_max)throw SourceError("str literal exceeds 512 characters",line,column);add(TokenKind::string,std::move(s),line,column);continue;}
        if(static_cast<unsigned char>(c)>=0x80)throw SourceError("identifier names must use ASCII letters, digits, or '_'",line,column);
        std::string s(1,advance());if(position_<source_.size()){std::string two=s+source_[position_];if(two=="=="||two=="!="||two=="<="||two==">="||two=="=<"||two=="=>"||two=="::"){s+=advance();}}add(TokenKind::symbol,std::move(s),line,column);
    }out.push_back({TokenKind::end,"",line_,column_});return out;
}

Parser::Parser(std::vector<Token> tokens):tokens_(std::move(tokens)){}
bool Parser::accept(std::string_view s){if(tokens_[current_].text==s){++current_;return true;}return false;}
const Token& Parser::expect(std::string_view s){if(!accept(s))error(std::string("expected '")+std::string(s)+"'");return tokens_[current_-1];}
std::string Parser::identifier(){if(tokens_[current_].kind!=TokenKind::identifier)error("expected identifier");return tokens_[current_++].text;}
std::string Parser::qualified_identifier(){auto result=identifier();while(accept("::"))result+="::"+identifier();return lower_namespace_name(std::move(result));}
void Parser::expect_list_close(){if(accept(">"))return;if(tokens_[current_].text==">="){tokens_[current_].text="=";++tokens_[current_].column;return;}error("expected '>'");}
[[noreturn]] void Parser::error(std::string_view msg)const{const auto&t=tokens_[current_];throw SourceError(std::string(msg),t.line,t.column);}
Type Parser::type(){auto n=qualified_identifier();Type result;if(n=="List"){if(!accept("<"))error("List requires an element type");result=Type::list(type());expect_list_close();}else result=n=="int"?Type::integer:n=="float"?Type::floating:n=="bool"?Type::boolean:n=="str"?Type::string:n=="byte"?Type::byte:n=="void"?Type::void_type:Type::custom(n);if(accept("[")){if(tokens_[current_].kind!=TokenKind::integer)error("array length is required");const auto raw=std::stoull(tokens_[current_++].text);if(raw==0||raw>std::numeric_limits<std::uint32_t>::max())error("invalid array length");expect("]");result=Type::array(std::move(result),static_cast<std::uint32_t>(raw));}return result;}
Visibility Parser::visibility(){if(accept("public"))return Visibility::public_access;if(accept("private"))return Visibility::private_access;if(accept("static"))return Visibility::static_access;if(accept("override"))return Visibility::override_access;error("expected visibility");}
SpaceAst Parser::space(Visibility access){const auto start=tokens_[current_];expect("class");SpaceAst result;result.line=start.line;result.column=start.column;result.name=identifier();result.visibility=access;expect("{");while(!accept("}")){if(accept("override")){if(!result.base_name.empty())error("space can inherit only one base");result.base_name=qualified_identifier();expect(";");continue;}if(tokens_[current_].text=="value"){const auto member_start=tokens_[current_];accept("value");SpaceMember member;member.line=member_start.line;member.column=member_start.column;member.name=identifier();expect(":");if(tokens_[current_].text=="public"||tokens_[current_].text=="private"||tokens_[current_].text=="static"||tokens_[current_].text=="override")member.visibility=visibility();member.constant=accept("const");member.type=type();if(accept("="))member.initializer=expression();expect(";");result.members.push_back(std::move(member));}else{auto method=function();method.owner=result.name;result.methods.push_back(std::move(method));}}result.non_type=std::none_of(result.methods.begin(),result.methods.end(),[](const FunctionAst&method){return method.name=="init"&&method.visibility==Visibility::public_access;});for(auto&method:result.methods)method.non_type_owner=result.non_type;return result;}
SpaceAst Parser::enumeration(){
    const auto start=tokens_[current_];expect("enum");SpaceAst result;result.line=start.line;result.column=start.column;result.name=identifier();result.non_type=true;result.enumeration=true;expect("{");
    std::int64_t next{};
    while(!accept("}")){
        const auto member_start=tokens_[current_];SpaceMember member;member.line=member_start.line;member.column=member_start.column;member.name=identifier();member.visibility=Visibility::static_access;member.constant=true;
        std::int64_t value=next;if(accept("=")){const bool negative=accept("-");if(tokens_[current_].kind!=TokenKind::integer)error("enum value must be an integer literal");value=std::stoll(tokens_[current_++].text);if(negative)value=-value;}
        auto initializer=std::make_unique<LiteralExpr>();initializer->value=value;member.initializer=std::move(initializer);result.members.push_back(std::move(member));
        if(accept("}"))break;expect(",");if(tokens_[current_].text=="}"){accept("}");break;}if(value==std::numeric_limits<std::int64_t>::max())error("enum value is out of range");next=value+1;
    }
    accept(";");return result;
}
ModuleAst Parser::parse(){ModuleAst m;if(accept("export")){m.exported=true;accept(";");}while(accept("import")){m.imports.push_back(identifier());expect(";");}
    std::function<void(std::string)> declarations=[&](std::string prefix){while(tokens_[current_].kind!=TokenKind::end&&tokens_[current_].text!="}"){
        if(tokens_[current_].text=="export"||tokens_[current_].text=="import")error("export must precede imports and imports must precede declarations");
        if(accept("namespace")){auto name=identifier();expect("{");declarations(prefix+name+"::");expect("}");continue;}
        if(tokens_[current_].text=="enum"){auto item=enumeration();item.name=lower_namespace_name(prefix+item.name);for(auto&member:item.members)member.type=Type::custom(item.name);m.spaces.push_back(std::move(item));}
        else if(tokens_[current_].text=="class"){auto item=space();item.name=lower_namespace_name(prefix+item.name);for(auto&method:item.methods)method.owner=item.name;m.spaces.push_back(std::move(item));}
        else if((tokens_[current_].text=="public"||tokens_[current_].text=="private"||tokens_[current_].text=="static")&&tokens_[current_+1].text=="class"){auto access=visibility();auto item=space(access);item.name=lower_namespace_name(prefix+item.name);for(auto&method:item.methods)method.owner=item.name;m.spaces.push_back(std::move(item));}
        else{auto item=function();item.name=lower_namespace_name(prefix+item.name);m.functions.push_back(std::move(item));}
    }};declarations("");return m;}
FunctionAst Parser::function(){
    const auto start=tokens_[current_];
    if(!(accept("func")||accept("function")))error("expected function declaration");
    FunctionAst f;
    f.line=start.line;f.column=start.column;
    f.name=identifier();
    if(accept(":")){
        if(tokens_[current_].text=="public"||tokens_[current_].text=="private"||tokens_[current_].text=="static"||tokens_[current_].text=="override")f.visibility=visibility();
        f.result=type();
    }else f.result=Type::integer;
    expect("(");
    if(!accept(")")){
        do{
            const auto parameter_start=tokens_[current_];auto first=identifier();Parameter p;p.line=parameter_start.line;p.column=parameter_start.column;
            if(accept(":")){p.name=first;p.type=type();}
            else{
                if(first=="List"){expect("<");p.type=Type::list(type());expect_list_close();}
                else p.type=first=="int"?Type::integer:first=="float"?Type::floating:first=="bool"?Type::boolean:first=="str"?Type::string:first=="byte"?Type::byte:Type::custom(first);
                if(accept("[")){if(tokens_[current_].kind!=TokenKind::integer)error("array length is required");const auto raw=std::stoull(tokens_[current_++].text);if(raw==0||raw>std::numeric_limits<std::uint32_t>::max())error("invalid array length");expect("]");p.type=Type::array(std::move(p.type),static_cast<std::uint32_t>(raw));}
                p.name=identifier();
            }
            f.parameters.push_back(std::move(p));
        }while(accept(","));
        expect(")");
    }
    f.body=block();return f;
}
std::vector<StmtPtr> Parser::block(){expect("{");std::vector<StmtPtr>b;while(!accept("}")){if(tokens_[current_].kind==TokenKind::end)error("unterminated block");b.push_back(statement());}return b;}
StmtPtr Parser::statement(){
    const auto start=tokens_[current_];auto located=[&](StmtPtr statement){statement->line=start.line;statement->column=start.column;return statement;};
    if(accept("value")){auto s=std::make_unique<VariableStmt>();s->name=identifier();expect(":");s->constant=accept("const");s->type=type();if(accept("="))s->initializer=expression();expect(";");return located(std::move(s));}
    if(accept("free")){auto s=std::make_unique<FreeStmt>();s->name=identifier();expect(";");return located(std::move(s));}
    if(accept("return")){auto s=std::make_unique<ReturnStmt>();if(!accept(";")){s->value=expression();expect(";");}return located(std::move(s));}
    if(accept("throw")){auto s=std::make_unique<ThrowStmt>();s->value=expression();expect(";");return located(std::move(s));}
    if(accept("try")){auto s=std::make_unique<TryStmt>();s->body=block();expect("catch");s->catch_body=block();return located(std::move(s));}
    if(accept("if")){
        auto root=std::make_unique<IfStmt>(); auto* branch=root.get();
        branch->condition=expression();accept(";");branch->then_body=block();
        while(accept("elif")){auto next=std::make_unique<IfStmt>();next->condition=expression();accept(";");next->then_body=block();branch->else_body.push_back(std::move(next));branch=static_cast<IfStmt*>(branch->else_body.back().get());}
        if(accept("else"))branch->else_body=block();return located(std::move(root));
    }
    if(accept("while")){auto s=std::make_unique<WhileStmt>();s->condition=expression();accept(";");s->body=block();return located(std::move(s));}
    if(accept("loop")){auto s=std::make_unique<LoopStmt>();s->body=block();return located(std::move(s));}
    if(accept("break")){expect(";");return located(std::make_unique<BreakStmt>());}
    if(accept("continue")){expect(";");return located(std::make_unique<ContinueStmt>());}
    if(accept("switch")){
        auto s=std::make_unique<SwitchStmt>();expect("(");s->value=expression();expect(")");expect("{");
        while(!accept("}")){expect("case");if(accept("default")){if(!s->default_body.empty())error("duplicate switch default");s->default_body=block();continue;}SwitchCase item;item.value=primary();if(!dynamic_cast<LiteralExpr*>(item.value.get())&&!dynamic_cast<MemberExpr*>(item.value.get()))error("case requires a literal or enum member");item.body=block();s->cases.push_back(std::move(item));}
        return located(std::move(s));
    }
    auto left=expression();
    if(accept("=")){auto s=std::make_unique<AssignStmt>();s->target=std::move(left);s->value=tokens_[current_].text=="("?init_list():expression();expect(";");return located(std::move(s));}
    auto s=std::make_unique<ExprStmt>();s->value=std::move(left);expect(";");return located(std::move(s));
}
ExprPtr Parser::primary(){
    if(accept("not")||accept("!")){auto value=primary();auto literal=std::make_unique<LiteralExpr>();literal->value=false;auto result=std::make_unique<BinaryExpr>();result->op="==";result->left=std::move(value);result->right=std::move(literal);return result;}
    if(accept("-")){auto value=primary();auto zero=std::make_unique<LiteralExpr>();zero->value=std::int64_t{0};auto result=std::make_unique<BinaryExpr>();result->op="-";result->left=std::move(zero);result->right=std::move(value);return result;}
    ExprPtr result;
    if(accept("{")){auto array=std::make_unique<ArrayLiteralExpr>();if(!accept("}")){do{array->values.push_back(expression());}while(accept(","));expect("}");}result=std::move(array);}
    else {const auto token=tokens_[current_++];if(token.kind==TokenKind::integer){auto e=std::make_unique<LiteralExpr>();e->value=std::stoll(token.text);result=std::move(e);}else if(token.kind==TokenKind::floating){auto e=std::make_unique<LiteralExpr>();e->value=std::stod(token.text);result=std::move(e);}else if(token.kind==TokenKind::string){auto e=std::make_unique<LiteralExpr>();e->value=token.text;result=std::move(e);}else if(token.text=="true"||token.text=="false"){auto e=std::make_unique<LiteralExpr>();e->value=token.text=="true";result=std::move(e);}else if(token.text=="("){result=expression();expect(")");}else if(token.kind==TokenKind::identifier){if(token.text=="List"&&accept("<")){auto e=std::make_unique<ListExpr>();e->element=type();expect_list_close();expect("(");expect(")");result=std::move(e);}else{std::string name=token.text;while(tokens_[current_].text=="::"&&tokens_[current_+1].kind==TokenKind::identifier){current_+=2;name+="::"+tokens_[current_-1].text;}if(accept("(")){auto e=std::make_unique<CallExpr>();e->name=std::move(name);if(!accept(")")){do{e->arguments.push_back(expression());}while(accept(","));expect(")");}result=std::move(e);}else if(auto split=name.rfind("::");split!=std::string::npos){auto receiver=std::make_unique<NameExpr>();receiver->name=name.substr(0,split);auto e=std::make_unique<MemberExpr>();e->value=std::move(receiver);e->name=name.substr(split+2);e->scope_access=true;result=std::move(e);}else{auto e=std::make_unique<NameExpr>();e->name=std::move(name);result=std::move(e);}}}else error("expected expression");}
    while(true){
        if(accept("[")){auto index=expression();expect("]");auto node=std::make_unique<IndexExpr>();node->value=std::move(result);node->index=std::move(index);result=std::move(node);}
        else if(tokens_[current_].text=="."||tokens_[current_].text=="::"){
            const bool scoped=accept("::");if(!scoped)expect(".");
            auto name=identifier();
            if(accept("(")){
                auto node=std::make_unique<MethodCallExpr>();node->receiver=std::move(result);node->name=std::move(name);node->scope_access=scoped;if(!accept(")")){do{node->arguments.push_back(expression());}while(accept(","));expect(")");}result=std::move(node);
            }else{auto node=std::make_unique<MemberExpr>();node->value=std::move(result);node->name=std::move(name);node->scope_access=scoped;result=std::move(node);}
        }else break;
    }return result;}
ExprPtr Parser::expression(int minimum){auto left=primary();static const std::unordered_map<std::string,int> prec{{"or",1},{"|",1},{"and",2},{"&",2},{"==",3},{"!=",3},{"<",3},{">",3},{"<=",3},{">=",3},{"=<",3},{"=>",3},{"+",4},{"-",4},{"*",5},{"/",5},{"%",5}};while(true){auto it=prec.find(tokens_[current_].text);if(it==prec.end()||it->second<minimum)break;auto op=tokens_[current_++].text;auto right=expression(it->second+1);auto e=std::make_unique<BinaryExpr>();e->op=op=="&"?"and":op=="|"?"or":op;e->left=std::move(left);e->right=std::move(right);left=std::move(e);}return left;}
ExprPtr Parser::init_list(){expect("(");auto result=std::make_unique<InitListExpr>();if(!accept(")")){do{result->arguments.push_back(expression());}while(accept(","));expect(")");}return result;}

void TypeChecker::check(ModuleAst& module,bool require_main){
    std::unordered_map<std::string,SpaceAst*> spaces;
    std::unordered_map<std::string,std::uint32_t> static_slots;std::uint32_t next_static_slot{};
    for(auto&space:module.spaces){
        if(!spaces.emplace(space.name,&space).second)throw SourceError("duplicate space: "+space.name,space.line,space.column);
        std::unordered_map<std::string,bool> member_names;
        for(const auto&member:space.members)if(!member_names.emplace(member.name,true).second)throw SourceError("duplicate member: "+space.name+"."+member.name,member.line,member.column);
        std::unordered_map<std::string,bool> method_signatures;
        for(const auto&method:space.methods){std::vector<Type>parameters;for(const auto&parameter:method.parameters)parameters.push_back(parameter.type);auto symbol=function_symbol(method.name,parameters,method.result,space.name,space.non_type);if(!method_signatures.emplace(symbol,true).second)throw SourceError("duplicate method: "+symbol,method.line,method.column);}
    }
    for(auto&space:module.spaces)if(!space.base_name.empty()&&!spaces.contains(space.base_name))throw SourceError("unknown base space: "+space.base_name,space.line,space.column);
    for(auto&space:module.spaces)if(!space.base_name.empty()&&spaces.at(space.base_name)->enumeration)throw SourceError("enum cannot be inherited: "+space.base_name,space.line,space.column);
    for(auto&space:module.spaces){std::unordered_set<std::string>visited;for(auto*current=&space;current&&!current->base_name.empty();current=spaces.at(current->base_name)){if(!visited.insert(current->name).second)throw SourceError("circular space inheritance: "+space.name,space.line,space.column);if(current->base_name==space.name)throw SourceError("circular space inheritance: "+space.name,space.line,space.column);}}
    auto is_space_or_derived=[&](const Type&type,std::string_view base_name){if(!type.is_custom())return false;for(auto*current=spaces.at(type.name);current;current=current->base_name.empty()?nullptr:spaces.at(current->base_name))if(current->name==base_name)return true;return false;};
    std::function<std::vector<std::pair<SpaceAst*,SpaceMember*>>(SpaceAst&)> physical_members=[&](SpaceAst&space){std::vector<std::pair<SpaceAst*,SpaceMember*>>result;if(!space.base_name.empty())result=physical_members(*spaces.at(space.base_name));for(auto&member:space.members)if(member.visibility!=Visibility::static_access)result.emplace_back(&space,&member);return result;};
    auto visible_member=[&](SpaceAst&space,const std::string&name)->std::optional<std::pair<SpaceAst*,SpaceMember*>>{for(auto&member:space.members)if(member.name==name)return std::pair{&space,&member};for(auto*base=space.base_name.empty()?nullptr:spaces.at(space.base_name);base;base=base->base_name.empty()?nullptr:spaces.at(base->base_name))for(auto&member:base->members)if(member.name==name&&member.visibility==Visibility::override_access)return std::pair{base,&member};return std::nullopt;};
    const auto list_enabled=spaces.contains("List")&&spaces.at("List")->list_template;
    std::function<bool(const Type&)> known_type=[&](const Type&type){if(type.is_list())return list_enabled&&known_type(type.element_type());if(type.kind==TypeKind::array)return known_type(type.element_type());return !type.is_custom()||spaces.contains(type.name);};
    for(const auto&space:module.spaces){
        for(const auto&member:space.members){if(member.type==Type::void_type)throw SourceError("member cannot have void type: "+space.name+"."+member.name,member.line,member.column);if(!known_type(member.type))throw SourceError("unknown member type: "+member.type.display(),member.line,member.column);}
        for(const auto&method:space.methods){
            if(method.name=="init"&&method.visibility==Visibility::override_access)throw SourceError("init method cannot be inherited: "+space.name+".init",method.line,method.column);
            if(!known_type(method.result))throw SourceError("unknown method result type: "+method.result.display(),method.line,method.column);
            for(const auto&parameter:method.parameters){if(parameter.type==Type::void_type)throw SourceError("parameter cannot have void type: "+parameter.name,parameter.line,parameter.column);if(!known_type(parameter.type))throw SourceError("unknown parameter type: "+parameter.type.display(),parameter.line,parameter.column);}
        }
        for(std::uint32_t index=0;index<space.members.size();++index)if(space.members[index].visibility==Visibility::static_access)static_slots.emplace(space.name+"."+space.members[index].name,next_static_slot++);
    }
    std::function<Type(Expr&)> initializer_type=[&](Expr&e)->Type{if(auto*literal=dynamic_cast<LiteralExpr*>(&e)){if(std::holds_alternative<std::int64_t>(literal->value))return e.inferred=Type::integer;if(std::holds_alternative<double>(literal->value))return e.inferred=Type::floating;if(std::holds_alternative<bool>(literal->value))return e.inferred=Type::boolean;return e.inferred=Type::string;}if(auto*list=dynamic_cast<ListExpr*>(&e)){auto result=Type::list(list->element);if(!known_type(result))throw SourceError("List requires import cpp and a known element type");return e.inferred=result;}if(auto*array=dynamic_cast<ArrayLiteralExpr*>(&e)){if(array->values.empty())throw SourceError("cannot infer empty member initializer");auto element=initializer_type(*array->values.front());for(std::size_t n=1;n<array->values.size();++n)if(initializer_type(*array->values[n])!=element)throw SourceError("member initializer array type mismatch");return e.inferred=Type::array(element,static_cast<std::uint32_t>(array->values.size()));}if(auto*binary=dynamic_cast<BinaryExpr*>(&e)){auto left=initializer_type(*binary->left),right=initializer_type(*binary->right);if(left==Type::integer&&right==Type::integer)return e.inferred=Type::integer;if((left==Type::integer||left==Type::floating)&&(right==Type::integer||right==Type::floating))return e.inferred=Type::floating;if(left==Type::string&&right==Type::string&&binary->op=="+")return e.inferred=Type::string;}throw SourceError("member initializer must be a self-contained expression");};
    for(auto&space:module.spaces)for(auto&member:space.members)if(member.initializer){try{if(space.enumeration){if(!dynamic_cast<LiteralExpr*>(member.initializer.get())||!std::holds_alternative<std::int64_t>(static_cast<LiteralExpr*>(member.initializer.get())->value))throw SourceError("enum value must be an integer literal");member.initializer->inferred=member.type;}else if(initializer_type(*member.initializer)!=member.type)throw SourceError("member initializer type mismatch: "+space.name+"."+member.name);}catch(const SourceError&error){if(error.has_location())throw;throw SourceError(error.message(),member.line,member.column);}}
    for(const auto&function:module.functions){
        if(!known_type(function.result))throw SourceError("unknown function result type: "+function.result.display(),function.line,function.column);
        for(const auto&parameter:function.parameters){if(parameter.type==Type::void_type)throw SourceError("parameter cannot have void type: "+parameter.name,parameter.line,parameter.column);if(!known_type(parameter.type))throw SourceError("unknown parameter type: "+parameter.type.display(),parameter.line,parameter.column);}
    }
    std::unordered_map<std::string,std::vector<FunctionAst*>> funcs;for(auto&f:module.functions){auto&overloads=funcs[f.name];const auto duplicate=std::any_of(overloads.begin(),overloads.end(),[&](const FunctionAst*existing){if(existing->parameters.size()!=f.parameters.size())return false;for(std::size_t index=0;index<f.parameters.size();++index)if(existing->parameters[index].type!=f.parameters[index].type)return false;return true;});if(duplicate)throw SourceError("duplicate function overload: "+f.name,f.line,f.column);overloads.push_back(&f);}if(require_main&&!funcs.contains("main"))throw SourceError("missing main function",1,1);if(require_main&&(funcs.at("main").size()!=1||!funcs.at("main").front()->parameters.empty()))throw SourceError("main must have exactly one zero-parameter overload",funcs.at("main").front()->line,funcs.at("main").front()->column);
    std::vector<FunctionAst*> checked_functions;for(auto&function:module.functions)checked_functions.push_back(&function);for(auto&space:module.spaces)for(auto&method:space.methods)checked_functions.push_back(&method);
    for(auto*function:checked_functions){auto&f=*function;if(!f.native_name.empty()||!f.external_library.empty())continue;std::unordered_map<std::string,std::pair<Type,bool>> env;std::unordered_set<std::string>initialized;std::unordered_map<std::string,std::vector<bool>>array_initialized;if(!f.owner.empty()&&f.visibility!=Visibility::static_access&&!f.non_type_owner){env.emplace("self",std::pair{Type::custom(f.owner),false});initialized.insert("self");}for(auto&p:f.parameters){if(!env.emplace(p.name,std::pair{p.type,false}).second)throw SourceError("duplicate parameter: "+p.name,p.line,p.column);initialized.insert(p.name);if(p.type.is_array()&&p.type.length)array_initialized.emplace(p.name,std::vector<bool>(*p.type.length,true));}bool returned=false;
        std::function<Type(Expr&)> expr=[&](Expr&e)->Type{
            if(auto*x=dynamic_cast<LiteralExpr*>(&e)){if(std::holds_alternative<std::int64_t>(x->value))return e.inferred=Type::integer;if(std::holds_alternative<double>(x->value))return e.inferred=Type::floating;if(std::holds_alternative<bool>(x->value))return e.inferred=Type::boolean;return e.inferred=Type::string;}
            if(auto*x=dynamic_cast<NameExpr*>(&e)){auto i=env.find(x->name);if(i==env.end())throw SourceError("undefined variable: "+x->name);if(!initialized.contains(x->name))throw SourceError("use of uninitialized variable: "+x->name);return e.inferred=i->second.first;}
            if(auto*x=dynamic_cast<ListExpr*>(&e)){auto result=Type::list(x->element);if(!known_type(result))throw SourceError("List requires import cpp and a known element type");return e.inferred=result;}
            if(auto*x=dynamic_cast<CallExpr*>(&e)){
                const auto source_name=x->name;const auto lowered_name=lower_namespace_name(source_name);
                if(auto space_it=spaces.find(lowered_name);space_it!=spaces.end()){
                    x->name=lowered_name;
                    auto&space=*space_it->second;
                    if(space.non_type)throw SourceError("space is not a constructible type: "+space.name);
                    std::vector<Type>parameter_types;for(auto&argument:x->arguments)parameter_types.push_back(expr(*argument));FunctionAst* init{};
                    for(auto&method:space.methods){if(method.name!="init"||method.visibility!=Visibility::public_access||method.parameters.size()!=parameter_types.size())continue;bool matches=true;for(std::size_t n=0;n<parameter_types.size();++n)matches=matches&&method.parameters[n].type==parameter_types[n];if(matches){if(init)throw SourceError("ambiguous init overload: "+space.name);init=&method;}}
                    if(!init)throw SourceError("no matching public init: "+space.name);
                    x->constructs_space=true;x->member_count=static_cast<std::uint32_t>(physical_members(space).size());x->resolved_symbol=function_symbol(init->name,parameter_types,init->result,space.name,space.non_type);return e.inferred=Type::custom(space.name);
                }
                if(auto i=funcs.find(lowered_name);i!=funcs.end()){x->name=lowered_name;std::vector<Type>argument_types;for(auto&argument:x->arguments)argument_types.push_back(expr(*argument));FunctionAst*selected{};for(auto*candidate:i->second){if(candidate->parameters.size()!=argument_types.size())continue;bool matches=true;for(std::size_t n=0;n<argument_types.size();++n)if(candidate->parameters[n].type!=argument_types[n]){matches=false;break;}if(matches){selected=candidate;break;}}if(!selected)throw SourceError("no matching function overload: "+source_name);std::vector<Type>parameter_types;for(const auto&parameter:selected->parameters)parameter_types.push_back(parameter.type);x->resolved_symbol=function_symbol(selected->name,parameter_types,selected->result);return e.inferred=selected->result;}
                if(auto split=source_name.rfind("::");split!=std::string::npos){auto owner_name=lower_namespace_name(source_name.substr(0,split)),method_name=source_name.substr(split+2);if(auto owner=spaces.find(owner_name);owner!=spaces.end()){std::vector<Type>argument_types;for(auto&argument:x->arguments)argument_types.push_back(expr(*argument));FunctionAst*selected{};for(auto&method:owner->second->methods){const auto scoped=method.visibility==Visibility::static_access||owner->second->non_type;if(method.name!=method_name||!scoped||method.parameters.size()!=argument_types.size())continue;bool matches=true;for(std::size_t n=0;n<argument_types.size();++n)matches=matches&&method.parameters[n].type==argument_types[n];if(matches){if(selected)throw SourceError("ambiguous method call: "+source_name);selected=&method;}}if(!selected)throw SourceError("no matching method: "+source_name);if(selected->visibility==Visibility::private_access&&f.owner!=owner_name)throw SourceError("private method access: "+source_name);x->resolved_symbol=function_symbol(selected->name,argument_types,selected->result,owner_name,owner->second->non_type);return e.inferred=selected->result;}}
                throw SourceError("undefined function: "+source_name);
            }
            if(auto*x=dynamic_cast<MethodCallExpr*>(&e)){
                Type owner;bool space_access=false;if(auto*name=dynamic_cast<NameExpr*>(x->receiver.get());name&&spaces.contains(lower_namespace_name(name->name))){name->name=lower_namespace_name(name->name);owner=Type::custom(name->name);space_access=true;x->receiver->inferred=owner;}else owner=expr(*x->receiver);if(owner.is_array()&&x->name=="size"&&x->arguments.empty()&&!x->scope_access){x->resolved_symbol="$array.size";return e.inferred=Type::integer;}const auto mutable_list=[&](){if(auto*name=dynamic_cast<NameExpr*>(x->receiver.get());name&&env.at(name->name).second)throw SourceError("cannot mutate const List: "+name->name);};if(owner.is_list()&&!x->scope_access&&x->name=="new"&&x->arguments.size()==1){mutable_list();auto actual=expr(*x->arguments.front()),element=owner.element_type();if(actual!=element){if(element==Type::byte)if(auto*literal=dynamic_cast<LiteralExpr*>(x->arguments.front().get()))if(auto*value=std::get_if<std::int64_t>(&literal->value);value&&*value>=0&&*value<=255){literal->inferred=Type::byte;actual=Type::byte;}}if(actual!=element)throw SourceError("List.new element type mismatch");x->resolved_symbol="$list.new";return e.inferred=Type::integer;}if(owner.is_list()&&!x->scope_access&&x->name=="delete"&&x->arguments.size()==1){mutable_list();if(expr(*x->arguments.front())!=Type::integer)throw SourceError("List.delete index must be int");x->resolved_symbol="$list.delete";return e.inferred=Type::integer;}if(space_access!=x->scope_access)throw SourceError(space_access?"space access requires '::'":"instance access requires '.'");if(!owner.is_custom())throw SourceError("method call requires a space object");auto space_it=spaces.find(owner.name);if(space_it==spaces.end())throw SourceError("unknown space type: "+owner.name);
                std::vector<Type>argument_types;for(auto&argument:x->arguments)argument_types.push_back(expr(*argument));
                FunctionAst* selected{};SpaceAst*selected_owner{};auto consider=[&](SpaceAst&candidate,bool inherited){for(auto&method:candidate.methods){if(inherited&&(method.name=="init"||method.visibility!=Visibility::override_access))continue;const auto scoped_method=method.visibility==Visibility::static_access||candidate.non_type;if(method.name!=x->name||method.parameters.size()!=argument_types.size()||(space_access!=scoped_method))continue;bool matches=true;for(std::size_t n=0;n<argument_types.size();++n)matches=matches&&method.parameters[n].type==argument_types[n];if(matches){if(selected)throw SourceError("ambiguous method call: "+owner.name+"."+x->name);selected=&method;selected_owner=&candidate;}}};consider(*space_it->second,false);for(auto*base=space_it->second->base_name.empty()?nullptr:spaces.at(space_it->second->base_name);base;base=base->base_name.empty()?nullptr:spaces.at(base->base_name))consider(*base,true);
                if(!selected)throw SourceError("no matching method: "+owner.name+"."+x->name);if(selected->visibility==Visibility::private_access&&f.owner!=selected_owner->name)throw SourceError("private method access: "+owner.name+"."+x->name);const auto selected_scoped=selected->visibility==Visibility::static_access||selected_owner->non_type;if(space_access&&!selected_scoped)throw SourceError("instance method requires an object: "+owner.name+"."+x->name);if(!space_access&&selected_scoped)throw SourceError("static or non-type method requires space access: "+owner.name+"."+x->name);
                x->static_call=space_access;x->resolved_symbol=function_symbol(selected->name,argument_types,selected->result,selected_owner->name,selected_owner->non_type);return e.inferred=selected->result;
            }
            if(auto*x=dynamic_cast<ArrayLiteralExpr*>(&e)){if(x->values.empty())throw SourceError("cannot infer empty array type");auto element=expr(*x->values.front());if(element==Type::void_type)throw SourceError("array element cannot have void type");for(std::size_t n=1;n<x->values.size();++n){auto value_type=expr(*x->values[n]);if(value_type==Type::void_type)throw SourceError("array element cannot have void type");if(value_type!=element)throw SourceError("array elements must have one type");}return e.inferred=Type::array(element,static_cast<std::uint32_t>(x->values.size()));}
            if(auto*x=dynamic_cast<IndexExpr*>(&e)){auto container=expr(*x->value);if(!container.is_array())throw SourceError("indexing requires an array");if(expr(*x->index)!=Type::integer)throw SourceError("array index must be int");if(auto*name=dynamic_cast<NameExpr*>(x->value.get());name&&array_initialized.contains(name->name)){const auto&state=array_initialized.at(name->name);if(auto*literal=dynamic_cast<LiteralExpr*>(x->index.get());literal&&std::holds_alternative<std::int64_t>(literal->value)){auto index=std::get<std::int64_t>(literal->value);if(index>=0&&static_cast<std::size_t>(index)<state.size()&&!state[static_cast<std::size_t>(index)])throw SourceError("use of uninitialized array element: "+name->name+"["+std::to_string(index)+"]");}else if(!std::all_of(state.begin(),state.end(),[](bool value){return value;}))throw SourceError("array may contain uninitialized elements: "+name->name);}return e.inferred=container.element_type();}
            if(auto*x=dynamic_cast<SizeExpr*>(&e)){if(!expr(*x->value).is_array())throw SourceError("size() requires an array");return e.inferred=Type::integer;}
            if(auto*x=dynamic_cast<MemberExpr*>(&e)){
                Type owner;bool space_access=false;if(auto*name=dynamic_cast<NameExpr*>(x->value.get());name&&spaces.contains(lower_namespace_name(name->name))){name->name=lower_namespace_name(name->name);owner=Type::custom(name->name);space_access=true;x->value->inferred=owner;}else owner=expr(*x->value);if(space_access!=x->scope_access)throw SourceError(space_access?"space access requires '::'":"instance access requires '.'");if(!owner.is_custom())throw SourceError("member access requires a space object");
                auto space_it=spaces.find(owner.name);if(space_it==spaces.end())throw SourceError("unknown space type: "+owner.name);
                auto found=visible_member(*space_it->second,x->name);if(!found)throw SourceError("unknown member: "+owner.name+"."+x->name);auto declaring=found->first;auto member=found->second;
                if(member->visibility==Visibility::private_access&&f.owner!=declaring->name)throw SourceError("private member access: "+owner.name+"."+x->name);
                if(space_access&&member->visibility!=Visibility::static_access)throw SourceError("instance member requires an object: "+owner.name+"."+x->name);if(!space_access&&member->visibility==Visibility::static_access)throw SourceError("static member requires space access: "+owner.name+"."+x->name);
                x->static_member=space_access;if(space_access)x->member_index=static_slots.at(declaring->name+"."+x->name);else{auto layout=physical_members(*space_it->second);auto position=std::find_if(layout.begin(),layout.end(),[&](const auto&entry){return entry.second==member;});x->member_index=static_cast<std::uint32_t>(std::distance(layout.begin(),position));}return e.inferred=member->type;
            }
            auto*x=dynamic_cast<BinaryExpr*>(&e);auto l=expr(*x->left),r=expr(*x->right);if(l==Type::void_type||r==Type::void_type)throw SourceError("void expression cannot be used as an operand");if(x->op=="and"||x->op=="or"){if(l!=Type::boolean||r!=Type::boolean)throw SourceError("logical operands must be bool");return e.inferred=Type::boolean;}const auto l_enum=l.is_custom()&&spaces.at(l.name)->enumeration,r_enum=r.is_custom()&&spaces.at(r.name)->enumeration;if(l_enum||r_enum){if(!l_enum||!r_enum||l!=r)throw SourceError("enum operands must have the same type");if(x->op=="=="||x->op=="!="||x->op=="<"||x->op==">"||x->op=="<="||x->op==">="||x->op=="=<"||x->op=="=>")return e.inferred=Type::boolean;throw SourceError("enum values only support comparison");}if(x->op=="=="||x->op=="!="||x->op=="<"||x->op==">"||x->op=="<="||x->op==">="||x->op=="=<"||x->op=="=>")return e.inferred=Type::boolean;if(l==Type::string&&r==Type::string&&x->op=="+")return e.inferred=Type::string;if((l==Type::integer||l==Type::floating)&&(r==Type::integer||r==Type::floating))return e.inferred=(l==Type::floating||r==Type::floating||x->op=="/")?Type::floating:Type::integer;throw SourceError("invalid binary operand types");
        };
        std::function<bool(const Type&,Expr&)> assignable=[&](const Type&target,Expr&source){
            const auto actual=expr(source);if(actual==target)return true;
            if(target==Type::byte){if(auto*literal=dynamic_cast<LiteralExpr*>(&source)){if(auto*value=std::get_if<std::int64_t>(&literal->value)){if(*value>=0&&*value<=255){source.inferred=Type::byte;return true;}throw SourceError("byte literal is out of range: "+std::to_string(*value));}}return false;}
            if(target.is_array()&&target.element_type()==Type::byte){if(auto*array=dynamic_cast<ArrayLiteralExpr*>(&source)){if(target.length&&*target.length!=array->values.size())return false;for(auto&value:array->values)if(!assignable(Type::byte,*value))return false;source.inferred=Type::array(Type::byte,static_cast<std::uint32_t>(array->values.size()));return true;}}
            return false;
        };
        std::function<void(std::vector<StmtPtr>&,int,int)> stmts;
        stmts=[&](std::vector<StmtPtr>&body,int loop_depth,int switch_depth){for(auto&s:body){try{
            if(auto*x=dynamic_cast<VariableStmt*>(s.get())){if(env.contains(x->name))throw SourceError("duplicate variable: "+x->name);if(x->type==Type::void_type)throw SourceError("variable cannot have void type: "+x->name);if(!known_type(x->type))throw SourceError("unknown variable type: "+x->type.display());if(x->type.is_custom()&&spaces.at(x->type.name)->non_type&&!spaces.at(x->type.name)->enumeration)throw SourceError("non-type space cannot be used as a value type: "+x->type.name);if(x->initializer){if(expr(*x->initializer)==Type::void_type)throw SourceError("void expression cannot initialize variable: "+x->name);if(!assignable(x->type,*x->initializer))throw SourceError("initializer type mismatch: "+x->name);}env.emplace(x->name,std::pair{x->type,x->constant});if(x->initializer||x->type.is_array())initialized.insert(x->name);if(x->type.is_array()&&x->type.length)array_initialized[x->name]=std::vector<bool>(*x->type.length,x->initializer!=nullptr);}
            else if(auto*x=dynamic_cast<FreeStmt*>(s.get())){auto i=env.find(x->name);if(i==env.end())throw SourceError("cannot free undefined variable: "+x->name);env.erase(i);initialized.erase(x->name);array_initialized.erase(x->name);}
            else if(auto*x=dynamic_cast<AssignStmt*>(s.get())){
                Type target_type;
                if(auto*name=dynamic_cast<NameExpr*>(x->target.get())){auto i=env.find(name->name);if(i==env.end())throw SourceError("undefined variable: "+name->name);if(i->second.second)throw SourceError("cannot assign const: "+name->name);target_type=i->second.first;x->target->inferred=target_type;}
                else if(auto*member=dynamic_cast<MemberExpr*>(x->target.get())){target_type=expr(*member);auto owner=member->value->inferred;auto layout=visible_member(*spaces.at(owner.name),member->name);if(layout&&layout->second->constant)throw SourceError("cannot assign const member: "+owner.name+"."+member->name);}
                else if(auto*index=dynamic_cast<IndexExpr*>(x->target.get())){auto container=expr(*index->value);if(!container.is_array())throw SourceError("index assignment requires an array");if(auto*name=dynamic_cast<NameExpr*>(index->value.get());name&&env.at(name->name).second)throw SourceError("cannot modify const array: "+name->name);if(expr(*index->index)!=Type::integer)throw SourceError("array index must be int");target_type=container.element_type();}
                else throw SourceError("invalid assignment target");
                if(auto*init=dynamic_cast<InitListExpr*>(x->value.get())){
                    if(!target_type.is_custom())throw SourceError("delayed initialization requires a space variable");auto&space=*spaces.at(target_type.name);std::vector<Type>types;for(auto&argument:init->arguments)types.push_back(expr(*argument));FunctionAst* selected{};for(auto&method:space.methods){if(method.name!="init"||method.visibility!=Visibility::public_access||method.parameters.size()!=types.size())continue;bool matches=true;for(std::size_t n=0;n<types.size();++n)matches=matches&&method.parameters[n].type==types[n];if(matches){if(selected)throw SourceError("ambiguous init overload: "+space.name);selected=&method;}}if(!selected)throw SourceError("no matching public init: "+space.name);init->space_name=space.name;init->member_count=static_cast<std::uint32_t>(physical_members(space).size());init->resolved_symbol=function_symbol(selected->name,types,selected->result,space.name,space.non_type);init->inferred=target_type;
                }else{auto value_type=expr(*x->value);if(value_type==Type::void_type)throw SourceError("void expression cannot be assigned");if(!assignable(target_type,*x->value))throw SourceError("assignment type mismatch");}if(auto*name=dynamic_cast<NameExpr*>(x->target.get())){initialized.insert(name->name);if(target_type.is_array()&&target_type.length)array_initialized[name->name]=std::vector<bool>(*target_type.length,true);}else if(auto*index=dynamic_cast<IndexExpr*>(x->target.get()))if(auto*name=dynamic_cast<NameExpr*>(index->value.get());name&&array_initialized.contains(name->name))if(auto*literal=dynamic_cast<LiteralExpr*>(index->index.get());literal&&std::holds_alternative<std::int64_t>(literal->value)){auto position=std::get<std::int64_t>(literal->value);if(position>=0&&static_cast<std::size_t>(position)<array_initialized[name->name].size())array_initialized[name->name][static_cast<std::size_t>(position)]=true;}
            }
            else if(auto*x=dynamic_cast<ReturnStmt*>(s.get())){if(f.result==Type::void_type){if(x->value)throw SourceError("void function cannot return a value: "+f.name);}else{if(!x->value||!assignable(f.result,*x->value))throw SourceError("return type mismatch: "+f.name);}returned=true;}
            else if(auto*x=dynamic_cast<ThrowStmt*>(s.get())){if(!is_space_or_derived(expr(*x->value),"Error"))throw SourceError("throw expression must be Error or a derived type");}
            else if(auto*x=dynamic_cast<TryStmt*>(s.get())){auto before=initialized;auto before_arrays=array_initialized;stmts(x->body,loop_depth,switch_depth);auto try_state=initialized;auto try_arrays=array_initialized;initialized=before;array_initialized=before_arrays;stmts(x->catch_body,loop_depth,switch_depth);for(auto it=initialized.begin();it!=initialized.end();)if(!try_state.contains(*it))it=initialized.erase(it);else++it;for(auto&[name,state]:array_initialized)if(try_arrays.contains(name))for(std::size_t index=0;index<state.size();++index)state[index]=state[index]&&try_arrays[name][index];}
            else if(auto*x=dynamic_cast<ExprStmt*>(s.get()))(void)expr(*x->value);
            else if(auto*x=dynamic_cast<IfStmt*>(s.get())){if(expr(*x->condition)!=Type::boolean)throw SourceError("if condition must be bool");auto before=initialized;auto before_arrays=array_initialized;stmts(x->then_body,loop_depth,switch_depth);auto then_state=initialized;auto then_arrays=array_initialized;initialized=before;array_initialized=before_arrays;stmts(x->else_body,loop_depth,switch_depth);for(auto it=initialized.begin();it!=initialized.end();)if(!then_state.contains(*it))it=initialized.erase(it);else++it;for(auto&[name,state]:array_initialized)if(then_arrays.contains(name))for(std::size_t index=0;index<state.size();++index)state[index]=state[index]&&then_arrays[name][index];}
            else if(auto*x=dynamic_cast<WhileStmt*>(s.get())){if(expr(*x->condition)!=Type::boolean)throw SourceError("while condition must be bool");auto before=initialized;auto before_arrays=array_initialized;stmts(x->body,loop_depth+1,switch_depth);initialized=std::move(before);array_initialized=std::move(before_arrays);}
            else if(auto*x=dynamic_cast<LoopStmt*>(s.get())){auto before=initialized;auto before_arrays=array_initialized;stmts(x->body,loop_depth+1,switch_depth);initialized=std::move(before);array_initialized=std::move(before_arrays);}
            else if(dynamic_cast<BreakStmt*>(s.get())){if(loop_depth==0&&switch_depth==0)throw SourceError("break outside loop or switch");}
            else if(dynamic_cast<ContinueStmt*>(s.get())){if(loop_depth==0)throw SourceError("continue outside loop");}
            else if(auto*x=dynamic_cast<SwitchStmt*>(s.get())){auto choice=expr(*x->value);if(choice==Type::void_type)throw SourceError("switch value cannot be void");auto before=initialized;auto before_arrays=array_initialized;for(auto&item:x->cases){if(expr(*item.value)!=choice)throw SourceError("switch case type mismatch");stmts(item.body,loop_depth,switch_depth+1);initialized=before;array_initialized=before_arrays;}stmts(x->default_body,loop_depth,switch_depth+1);initialized=std::move(before);array_initialized=std::move(before_arrays);}
        }catch(const SourceError&error){if(error.has_location())throw;throw SourceError(error.message(),s->line,s->column);}}};stmts(f.body,0,0);if(f.result!=Type::void_type&&!returned)throw SourceError("function requires return: "+f.name,f.line,f.column);}
}

namespace {
using ConstantEnvironment=std::unordered_map<std::string,bytecode::Constant>;

std::optional<bytecode::Constant> fold_binary(const std::string&op,const bytecode::Constant&left,const bytecode::Constant&right){
    const auto integer=[](const bytecode::Constant&value){return std::get_if<std::int64_t>(&value);};
    const auto number=[](const bytecode::Constant&value)->std::optional<double>{if(auto*v=std::get_if<double>(&value))return *v;if(auto*v=std::get_if<std::int64_t>(&value))return static_cast<double>(*v);return std::nullopt;};
    const auto checked_integer=[&](auto operation)->std::optional<bytecode::Constant>{auto*l=integer(left),*r=integer(right);if(!l||!r)return std::nullopt;std::int64_t result{};if(operation(*l,*r,result))return bytecode::Constant{result};return std::nullopt;};
    if(op=="+"){
        if(auto*l=std::get_if<std::string>(&left)){if(auto*r=std::get_if<std::string>(&right))return *l+*r;}
        if(auto value=checked_integer([](auto l,auto r,auto&out){if((r>0&&l>std::numeric_limits<std::int64_t>::max()-r)||(r<0&&l<std::numeric_limits<std::int64_t>::min()-r))return false;out=l+r;return true;}))return value;
    }else if(op=="-"){
        if(auto value=checked_integer([](auto l,auto r,auto&out){if((r<0&&l>std::numeric_limits<std::int64_t>::max()+r)||(r>0&&l<std::numeric_limits<std::int64_t>::min()+r))return false;out=l-r;return true;}))return value;
    }else if(op=="*"){
        if(auto value=checked_integer([](auto l,auto r,auto&out){if(l==0||r==0){out=0;return true;}if((l==-1&&r==std::numeric_limits<std::int64_t>::min())||(r==-1&&l==std::numeric_limits<std::int64_t>::min()))return false;if(l>0?(r>0?l>std::numeric_limits<std::int64_t>::max()/r:r<std::numeric_limits<std::int64_t>::min()/l):(r>0?l<std::numeric_limits<std::int64_t>::min()/r:l!=0&&r<std::numeric_limits<std::int64_t>::max()/l))return false;out=l*r;return true;}))return value;
    }else if(op=="%"){
        if(auto*l=integer(left)){if(auto*r=integer(right);r&&*r!=0&&!(*l==std::numeric_limits<std::int64_t>::min()&&*r==-1))return *l%*r;}
    }else if(op=="/"){
        auto l=number(left),r=number(right);if(l&&r&&*r!=0.0)return *l/ *r;
    }
    auto compare=[&](auto predicate)->std::optional<bytecode::Constant>{
        if(auto l=number(left),r=number(right);l&&r)return bytecode::Constant{predicate(*l,*r)};
        if(auto*l=std::get_if<std::string>(&left)){if(auto*r=std::get_if<std::string>(&right))return bytecode::Constant{predicate(*l,*r)};}
        if(auto*l=std::get_if<bool>(&left)){if(auto*r=std::get_if<bool>(&right))return bytecode::Constant{predicate(*l,*r)};}
        return std::nullopt;
    };
    if(op=="==")return compare(std::equal_to<>{});
    if(op=="!=")return compare(std::not_equal_to<>{});
    if(op=="<")return compare(std::less<>{});
    if(op==">")return compare(std::greater<>{});
    if(op=="<="||op=="=<")return compare(std::less_equal<>{});
    if(op==">="||op=="=>")return compare(std::greater_equal<>{});
    if(op=="and"){if(auto*l=std::get_if<bool>(&left))if(auto*r=std::get_if<bool>(&right))return *l&&*r;}
    if(op=="or"){if(auto*l=std::get_if<bool>(&left))if(auto*r=std::get_if<bool>(&right))return *l||*r;}
    if((std::holds_alternative<double>(left)||std::holds_alternative<double>(right))&&(op=="+"||op=="-"||op=="*")){
        auto l=number(left),r=number(right);if(l&&r){if(op=="+")return *l+*r;if(op=="-")return *l-*r;return *l* *r;}
    }
    return std::nullopt;
}

void optimize_expression(ExprPtr&expression,ConstantEnvironment&constants){
    if(!expression)return;
    if(auto*name=dynamic_cast<NameExpr*>(expression.get())){auto found=constants.find(name->name);if(found!=constants.end()){auto replacement=std::make_unique<LiteralExpr>();replacement->value=found->second;replacement->inferred=expression->inferred;expression=std::move(replacement);}return;}
    if(auto*binary=dynamic_cast<BinaryExpr*>(expression.get())){optimize_expression(binary->left,constants);optimize_expression(binary->right,constants);auto*left=dynamic_cast<LiteralExpr*>(binary->left.get());auto*right=dynamic_cast<LiteralExpr*>(binary->right.get());if(left&&right)if(auto folded=fold_binary(binary->op,left->value,right->value)){auto replacement=std::make_unique<LiteralExpr>();replacement->value=std::move(*folded);replacement->inferred=expression->inferred;expression=std::move(replacement);}return;}
    auto optimize_many=[&](std::vector<ExprPtr>&values){for(auto&value:values)optimize_expression(value,constants);};
    if(auto*x=dynamic_cast<CallExpr*>(expression.get()))optimize_many(x->arguments);
    else if(auto*x=dynamic_cast<MethodCallExpr*>(expression.get())){optimize_expression(x->receiver,constants);optimize_many(x->arguments);}
    else if(auto*x=dynamic_cast<InitListExpr*>(expression.get()))optimize_many(x->arguments);
    else if(auto*x=dynamic_cast<ArrayLiteralExpr*>(expression.get()))optimize_many(x->values);
    else if(auto*x=dynamic_cast<IndexExpr*>(expression.get())){optimize_expression(x->value,constants);optimize_expression(x->index,constants);}
    else if(auto*x=dynamic_cast<SizeExpr*>(expression.get()))optimize_expression(x->value,constants);
    else if(auto*x=dynamic_cast<MemberExpr*>(expression.get()))optimize_expression(x->value,constants);
}

void optimize_target(ExprPtr&target,ConstantEnvironment&constants){
    if(auto*member=dynamic_cast<MemberExpr*>(target.get()))optimize_expression(member->value,constants);
    else if(auto*index=dynamic_cast<IndexExpr*>(target.get())){optimize_expression(index->value,constants);optimize_expression(index->index,constants);}
}

void optimize_statements(std::vector<StmtPtr>&body,ConstantEnvironment&constants){
    for(auto&statement:body){
        if(auto*x=dynamic_cast<VariableStmt*>(statement.get())){optimize_expression(x->initializer,constants);if(x->constant)if(auto*literal=dynamic_cast<LiteralExpr*>(x->initializer.get()))constants[x->name]=literal->value;}
        else if(auto*x=dynamic_cast<FreeStmt*>(statement.get()))constants.erase(x->name);
        else if(auto*x=dynamic_cast<AssignStmt*>(statement.get())){optimize_target(x->target,constants);optimize_expression(x->value,constants);if(auto*name=dynamic_cast<NameExpr*>(x->target.get()))constants.erase(name->name);}
        else if(auto*x=dynamic_cast<ReturnStmt*>(statement.get()))optimize_expression(x->value,constants);
        else if(auto*x=dynamic_cast<ExprStmt*>(statement.get()))optimize_expression(x->value,constants);
        else if(auto*x=dynamic_cast<IfStmt*>(statement.get())){optimize_expression(x->condition,constants);auto then_constants=constants,else_constants=constants;optimize_statements(x->then_body,then_constants);optimize_statements(x->else_body,else_constants);}
        else if(auto*x=dynamic_cast<WhileStmt*>(statement.get())){optimize_expression(x->condition,constants);auto inner=constants;optimize_statements(x->body,inner);}
        else if(auto*x=dynamic_cast<LoopStmt*>(statement.get())){auto inner=constants;optimize_statements(x->body,inner);}
        else if(auto*x=dynamic_cast<SwitchStmt*>(statement.get())){optimize_expression(x->value,constants);for(auto&item:x->cases){auto inner=constants;optimize_expression(item.value,inner);optimize_statements(item.body,inner);}auto inner=constants;optimize_statements(x->default_body,inner);}
    }
}

bool expression_is_pure(const Expr&expression){
    if(dynamic_cast<const LiteralExpr*>(&expression)||dynamic_cast<const NameExpr*>(&expression))return true;
    if(auto*x=dynamic_cast<const BinaryExpr*>(&expression))return expression_is_pure(*x->left)&&expression_is_pure(*x->right);
    if(auto*x=dynamic_cast<const ArrayLiteralExpr*>(&expression))return std::all_of(x->values.begin(),x->values.end(),[](const auto&value){return expression_is_pure(*value);});
    return false;
}

bool body_terminates(const std::vector<StmtPtr>&body){
    if(body.empty())return false;
    const auto&statement=*body.back();
    if(dynamic_cast<const ReturnStmt*>(&statement)||dynamic_cast<const BreakStmt*>(&statement)||dynamic_cast<const ContinueStmt*>(&statement))return true;
    if(auto*branch=dynamic_cast<const IfStmt*>(&statement))return !branch->else_body.empty()&&body_terminates(branch->then_body)&&body_terminates(branch->else_body);
    return false;
}

void simplify_control_flow(std::vector<StmtPtr>&body){
    std::vector<StmtPtr>result;
    for(auto&statement:body){
        if(auto*branch=dynamic_cast<IfStmt*>(statement.get())){
            simplify_control_flow(branch->then_body);simplify_control_flow(branch->else_body);
            if(auto*literal=dynamic_cast<LiteralExpr*>(branch->condition.get()))if(auto*condition=std::get_if<bool>(&literal->value)){
                auto&selected=*condition?branch->then_body:branch->else_body;
                for(auto&selected_statement:selected){result.push_back(std::move(selected_statement));if(body_terminates(result))break;}
                if(body_terminates(result))break;
                continue;
            }
        }else if(auto*loop=dynamic_cast<WhileStmt*>(statement.get())){
            simplify_control_flow(loop->body);
            if(auto*literal=dynamic_cast<LiteralExpr*>(loop->condition.get()))if(auto*condition=std::get_if<bool>(&literal->value);condition&&!*condition)continue;
        }else if(auto*loop=dynamic_cast<LoopStmt*>(statement.get()))simplify_control_flow(loop->body);
        else if(auto*selection=dynamic_cast<SwitchStmt*>(statement.get())){for(auto&item:selection->cases)simplify_control_flow(item.body);simplify_control_flow(selection->default_body);}
        result.push_back(std::move(statement));
        if(body_terminates(result))break;
    }
    body=std::move(result);
}

void collect_reads(const Expr*expression,std::unordered_set<std::string>&reads){
    if(!expression)return;
    if(auto*name=dynamic_cast<const NameExpr*>(expression)){reads.insert(name->name);return;}
    if(auto*x=dynamic_cast<const BinaryExpr*>(expression)){collect_reads(x->left.get(),reads);collect_reads(x->right.get(),reads);}
    else if(auto*x=dynamic_cast<const CallExpr*>(expression))for(const auto&argument:x->arguments)collect_reads(argument.get(),reads);
    else if(auto*x=dynamic_cast<const MethodCallExpr*>(expression)){collect_reads(x->receiver.get(),reads);for(const auto&argument:x->arguments)collect_reads(argument.get(),reads);}
    else if(auto*x=dynamic_cast<const InitListExpr*>(expression))for(const auto&argument:x->arguments)collect_reads(argument.get(),reads);
    else if(auto*x=dynamic_cast<const ArrayLiteralExpr*>(expression))for(const auto&value:x->values)collect_reads(value.get(),reads);
    else if(auto*x=dynamic_cast<const IndexExpr*>(expression)){collect_reads(x->value.get(),reads);collect_reads(x->index.get(),reads);}
    else if(auto*x=dynamic_cast<const SizeExpr*>(expression))collect_reads(x->value.get(),reads);
    else if(auto*x=dynamic_cast<const MemberExpr*>(expression))collect_reads(x->value.get(),reads);
}

void collect_reads(const std::vector<StmtPtr>&body,std::unordered_set<std::string>&reads){
    for(const auto&statement:body){
        if(auto*x=dynamic_cast<const VariableStmt*>(statement.get()))collect_reads(x->initializer.get(),reads);
        else if(auto*x=dynamic_cast<const FreeStmt*>(statement.get()))reads.insert(x->name);
        else if(auto*x=dynamic_cast<const AssignStmt*>(statement.get())){if(!dynamic_cast<const NameExpr*>(x->target.get()))collect_reads(x->target.get(),reads);collect_reads(x->value.get(),reads);}
        else if(auto*x=dynamic_cast<const ReturnStmt*>(statement.get()))collect_reads(x->value.get(),reads);
        else if(auto*x=dynamic_cast<const ExprStmt*>(statement.get()))collect_reads(x->value.get(),reads);
        else if(auto*x=dynamic_cast<const IfStmt*>(statement.get())){collect_reads(x->condition.get(),reads);collect_reads(x->then_body,reads);collect_reads(x->else_body,reads);}
        else if(auto*x=dynamic_cast<const WhileStmt*>(statement.get())){collect_reads(x->condition.get(),reads);collect_reads(x->body,reads);}
        else if(auto*x=dynamic_cast<const LoopStmt*>(statement.get()))collect_reads(x->body,reads);
        else if(auto*x=dynamic_cast<const SwitchStmt*>(statement.get())){collect_reads(x->value.get(),reads);for(const auto&item:x->cases){collect_reads(item.value.get(),reads);collect_reads(item.body,reads);}collect_reads(x->default_body,reads);}
    }
}

void eliminate_unused_variables(std::vector<StmtPtr>&body,const std::unordered_set<std::string>&reads){
    std::vector<StmtPtr>result;
    for(auto&statement:body){
        if(auto*x=dynamic_cast<IfStmt*>(statement.get())){eliminate_unused_variables(x->then_body,reads);eliminate_unused_variables(x->else_body,reads);}
        else if(auto*x=dynamic_cast<WhileStmt*>(statement.get()))eliminate_unused_variables(x->body,reads);
        else if(auto*x=dynamic_cast<LoopStmt*>(statement.get()))eliminate_unused_variables(x->body,reads);
        else if(auto*x=dynamic_cast<SwitchStmt*>(statement.get())){for(auto&item:x->cases)eliminate_unused_variables(item.body,reads);eliminate_unused_variables(x->default_body,reads);}
        if(auto*variable=dynamic_cast<VariableStmt*>(statement.get());variable&&!reads.contains(variable->name)){
            if(variable->initializer&&!expression_is_pure(*variable->initializer)){auto effect=std::make_unique<ExprStmt>();effect->value=std::move(variable->initializer);result.push_back(std::move(effect));}
            continue;
        }
        if(auto*assignment=dynamic_cast<AssignStmt*>(statement.get()))if(auto*name=dynamic_cast<NameExpr*>(assignment->target.get());name&&!reads.contains(name->name)){
            if(!expression_is_pure(*assignment->value)){auto effect=std::make_unique<ExprStmt>();effect->value=std::move(assignment->value);result.push_back(std::move(effect));}
            continue;
        }
        result.push_back(std::move(statement));
    }
    body=std::move(result);
}

void eliminate_dead_code(std::vector<StmtPtr>&body){
    simplify_control_flow(body);
    const auto statement_count=[](const std::vector<StmtPtr>&root){std::size_t count{};std::function<void(const std::vector<StmtPtr>&)>visit=[&](const auto&items){count+=items.size();for(const auto&item:items){if(auto*x=dynamic_cast<const IfStmt*>(item.get())){visit(x->then_body);visit(x->else_body);}else if(auto*x=dynamic_cast<const WhileStmt*>(item.get()))visit(x->body);else if(auto*x=dynamic_cast<const LoopStmt*>(item.get()))visit(x->body);else if(auto*x=dynamic_cast<const SwitchStmt*>(item.get())){for(const auto&entry:x->cases)visit(entry.body);visit(x->default_body);}}};visit(root);return count;};
    for(;;){const auto before=statement_count(body);std::unordered_set<std::string>reads;collect_reads(body,reads);eliminate_unused_variables(body,reads);if(statement_count(body)==before)break;}
}
}

void Optimizer::optimize(ModuleAst&module){
    ConstantEnvironment empty;
    for(auto&space:module.spaces){for(auto&member:space.members)optimize_expression(member.initializer,empty);for(auto&method:space.methods){ConstantEnvironment constants;optimize_statements(method.body,constants);eliminate_dead_code(method.body);}}
    for(auto&function:module.functions){ConstantEnvironment constants;optimize_statements(function.body,constants);eliminate_dead_code(function.body);}
}

bytecode::Program Compiler::compile(ModuleAst& module,bool executable){bytecode::Program out;
    std::unordered_map<std::string,SpaceAst*> spaces;std::unordered_map<std::string,std::uint32_t> static_slots;std::uint32_t next_static_slot{};for(auto&space:module.spaces){spaces.emplace(space.name,&space);for(auto&member:space.members)if(member.visibility==Visibility::static_access)static_slots.emplace(space.name+"."+member.name,next_static_slot++);}
    std::function<std::vector<SpaceMember*>(SpaceAst&)> physical_members=[&](SpaceAst&space){std::vector<SpaceMember*>result;if(!space.base_name.empty())result=physical_members(*spaces.at(space.base_name));for(auto&member:space.members)if(member.visibility!=Visibility::static_access)result.push_back(&member);return result;};
    std::unordered_set<std::string>called_symbols,called_names;
    std::function<void(const Expr*)>find_calls=[&](const Expr*expression){if(!expression)return;if(auto*x=dynamic_cast<const CallExpr*>(expression)){if(!x->resolved_symbol.empty())called_symbols.insert(x->resolved_symbol);else called_names.insert(x->name);for(const auto&argument:x->arguments)find_calls(argument.get());}else if(auto*x=dynamic_cast<const MethodCallExpr*>(expression)){if(x->resolved_symbol!="$array.size")called_symbols.insert(x->resolved_symbol);find_calls(x->receiver.get());for(const auto&argument:x->arguments)find_calls(argument.get());}else if(auto*x=dynamic_cast<const InitListExpr*>(expression)){called_symbols.insert(x->resolved_symbol);for(const auto&argument:x->arguments)find_calls(argument.get());}else if(auto*x=dynamic_cast<const BinaryExpr*>(expression)){find_calls(x->left.get());find_calls(x->right.get());}else if(auto*x=dynamic_cast<const ArrayLiteralExpr*>(expression))for(const auto&value:x->values)find_calls(value.get());else if(auto*x=dynamic_cast<const IndexExpr*>(expression)){find_calls(x->value.get());find_calls(x->index.get());}else if(auto*x=dynamic_cast<const SizeExpr*>(expression))find_calls(x->value.get());else if(auto*x=dynamic_cast<const MemberExpr*>(expression))find_calls(x->value.get());};
    std::function<void(const std::vector<StmtPtr>&)>find_statement_calls=[&](const auto&body){for(const auto&statement:body){if(auto*x=dynamic_cast<const VariableStmt*>(statement.get()))find_calls(x->initializer.get());else if(auto*x=dynamic_cast<const AssignStmt*>(statement.get())){find_calls(x->target.get());find_calls(x->value.get());}else if(auto*x=dynamic_cast<const ReturnStmt*>(statement.get()))find_calls(x->value.get());else if(auto*x=dynamic_cast<const ThrowStmt*>(statement.get()))find_calls(x->value.get());else if(auto*x=dynamic_cast<const ExprStmt*>(statement.get()))find_calls(x->value.get());else if(auto*x=dynamic_cast<const IfStmt*>(statement.get())){find_calls(x->condition.get());find_statement_calls(x->then_body);find_statement_calls(x->else_body);}else if(auto*x=dynamic_cast<const WhileStmt*>(statement.get())){find_calls(x->condition.get());find_statement_calls(x->body);}else if(auto*x=dynamic_cast<const LoopStmt*>(statement.get()))find_statement_calls(x->body);else if(auto*x=dynamic_cast<const TryStmt*>(statement.get())){find_statement_calls(x->body);find_statement_calls(x->catch_body);}else if(auto*x=dynamic_cast<const SwitchStmt*>(statement.get())){find_calls(x->value.get());for(const auto&item:x->cases){find_calls(item.value.get());find_statement_calls(item.body);}find_statement_calls(x->default_body);}}};
    for(const auto&function:module.functions)find_statement_calls(function.body);for(const auto&space:module.spaces){for(const auto&member:space.members)find_calls(member.initializer.get());for(const auto&method:space.methods)find_statement_calls(method.body);}
    auto retained=[&](FunctionAst&function){if(function.native_name.empty())return true;std::vector<Type>types;for(const auto&parameter:function.parameters)types.push_back(parameter.type);const auto symbol=function_symbol(function.name,types,function.result,function.owner,function.non_type_owner);return called_symbols.contains(symbol)||(function.owner.empty()&&called_names.contains(function.name));};
    std::vector<FunctionAst*> units;for(auto&function:module.functions)if(retained(function))units.push_back(&function);for(auto&space:module.spaces)for(auto&method:space.methods)if(retained(method))units.push_back(&method);if(units.empty())throw SourceError("module contains no functions");for(const auto*unit:units)if(!unit->external_library.empty()&&std::find(out.dependencies.begin(),out.dependencies.end(),unit->external_library)==out.dependencies.end())out.dependencies.push_back(unit->external_library);std::unordered_map<std::string,std::uint32_t> fn_index;for(std::uint32_t i=0;i<units.size();++i){auto&function=*units[i];std::vector<Type>types;for(const auto&parameter:function.parameters)types.push_back(parameter.type);auto symbol=function_symbol(function.name,types,function.result,function.owner,function.non_type_owner);if(!fn_index.emplace(symbol,i).second)throw SourceError("duplicate compiled symbol: "+symbol);if(function.owner.empty())fn_index.emplace(function.name,i);}out.entry_function=executable?fn_index.at("main"):0;
    for(auto*unit:units){auto&f=*unit;auto start=static_cast<std::uint32_t>(out.code.size());std::unordered_map<std::string,std::uint32_t> locals;const auto receives_self=!f.owner.empty()&&f.visibility!=Visibility::static_access&&!f.non_type_owner;if(receives_self)locals["self"]=static_cast<std::uint32_t>(locals.size());for(auto&p:f.parameters)locals[p.name]=static_cast<std::uint32_t>(locals.size());if(!f.external_library.empty()){std::vector<Type>parameter_types;for(const auto&parameter:f.parameters)parameter_types.push_back(parameter.type);auto symbol=function_symbol(f.name,parameter_types,f.result,f.owner,f.non_type_owner);auto dependency=std::find(out.dependencies.begin(),out.dependencies.end(),f.external_library);auto dependency_index=static_cast<std::uint32_t>(std::distance(out.dependencies.begin(),dependency));auto has_self=receives_self;out.strings.push_back(f.name);out.strings.push_back(symbol);out.functions.push_back({f.name,std::move(symbol),static_cast<std::uint32_t>(f.result),static_cast<std::uint32_t>(f.parameters.size()+(has_self?1:0)),static_cast<std::uint32_t>(locals.size()),0,start,0,(f.c_external?c_external_flag:external_flag)|dependency_index});continue;}if(!f.native_name.empty()){std::vector<Type>parameter_types;for(const auto&parameter:f.parameters)parameter_types.push_back(parameter.type);auto symbol=function_symbol(f.name,parameter_types,f.result,f.owner,f.non_type_owner);auto has_self=receives_self;out.strings.push_back(f.name);out.strings.push_back(symbol);out.functions.push_back({f.name,std::move(symbol),static_cast<std::uint32_t>(f.result),static_cast<std::uint32_t>(f.parameters.size()+(has_self?1:0)),static_cast<std::uint32_t>(locals.size()),16,start,0,native_flag|native_id(f.native_name)});continue;}
        std::function<void(Expr&)> expr=[&](Expr&e){
            if(auto*x=dynamic_cast<LiteralExpr*>(&e)){out.constants.push_back(x->value);out.code.push_back({bytecode::OpCode::constant,0,0,static_cast<std::uint32_t>(out.constants.size()-1)});return;}
            if(auto*x=dynamic_cast<NameExpr*>(&e)){out.code.push_back({bytecode::OpCode::LLCL,0,0,locals.at(x->name)});return;}
            if(dynamic_cast<ListExpr*>(&e)){out.code.push_back({bytecode::OpCode::make_array,0,0,0});return;}
            if(auto*x=dynamic_cast<CallExpr*>(&e)){
                if(x->constructs_space){
                    auto name=std::find(out.strings.begin(),out.strings.end(),x->name);std::uint32_t index;
                    if(name==out.strings.end()){index=static_cast<std::uint32_t>(out.strings.size());out.strings.push_back(x->name);}else index=static_cast<std::uint32_t>(std::distance(out.strings.begin(),name));
                    auto temporary=static_cast<std::uint32_t>(locals.size());locals["$object"+std::to_string(temporary)]=temporary;
                    out.code.push_back({bytecode::OpCode::new_object,0,0,index,x->member_count});out.code.push_back({bytecode::OpCode::SLCL,0,0,temporary});std::uint32_t member_index{};for(auto*member:physical_members(*spaces.at(x->name))){if(member->initializer){out.code.push_back({bytecode::OpCode::LLCL,0,0,temporary});expr(*member->initializer);out.code.push_back({bytecode::OpCode::store_member,0,0,member_index});out.code.push_back({bytecode::OpCode::pop});}++member_index;}out.code.push_back({bytecode::OpCode::LLCL,0,0,temporary});
                    for(auto&argument:x->arguments)expr(*argument);out.code.push_back({bytecode::OpCode::call,0,0,fn_index.at(x->resolved_symbol),static_cast<std::uint32_t>(x->arguments.size()+1)});out.code.push_back({bytecode::OpCode::pop});out.code.push_back({bytecode::OpCode::LLCL,0,0,temporary});return;
                }
                for(auto&a:x->arguments)expr(*a);out.code.push_back({bytecode::OpCode::call,0,0,fn_index.at(x->resolved_symbol.empty()?x->name:x->resolved_symbol),static_cast<std::uint32_t>(x->arguments.size())});return;
            }
            if(auto*x=dynamic_cast<InitListExpr*>(&e)){auto name=std::find(out.strings.begin(),out.strings.end(),x->space_name);std::uint32_t index;if(name==out.strings.end()){index=static_cast<std::uint32_t>(out.strings.size());out.strings.push_back(x->space_name);}else index=static_cast<std::uint32_t>(std::distance(out.strings.begin(),name));auto temporary=static_cast<std::uint32_t>(locals.size());locals["$object"+std::to_string(temporary)]=temporary;out.code.push_back({bytecode::OpCode::new_object,0,0,index,x->member_count});out.code.push_back({bytecode::OpCode::SLCL,0,0,temporary});std::uint32_t member_index{};for(auto*member:physical_members(*spaces.at(x->space_name))){if(member->initializer){out.code.push_back({bytecode::OpCode::LLCL,0,0,temporary});expr(*member->initializer);out.code.push_back({bytecode::OpCode::store_member,0,0,member_index});out.code.push_back({bytecode::OpCode::pop});}++member_index;}out.code.push_back({bytecode::OpCode::LLCL,0,0,temporary});for(auto&argument:x->arguments)expr(*argument);out.code.push_back({bytecode::OpCode::call,0,0,fn_index.at(x->resolved_symbol),static_cast<std::uint32_t>(x->arguments.size()+1)});out.code.push_back({bytecode::OpCode::pop});out.code.push_back({bytecode::OpCode::LLCL,0,0,temporary});return;}
            if(auto*x=dynamic_cast<MethodCallExpr*>(&e)){if(x->resolved_symbol=="$array.size"){expr(*x->receiver);out.code.push_back({bytecode::OpCode::array_size});return;}if(x->resolved_symbol=="$list.new"){expr(*x->receiver);expr(*x->arguments.front());out.code.push_back({bytecode::OpCode::list_new});return;}if(x->resolved_symbol=="$list.delete"){expr(*x->receiver);expr(*x->arguments.front());out.code.push_back({bytecode::OpCode::list_delete});return;}if(!x->static_call)expr(*x->receiver);for(auto&argument:x->arguments)expr(*argument);out.code.push_back({bytecode::OpCode::call,0,0,fn_index.at(x->resolved_symbol),static_cast<std::uint32_t>(x->arguments.size()+(x->static_call?0:1))});return;}
            if(auto*x=dynamic_cast<ArrayLiteralExpr*>(&e)){for(auto&value:x->values)expr(*value);out.code.push_back({bytecode::OpCode::make_array,0,0,static_cast<std::uint32_t>(x->values.size())});return;}
            if(auto*x=dynamic_cast<IndexExpr*>(&e)){expr(*x->value);expr(*x->index);out.code.push_back({bytecode::OpCode::load_index});return;}
            if(auto*x=dynamic_cast<SizeExpr*>(&e)){expr(*x->value);out.code.push_back({bytecode::OpCode::array_size});return;}
            if(auto*x=dynamic_cast<MemberExpr*>(&e)){if(x->static_member)out.code.push_back({bytecode::OpCode::load_static,0,0,x->member_index});else{expr(*x->value);out.code.push_back({bytecode::OpCode::load_member,0,0,x->member_index});}return;}
            auto*x=dynamic_cast<BinaryExpr*>(&e);if(x->op=="and"){expr(*x->left);auto branch=out.code.size();out.code.push_back({bytecode::OpCode::BR,0,0,static_cast<std::uint32_t>(branch+1)});expr(*x->right);auto end_jump=out.code.size();out.code.push_back({bytecode::OpCode::jump});out.code[branch].b=static_cast<std::uint32_t>(out.code.size());out.constants.emplace_back(false);out.code.push_back({bytecode::OpCode::constant,0,0,static_cast<std::uint32_t>(out.constants.size()-1)});out.code.push_back({bytecode::OpCode::nop});out.code[end_jump].a=static_cast<std::uint32_t>(out.code.size()-1);return;}if(x->op=="or"){expr(*x->left);auto branch=out.code.size();out.code.push_back({bytecode::OpCode::BR,0,0,static_cast<std::uint32_t>(branch+1)});out.constants.emplace_back(true);out.code.push_back({bytecode::OpCode::constant,0,0,static_cast<std::uint32_t>(out.constants.size()-1)});auto end_jump=out.code.size();out.code.push_back({bytecode::OpCode::jump});out.code[branch].b=static_cast<std::uint32_t>(out.code.size());expr(*x->right);out.code.push_back({bytecode::OpCode::nop});out.code[end_jump].a=static_cast<std::uint32_t>(out.code.size()-1);return;}expr(*x->left);expr(*x->right);if(x->op=="-"){out.code.push_back({bytecode::OpCode::negate});out.code.push_back({bytecode::OpCode::ADD});return;}static const std::unordered_map<std::string,bytecode::OpCode>ops{{"+",bytecode::OpCode::ADD},{"*",bytecode::OpCode::multiply},{"/",bytecode::OpCode::divide},{"%",bytecode::OpCode::modulo},{"==",bytecode::OpCode::equal},{"!=",bytecode::OpCode::not_equal},{"<",bytecode::OpCode::less},{">",bytecode::OpCode::greater},{"<=",bytecode::OpCode::less_equal},{"=<",bytecode::OpCode::less_equal},{">=",bytecode::OpCode::greater_equal},{"=>",bytecode::OpCode::greater_equal}};out.code.push_back({ops.at(x->op)});
        };
        struct Control { std::vector<std::size_t> breaks; std::optional<std::uint32_t> continue_target; };
        std::vector<Control> controls; std::function<void(std::vector<StmtPtr>&)> stmts;
        auto patch_breaks=[&](Control&control,std::uint32_t target){for(auto position:control.breaks)out.code[position].a=target;};
        const auto terminates=[](bytecode::OpCode opcode){return opcode==bytecode::OpCode::RET||opcode==bytecode::OpCode::throw_value||opcode==bytecode::OpCode::jump;};
        stmts=[&](std::vector<StmtPtr>&body){for(auto&s:body){
            if(auto*x=dynamic_cast<VariableStmt*>(s.get())){auto found=locals.find(x->name);auto slot=found==locals.end()?static_cast<std::uint32_t>(locals.size()):found->second;locals[x->name]=slot;if(x->initializer){expr(*x->initializer);out.code.push_back({bytecode::OpCode::SLCL,0,0,slot});}else if(x->type.is_list()){out.code.push_back({bytecode::OpCode::make_array,0,0,0});out.code.push_back({bytecode::OpCode::SLCL,0,0,slot});}else if(x->type.kind==TypeKind::array&&x->type.length){out.constants.emplace_back(std::monostate{});auto empty=static_cast<std::uint32_t>(out.constants.size()-1);for(std::uint32_t index=0;index<*x->type.length;++index)out.code.push_back({bytecode::OpCode::constant,0,0,empty});out.code.push_back({bytecode::OpCode::make_array,0,0,*x->type.length});out.code.push_back({bytecode::OpCode::SLCL,0,0,slot});}}
            else if(auto*x=dynamic_cast<FreeStmt*>(s.get()))out.code.push_back({bytecode::OpCode::free_local,0,0,locals.at(x->name)});
            else if(auto*x=dynamic_cast<AssignStmt*>(s.get())){
                if(auto*name=dynamic_cast<NameExpr*>(x->target.get())){expr(*x->value);out.code.push_back({bytecode::OpCode::SLCL,0,0,locals.at(name->name)});}
                else if(auto*member=dynamic_cast<MemberExpr*>(x->target.get())){if(member->static_member){expr(*x->value);out.code.push_back({bytecode::OpCode::store_static,0,0,member->member_index});}else{expr(*member->value);expr(*x->value);out.code.push_back({bytecode::OpCode::store_member,0,0,member->member_index});}out.code.push_back({bytecode::OpCode::pop});}
                else if(auto*index=dynamic_cast<IndexExpr*>(x->target.get())){expr(*index->value);expr(*index->index);expr(*x->value);out.code.push_back({bytecode::OpCode::store_index});out.code.push_back({bytecode::OpCode::pop});}
            }
            else if(auto*x=dynamic_cast<ReturnStmt*>(s.get())){if(x->value){expr(*x->value);out.code.push_back({bytecode::OpCode::RET,0,0,1});}else out.code.push_back({bytecode::OpCode::RET});}
            else if(auto*x=dynamic_cast<ThrowStmt*>(s.get())){expr(*x->value);out.code.push_back({bytecode::OpCode::throw_value});}
            else if(auto*x=dynamic_cast<TryStmt*>(s.get())){auto begin=out.code.size();out.code.push_back({bytecode::OpCode::try_begin});stmts(x->body);out.code.push_back({bytecode::OpCode::try_end});auto finish=out.code.size();out.code.push_back({bytecode::OpCode::jump});out.code[begin].a=static_cast<std::uint32_t>(out.code.size());stmts(x->catch_body);out.code.push_back({bytecode::OpCode::nop});out.code[finish].a=static_cast<std::uint32_t>(out.code.size()-1);}
            else if(auto*x=dynamic_cast<ExprStmt*>(s.get())){expr(*x->value);out.code.push_back({bytecode::OpCode::pop});}
            else if(auto*x=dynamic_cast<IfStmt*>(s.get())){expr(*x->condition);auto branch=out.code.size();out.code.push_back({bytecode::OpCode::BR,0,0,static_cast<std::uint32_t>(branch+1)});stmts(x->then_body);std::optional<std::size_t>je;if(out.code.empty()||!terminates(out.code.back().opcode)){je=out.code.size();out.code.push_back({bytecode::OpCode::jump});}out.code[branch].b=static_cast<std::uint32_t>(out.code.size());stmts(x->else_body);out.code.push_back({bytecode::OpCode::nop});if(je)out.code[*je].a=static_cast<std::uint32_t>(out.code.size()-1);}
            else if(auto*x=dynamic_cast<WhileStmt*>(s.get())){auto begin=static_cast<std::uint32_t>(out.code.size());expr(*x->condition);auto branch=out.code.size();out.code.push_back({bytecode::OpCode::BR,0,0,static_cast<std::uint32_t>(branch+1)});controls.push_back({{},begin});stmts(x->body);if(out.code.empty()||!terminates(out.code.back().opcode))out.code.push_back({bytecode::OpCode::jump,0,0,begin});out.code.push_back({bytecode::OpCode::nop});auto target=static_cast<std::uint32_t>(out.code.size()-1);out.code[branch].b=target;patch_breaks(controls.back(),target);controls.pop_back();}
            else if(auto*x=dynamic_cast<LoopStmt*>(s.get())){auto begin=static_cast<std::uint32_t>(out.code.size());controls.push_back({{},begin});stmts(x->body);if(out.code.empty()||!terminates(out.code.back().opcode))out.code.push_back({bytecode::OpCode::jump,0,0,begin});out.code.push_back({bytecode::OpCode::nop});auto target=static_cast<std::uint32_t>(out.code.size()-1);patch_breaks(controls.back(),target);controls.pop_back();}
            else if(dynamic_cast<BreakStmt*>(s.get())){auto position=out.code.size();out.code.push_back({bytecode::OpCode::jump});controls.back().breaks.push_back(position);}
            else if(dynamic_cast<ContinueStmt*>(s.get())){auto it=std::find_if(controls.rbegin(),controls.rend(),[](const Control&c){return c.continue_target.has_value();});out.code.push_back({bytecode::OpCode::jump,0,0,it->continue_target.value()});}
            else if(auto*x=dynamic_cast<SwitchStmt*>(s.get())){auto slot=static_cast<std::uint32_t>(locals.size());locals["$switch"+std::to_string(slot)]=slot;expr(*x->value);out.code.push_back({bytecode::OpCode::SLCL,0,0,slot});controls.push_back({{},std::nullopt});std::vector<std::size_t>end_jumps;for(auto&item:x->cases){out.code.push_back({bytecode::OpCode::LLCL,0,0,slot});expr(*item.value);out.code.push_back({bytecode::OpCode::equal});auto branch=out.code.size();out.code.push_back({bytecode::OpCode::BR,0,0,static_cast<std::uint32_t>(branch+1)});stmts(item.body);if(out.code.empty()||!terminates(out.code.back().opcode)){end_jumps.push_back(out.code.size());out.code.push_back({bytecode::OpCode::jump});}out.code[branch].b=static_cast<std::uint32_t>(out.code.size());}stmts(x->default_body);out.code.push_back({bytecode::OpCode::nop});auto target=static_cast<std::uint32_t>(out.code.size()-1);for(auto position:end_jumps)out.code[position].a=target;patch_breaks(controls.back(),target);controls.pop_back();}
        }};if(f.name=="main"&&f.owner.empty())for(auto&space:module.spaces)for(auto&member:space.members)if(member.visibility==Visibility::static_access&&member.initializer){expr(*member.initializer);out.code.push_back({bytecode::OpCode::store_static,0,0,static_slots.at(space.name+"."+member.name)});out.code.push_back({bytecode::OpCode::pop});}stmts(f.body);if(f.result==Type::void_type&&(out.code.size()==start||out.code.back().opcode!=bytecode::OpCode::RET))out.code.push_back({bytecode::OpCode::RET});std::vector<Type>parameter_types;for(const auto&p:f.parameters)parameter_types.push_back(p.type);auto symbol=function_symbol(f.name,parameter_types,f.result,f.owner,f.non_type_owner);out.strings.push_back(f.name);out.strings.push_back(symbol);auto has_self=receives_self;out.functions.push_back({f.name,std::move(symbol),static_cast<std::uint32_t>(f.result),static_cast<std::uint32_t>(f.parameters.size()+(has_self?1:0)),static_cast<std::uint32_t>(locals.size()),64,start,static_cast<std::uint32_t>(out.code.size()-start),has_self?1u:0u});}
    return out;}

static double number(const Value&v){if(auto*i=std::get_if<std::int64_t>(&v))return static_cast<double>(*i);if(auto*f=std::get_if<double>(&v))return *f;throw SourceError("numeric value required");}
namespace {
template<class T>T c_argument(const Value&value);
template<>std::int64_t c_argument<std::int64_t>(const Value&value){return std::get<std::int64_t>(value);}
template<>std::uint8_t c_argument<std::uint8_t>(const Value&value){auto raw=std::get<std::int64_t>(value);if(raw<0||raw>255)throw SourceError("C extension byte argument is out of range");return static_cast<std::uint8_t>(raw);}
template<>double c_argument<double>(const Value&value){return number(value);}
template<>bool c_argument<bool>(const Value&value){return std::get<bool>(value);}
template<>const char* c_argument<const char*>(const Value&value){return std::get<std::string>(value).c_str();}
template<class R>Value c_result(R result){if constexpr(std::is_same_v<R,std::uint8_t>)return static_cast<std::int64_t>(result);else if constexpr(std::is_same_v<R,const char*>){if(!result)throw SourceError("C extension returned a null string");return std::string(result);}else return Value{result};}
template<class R>struct CCallResult{bool crashed{};R value{};};template<>struct CCallResult<void>{bool crashed{};};
#ifndef _WIN32
thread_local sigjmp_buf c_ffi_jump;
void c_ffi_signal_handler(int){siglongjmp(c_ffi_jump,1);}
#endif
template<class R,class...Args>CCallResult<R> guarded_c_call(void*pointer,Args...arguments){auto function=reinterpret_cast<R(*)(Args...)>(pointer);CCallResult<R> result;
#if defined(_WIN32) && defined(_MSC_VER)
    __try{if constexpr(std::is_void_v<R>)function(arguments...);else result.value=function(arguments...);}__except(EXCEPTION_EXECUTE_HANDLER){result.crashed=true;}
#else
    struct sigaction action{},old_segv{},old_bus{},old_ill{},old_fpe{};action.sa_handler=c_ffi_signal_handler;sigemptyset(&action.sa_mask);sigaction(SIGSEGV,&action,&old_segv);sigaction(SIGBUS,&action,&old_bus);sigaction(SIGILL,&action,&old_ill);sigaction(SIGFPE,&action,&old_fpe);if(sigsetjmp(c_ffi_jump,1)==0){if constexpr(std::is_void_v<R>)function(arguments...);else result.value=function(arguments...);}else result.crashed=true;sigaction(SIGSEGV,&old_segv,nullptr);sigaction(SIGBUS,&old_bus,nullptr);sigaction(SIGILL,&old_ill,nullptr);sigaction(SIGFPE,&old_fpe,nullptr);
#endif
    return result;
}
template<class R,class...Args,std::size_t...I>Value call_c_pointer(void*pointer,const std::vector<Value>&values,std::index_sequence<I...>){auto result=guarded_c_call<R,Args...>(pointer,c_argument<Args>(values[I])...);if(result.crashed)throw SourceError("C extension crashed during FFI call");if constexpr(std::is_void_v<R>)return std::monostate{};else return c_result(result.value);}
template<class R,class...Args>Value select_c_arguments(void*pointer,const std::vector<Value>&values,const std::string&codes){if constexpr(sizeof...(Args)>=4){if(sizeof...(Args)!=values.size())throw SourceError("C extensions support at most four parameters");return call_c_pointer<R,Args...>(pointer,values,std::index_sequence_for<Args...>{});}else{if(sizeof...(Args)==values.size())return call_c_pointer<R,Args...>(pointer,values,std::index_sequence_for<Args...>{});switch(codes.at(sizeof...(Args))){case'i':return select_c_arguments<R,Args...,std::int64_t>(pointer,values,codes);case'y':return select_c_arguments<R,Args...,std::uint8_t>(pointer,values,codes);case'f':return select_c_arguments<R,Args...,double>(pointer,values,codes);case'b':return select_c_arguments<R,Args...,bool>(pointer,values,codes);case's':return select_c_arguments<R,Args...,const char*>(pointer,values,codes);default:throw SourceError("unsupported C extension parameter type code");}}}
}
VirtualMachine::VirtualMachine(bytecode::Program p):program_(std::move(p)){}
VirtualMachine::VirtualMachine(bytecode::Program p,const std::filesystem::path&library_directory):program_(std::move(p)){
    auto static_count=[](const bytecode::Program&program){std::uint32_t count{};for(const auto&instruction:program.code)if(instruction.opcode==bytecode::OpCode::load_static||instruction.opcode==bytecode::OpCode::store_static)count=std::max(count,instruction.a+1);return count;};
    std::unordered_map<std::string,int>states;std::vector<bytecode::Program>libraries;
    std::function<void(const std::filesystem::path&)>load=[&](const std::filesystem::path&path){auto absolute=std::filesystem::weakly_canonical(path);auto key=absolute.generic_string();if(auto found=states.find(key);found!=states.end()){if(found->second==1)throw SourceError("circular binary dependency: "+key);return;}states[key]=1;if(!std::filesystem::is_regular_file(absolute))throw SourceError("missing library dependency: "+absolute.string());auto library=bytecode::read_file(absolute);for(const auto&dependency:library.dependencies)load(absolute.parent_path()/dependency);libraries.push_back(std::move(library));states[key]=2;};
    c_libraries_.resize(program_.dependencies.size());for(std::size_t index=0;index<program_.dependencies.size();++index){const auto&dependency=program_.dependencies[index];auto path=library_directory/dependency;auto extension=path.extension().string();std::transform(extension.begin(),extension.end(),extension.begin(),[](unsigned char value){return static_cast<char>(std::tolower(value));});if(extension==".dll"||extension==".so"){
#ifdef _WIN32
        auto handle=LoadLibraryW(std::filesystem::absolute(path).c_str());if(!handle)throw SourceError("cannot load C extension DLL: "+path.string());c_libraries_[index]=handle;
#else
        auto handle=dlopen(std::filesystem::absolute(path).c_str(),RTLD_NOW|RTLD_LOCAL);if(!handle)throw SourceError(std::string("cannot load C extension shared object: ")+(dlerror()?dlerror():path.c_str()));c_libraries_[index]=handle;
#endif
    }else load(path);}
    for(auto&library:libraries){const auto string_offset=static_cast<std::uint32_t>(program_.strings.size()),constant_offset=static_cast<std::uint32_t>(program_.constants.size()),function_offset=static_cast<std::uint32_t>(program_.functions.size()),code_offset=static_cast<std::uint32_t>(program_.code.size()),static_offset=static_count(program_);program_.strings.insert(program_.strings.end(),library.strings.begin(),library.strings.end());program_.constants.insert(program_.constants.end(),library.constants.begin(),library.constants.end());for(auto function:library.functions){if(function.code_count)function.code_offset+=code_offset;program_.functions.push_back(std::move(function));}for(auto instruction:library.code){switch(instruction.opcode){case bytecode::OpCode::constant:instruction.a+=constant_offset;break;case bytecode::OpCode::call:instruction.a+=function_offset;break;case bytecode::OpCode::jump:case bytecode::OpCode::try_begin:instruction.a+=code_offset;break;case bytecode::OpCode::BR:instruction.a+=code_offset;instruction.b+=code_offset;break;case bytecode::OpCode::new_object:instruction.a+=string_offset;break;case bytecode::OpCode::load_static:case bytecode::OpCode::store_static:instruction.a+=static_offset;break;default:break;}program_.code.push_back(instruction);}}
    std::unordered_map<std::string,std::vector<std::uint32_t>>definitions;for(std::uint32_t index=0;index<program_.functions.size();++index)if((program_.functions[index].flags&external_flag)==0)definitions[program_.functions[index].symbol].push_back(index);for(auto&instruction:program_.code)if(instruction.opcode==bytecode::OpCode::call){auto&target=program_.functions.at(instruction.a);if((target.flags&external_flag)==0)continue;auto found=definitions.find(target.symbol);if(found==definitions.end())throw SourceError("unresolved external symbol: "+target.symbol);if(found->second.size()!=1)throw SourceError("ambiguous external symbol: "+target.symbol);instruction.a=found->second.front();}
}
VirtualMachine::~VirtualMachine(){for(auto handle:c_libraries_)if(handle){
#ifdef _WIN32
    FreeLibrary(static_cast<HMODULE>(handle));
#else
    dlclose(handle);
#endif
}}
Value VirtualMachine::call(std::string_view name,const std::vector<Value>&args){for(std::uint32_t i=0;i<program_.functions.size();++i)if(program_.functions[i].name==name)return execute(i,args);throw SourceError("unknown function");}
Value VirtualMachine::execute_c(const bytecode::Function&function,const std::vector<Value>&args){auto dependency=function.flags&0x1fffffffu;if(dependency>=c_libraries_.size()||!c_libraries_[dependency])throw SourceError("C extension library is not loaded: "+function.name);void*pointer{};
#ifdef _WIN32
    pointer=reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(c_libraries_[dependency]),function.name.c_str()));
#else
    pointer=dlsym(c_libraries_[dependency],function.name.c_str());
#endif
    if(!pointer)throw SourceError("C extension function is not exported: "+function.name);auto marker=function.symbol.rfind("_F"+function.name);if(marker==std::string::npos)throw SourceError("invalid C extension symbol: "+function.symbol);auto codes=function.symbol.substr(marker+2+function.name.size());if(codes.size()<args.size()+1)throw SourceError("invalid C extension signature: "+function.symbol);codes.resize(args.size());switch(static_cast<TypeKind>(function.return_type)){case TypeKind::integer:return select_c_arguments<std::int64_t>(pointer,args,codes);case TypeKind::byte:return select_c_arguments<std::uint8_t>(pointer,args,codes);case TypeKind::floating:return select_c_arguments<double>(pointer,args,codes);case TypeKind::boolean:return select_c_arguments<bool>(pointer,args,codes);case TypeKind::string:return select_c_arguments<const char*>(pointer,args,codes);case TypeKind::void_type:return select_c_arguments<void>(pointer,args,codes);default:throw SourceError("unsupported C extension return type: "+function.name);}}
Value VirtualMachine::execute_native(std::uint32_t id,const std::vector<Value>&args){
    const auto&name=native_names().at(id);auto object=[](const Value&value){auto result=std::get_if<std::shared_ptr<ObjectValue>>(&value);if(!result||!*result)throw SourceError("native function requires an object");return *result;};auto text=[&](const Value&value)->const std::string&{auto result=object(value);if(result->type_name!="string")throw SourceError("string object required");return result->native_state;};auto make_string=[](std::string value)->Value{auto result=std::make_shared<ObjectValue>();result->type_name="string";result->native_state=std::move(value);return result;};
    if(name=="Error.init"){auto self=object(args.at(0));self->members.at(0)=std::get<std::string>(args.at(1));return std::monostate{};}if(name=="string.init"){auto self=object(args.at(0));self->native_state=std::get<std::string>(args.at(1));return std::int64_t{0};}if(name=="string.size")return static_cast<std::int64_t>(text(args.at(0)).size());if(name=="string.index"){const auto&value=text(args.at(0));auto index=std::get<std::int64_t>(args.at(1));if(index<0||static_cast<std::size_t>(index)>=value.size())throw SourceError("string index out of bounds");return std::string(1,value[static_cast<std::size_t>(index)]);}if(name=="string.paste")return make_string(text(args.at(0))+text(args.at(1)));if(name=="string.int_str")return make_string(std::to_string(std::get<std::int64_t>(args.at(0))));
    auto file_path=[&](const Value&value){auto result=object(value);if(result->type_name!="file")throw SourceError("file object required");if(result->native_state.empty())throw SourceError("file is not initialized");return std::filesystem::path(result->native_state);};
    if(name=="file.init"){auto self=object(args.at(0));if(self->type_name!="file")throw SourceError("file object required");self->native_state=std::get<std::string>(args.at(1));std::ofstream stream(file_path(args.at(0)),std::ios::app);if(!stream)throw SourceError("cannot initialize file: "+self->native_state);return std::int64_t{0};}if(name=="file.read"){std::ifstream stream(file_path(args.at(0)),std::ios::binary);if(!stream)throw SourceError("cannot read file");return make_string(std::string(std::istreambuf_iterator<char>(stream),{}));}if(name=="file.write"||name=="file.overwrite"){const auto&value=text(args.at(1));std::ofstream stream(file_path(args.at(0)),std::ios::binary|(name=="file.write"?std::ios::app:std::ios::trunc));if(!stream)throw SourceError("cannot write file");stream.write(value.data(),static_cast<std::streamsize>(value.size()));return static_cast<std::int64_t>(value.size());}if(name=="file.size")return static_cast<std::int64_t>(std::filesystem::file_size(file_path(args.at(0))));if(name=="file.binary"){std::ifstream stream(file_path(args.at(0)),std::ios::binary);std::string value(std::istreambuf_iterator<char>(stream),{});return value.find('\0')!=std::string::npos;}if(name=="file.bread"){std::ifstream stream(file_path(args.at(0)),std::ios::binary);auto result=std::make_shared<ArrayValue>();for(char value;stream.get(value);)result->elements.emplace_back(static_cast<std::int64_t>(static_cast<unsigned char>(value)));return result;}if(name=="file.bwrite"||name=="file.boverwrite"){auto array=std::get<std::shared_ptr<ArrayValue>>(args.at(1));std::ofstream stream(file_path(args.at(0)),std::ios::binary|(name=="file.bwrite"?std::ios::app:std::ios::trunc));for(const auto&item:array->elements){auto value=std::get<std::int64_t>(item);if(value<0||value>255)throw SourceError("byte value out of range");stream.put(static_cast<char>(value));}return static_cast<std::int64_t>(array->elements.size());}
    if(name=="oiput.printf"){const auto&value=text(args.at(0));std::cout<<value;return static_cast<std::int64_t>(value.size());}if(name=="oiput.input"){std::cout<<text(args.at(0));std::string value;std::getline(std::cin,value);return make_string(std::move(value));}
    if(name=="cpp.abs")return std::abs(std::get<std::int64_t>(args.at(0)));if(name=="cpp.sqrt")return std::sqrt(number(args.at(0)));if(name=="cpp.pow")return std::pow(number(args.at(0)),number(args.at(1)));if(name=="cpp.min")return std::min(std::get<std::int64_t>(args.at(0)),std::get<std::int64_t>(args.at(1)));if(name=="cpp.max")return std::max(std::get<std::int64_t>(args.at(0)),std::get<std::int64_t>(args.at(1)));if(name=="cpp.to_string")return std::to_string(std::get<std::int64_t>(args.at(0)));if(name=="cpp.stoi")return std::stoll(std::get<std::string>(args.at(0)));if(name=="cpp.stod")return std::stod(std::get<std::string>(args.at(0)));if(name=="cpp.sin")return std::sin(number(args.at(0)));if(name=="cpp.cos")return std::cos(number(args.at(0)));
    if(name.starts_with("object.convert.")){auto split=name.rfind('.');auto target=name.substr(split+1);Value value=args.at(0);std::string string_value;if(auto*raw=std::get_if<std::string>(&value))string_value=*raw;else if(auto*raw=std::get_if<std::shared_ptr<ObjectValue>>(&value))string_value=(*raw)->native_state;else if(auto*raw=std::get_if<std::int64_t>(&value))string_value=std::to_string(*raw);else if(auto*raw=std::get_if<double>(&value))string_value=std::to_string(*raw);else if(auto*raw=std::get_if<bool>(&value))string_value=*raw?"true":"false";if(target=="string")return make_string(string_value);if(target=="str")return string_value;if(target=="int"||target=="byte")return std::stoll(string_value);if(target=="float")return std::stod(string_value);if(target=="bool")return string_value=="true";}
    throw SourceError("unsupported native function: "+name);
}
Value VirtualMachine::execute(std::uint32_t fi,const std::vector<Value>&args){
    if(++execution_depth_>axiom_call_depth_max){--execution_depth_;throw SourceError("maximum function call depth exceeded");}struct DepthGuard{std::size_t&depth;~DepthGuard(){--depth;}}depth_guard{execution_depth_};
    const auto&f=program_.functions.at(fi);if(args.size()!=f.parameter_count)throw SourceError("argument count mismatch");if((f.flags&c_external_flag)!=0)return execute_c(f,args);if((f.flags&external_flag)!=0)throw SourceError("unlinked external function: "+f.symbol);if((f.flags&native_flag)!=0)return execute_native(f.flags&~native_flag,args);
    std::vector<Value>locals(f.local_count);std::copy(args.begin(),args.end(),locals.begin());std::vector<Value>stack;
    auto pop=[&](){if(stack.empty())throw SourceError("stack underflow");auto value=std::move(stack.back());stack.pop_back();return value;};
    auto constant=[&](std::uint32_t index)->Value{return std::visit([](const auto&value)->Value{return value;},program_.constants.at(index));};
    auto array_of=[](const Value&value){auto pointer=std::get_if<std::shared_ptr<ArrayValue>>(&value);if(!pointer||!*pointer)throw SourceError("array value required");return *pointer;};
    auto object_of=[](const Value&value){auto pointer=std::get_if<std::shared_ptr<ObjectValue>>(&value);if(!pointer||!*pointer)throw SourceError("object value required");return *pointer;};
    auto index_of=[](const Value&value){auto pointer=std::get_if<std::int64_t>(&value);if(!pointer||*pointer<0)throw SourceError("array index must be a non-negative int");return static_cast<std::size_t>(*pointer);};
    std::uint32_t pc=f.code_offset;std::vector<std::uint32_t>exception_handlers;
    while(pc<f.code_offset+f.code_count){auto i=program_.code.at(pc++);try{switch(i.opcode){
        case bytecode::OpCode::nop:break;
        case bytecode::OpCode::constant:stack.push_back(constant(i.a));break;
        case bytecode::OpCode::LLCL:if(std::holds_alternative<std::monostate>(locals.at(i.a)))throw SourceError("use of uninitialized local variable");stack.push_back(locals.at(i.a));break;
        case bytecode::OpCode::SLCL:locals.at(i.a)=pop();break;
        case bytecode::OpCode::free_local:locals.at(i.a)=std::monostate{};break;
        case bytecode::OpCode::pop:(void)pop();break;
        case bytecode::OpCode::make_array:{auto result=std::make_shared<ArrayValue>();result->elements.resize(i.a);for(std::size_t n=i.a;n-->0;)result->elements[n]=pop();stack.push_back(result);break;}
        case bytecode::OpCode::load_index:{auto index=index_of(pop());auto array=array_of(pop());if(index>=array->elements.size())throw SourceError("array index out of bounds");if(std::holds_alternative<std::monostate>(array->elements[index]))throw SourceError("use of uninitialized array element");stack.push_back(array->elements[index]);break;}
        case bytecode::OpCode::store_index:{auto value=pop();auto index=index_of(pop());auto array=array_of(pop());if(index>=array->elements.size())throw SourceError("array index out of bounds");array->elements[index]=value;stack.push_back(std::move(value));break;}
        case bytecode::OpCode::array_size:{auto array=array_of(pop());stack.push_back(static_cast<std::int64_t>(array->elements.size()));break;}
        case bytecode::OpCode::list_new:{auto value=pop();auto array=array_of(pop());array->elements.push_back(std::move(value));stack.push_back(static_cast<std::int64_t>(array->elements.size()));break;}
        case bytecode::OpCode::list_delete:{auto index=index_of(pop());auto array=array_of(pop());if(index>=array->elements.size())throw SourceError("List.delete index out of bounds");array->elements.erase(array->elements.begin()+static_cast<std::ptrdiff_t>(index));stack.push_back(static_cast<std::int64_t>(array->elements.size()));break;}
        case bytecode::OpCode::new_object:{auto object=std::make_shared<ObjectValue>();object->type_name=program_.strings.at(i.a);object->members.resize(i.b);stack.push_back(object);break;}
        case bytecode::OpCode::load_member:{auto object=object_of(pop());if(i.a>=object->members.size())throw SourceError("object member index out of bounds");if(std::holds_alternative<std::monostate>(object->members[i.a]))throw SourceError("use of uninitialized object member");stack.push_back(object->members[i.a]);break;}
        case bytecode::OpCode::store_member:{auto value=pop();auto object=object_of(pop());if(i.a>=object->members.size())throw SourceError("object member index out of bounds");object->members[i.a]=value;stack.push_back(std::move(value));break;}
        case bytecode::OpCode::load_static:if(i.a>=statics_.size()||std::holds_alternative<std::monostate>(statics_[i.a]))throw SourceError("static member is not initialized");stack.push_back(statics_[i.a]);break;
        case bytecode::OpCode::store_static:{auto value=pop();if(i.a>=statics_.size())statics_.resize(static_cast<std::size_t>(i.a)+1);statics_[i.a]=value;stack.push_back(std::move(value));break;}
        case bytecode::OpCode::call:{std::vector<Value>values(i.b);for(std::size_t n=i.b;n-->0;)values[n]=pop();stack.push_back(execute(i.a,values));break;}
        case bytecode::OpCode::try_begin:exception_handlers.push_back(i.a);break;
        case bytecode::OpCode::try_end:if(exception_handlers.empty())throw SourceError("invalid try handler stack");exception_handlers.pop_back();break;
        case bytecode::OpCode::throw_value:{auto error=object_of(pop());if(error->members.empty())throw SourceError("invalid Error object");auto message=std::get_if<std::string>(&error->members.front());if(!message)throw SourceError("invalid Error message");throw SourceError(*message);}
        case bytecode::OpCode::jump:pc=i.a;break;
        case bytecode::OpCode::BR:{auto value=pop();pc=std::get<bool>(value)?i.a:i.b;break;}
        case bytecode::OpCode::RET:return i.a==1?pop():Value{std::monostate{}};
        case bytecode::OpCode::negate:{auto value=pop();if(auto*integer=std::get_if<std::int64_t>(&value))stack.push_back(checked_axiom_int(-static_cast<long double>(*integer)));else if(auto*floating=std::get_if<double>(&value))stack.push_back(-*floating);else throw SourceError("numeric value required");break;}
        default:{auto right=pop(),left=pop();if(i.opcode==bytecode::OpCode::ADD&&std::holds_alternative<std::string>(left)){auto value=std::get<std::string>(left)+std::get<std::string>(right);if(value.size()>axiom_str_max)throw SourceError("str value exceeds 512 characters");stack.push_back(std::move(value));break;}if(auto*l=std::get_if<bool>(&left)){auto*r=std::get_if<bool>(&right);if(!r||(i.opcode!=bytecode::OpCode::equal&&i.opcode!=bytecode::OpCode::not_equal))throw SourceError("unsupported bool operation");stack.push_back(i.opcode==bytecode::OpCode::equal?*l==*r:*l!=*r);break;}if(auto*l=std::get_if<std::string>(&left)){auto*r=std::get_if<std::string>(&right);if(!r)throw SourceError("string operands must have the same type");switch(i.opcode){case bytecode::OpCode::equal:stack.push_back(*l==*r);break;case bytecode::OpCode::not_equal:stack.push_back(*l!=*r);break;case bytecode::OpCode::less:stack.push_back(*l<*r);break;case bytecode::OpCode::less_equal:stack.push_back(*l<=*r);break;case bytecode::OpCode::greater:stack.push_back(*l>*r);break;case bytecode::OpCode::greater_equal:stack.push_back(*l>=*r);break;default:throw SourceError("unsupported string operation");}break;}double a=number(left),b=number(right);bool integral=std::holds_alternative<std::int64_t>(left)&&std::holds_alternative<std::int64_t>(right);switch(i.opcode){case bytecode::OpCode::ADD:stack.push_back(integral?Value{checked_axiom_int(static_cast<long double>(std::get<std::int64_t>(left))+std::get<std::int64_t>(right))}:Value{a+b});break;case bytecode::OpCode::multiply:stack.push_back(integral?Value{checked_axiom_int(static_cast<long double>(std::get<std::int64_t>(left))*std::get<std::int64_t>(right))}:Value{a*b});break;case bytecode::OpCode::divide:if(b==0.0)throw SourceError("division by zero");stack.push_back(a/b);break;case bytecode::OpCode::modulo:{auto divisor=std::get<std::int64_t>(right);if(divisor==0)throw SourceError("modulo by zero");stack.push_back(std::get<std::int64_t>(left)%divisor);break;}case bytecode::OpCode::equal:stack.push_back(a==b);break;case bytecode::OpCode::not_equal:stack.push_back(a!=b);break;case bytecode::OpCode::less:stack.push_back(a<b);break;case bytecode::OpCode::less_equal:stack.push_back(a<=b);break;case bytecode::OpCode::greater:stack.push_back(a>b);break;case bytecode::OpCode::greater_equal:stack.push_back(a>=b);break;default:throw SourceError("unsupported opcode");}}
    }}catch(const std::exception&error){if(exception_handlers.empty())throw;pc=exception_handlers.back();exception_handlers.pop_back();stack.clear();}}
    throw SourceError("function ended without return");
}
bytecode::Program compile_source(std::string_view source){Parser p(Lexer(source).scan());auto ast=p.parse();for(const auto&name:ast.imports){if(name=="std")install_std(ast);else if(name=="cpp")install_cpp(ast);else throw SourceError("external imports require compile_file");}install_core(ast);TypeChecker{}.check(ast);Optimizer{}.optimize(ast);return Compiler{}.compile(ast);}
namespace {
std::string symbol_text(const ModuleAst&module);
struct LoadedModule { ModuleAst module; bool root_exported{}; std::string root_symbols; };
Type symbol_type(std::string text){if(text.starts_with("List<")&&text.ends_with(">"))return Type::list(symbol_type(text.substr(5,text.size()-6)));if(text.ends_with("]")){auto open=text.rfind('[');if(open==std::string::npos)throw SourceError("invalid symbol array type: "+text);auto element=symbol_type(text.substr(0,open));auto length=text.substr(open+1,text.size()-open-2);return Type::array(std::move(element),length.empty()?std::nullopt:std::optional<std::uint32_t>{static_cast<std::uint32_t>(std::stoul(length))});}if(text=="int")return Type::integer;if(text=="float")return Type::floating;if(text=="bool")return Type::boolean;if(text=="str")return Type::string;if(text=="byte")return Type::byte;if(text=="void")return Type::void_type;return Type::custom(std::move(text));}
std::vector<std::string> split_fields(const std::string&line,char delimiter){std::vector<std::string>result;std::size_t begin{};while(true){auto end=line.find(delimiter,begin);result.push_back(line.substr(begin,end==std::string::npos?end:end-begin));if(end==std::string::npos)return result;begin=end+1;}}
void import_symbols(const std::filesystem::path&path,const std::string&library,ModuleAst&module){
    std::ifstream input(path,std::ios::binary);if(!input)throw SourceError("cannot open symbol file: "+path.string());std::string line;
    while(std::getline(input,line)){
        if(!line.empty()&&line.back()=='\r')line.pop_back();if(line.empty())continue;auto fields=split_fields(line,'|');if(fields.size()!=5)throw SourceError("invalid symbol line in "+path.string()+": "+line);
        if(fields[1]=="空间"||fields[1]=="枚举"){SpaceAst space;space.name=fields[0];space.base_name=fields[4];space.visibility=Visibility::public_access;space.non_type=true;space.enumeration=fields[1]=="枚举";module.spaces.push_back(std::move(space));continue;}
        if(fields[1]=="成员"||fields[1]=="override_member"){auto separator=fields[0].find('.');if(separator==std::string::npos)throw SourceError("invalid member symbol name: "+fields[0]);auto owner=fields[0].substr(0,separator);auto space=std::find_if(module.spaces.begin(),module.spaces.end(),[&](const SpaceAst&candidate){return candidate.name==owner;});if(space==module.spaces.end())throw SourceError("member appears before its space symbol: "+fields[0]);auto metadata=split_fields(fields[4],',');if(metadata.size()<2||metadata.size()>3)throw SourceError("invalid member metadata: "+fields[0]);SpaceMember member;member.name=fields[0].substr(separator+1);member.type=symbol_type(fields[3]);member.visibility=fields[1]=="override_member"?Visibility::override_access:metadata[0]=="private"?Visibility::private_access:metadata[0]=="static"?Visibility::static_access:Visibility::public_access;member.constant=metadata[1]=="1";if(metadata.size()==3){auto initializer=std::make_unique<LiteralExpr>();initializer->value=std::stoll(metadata[2]);member.initializer=std::move(initializer);}space->members.push_back(std::move(member));continue;}
        FunctionAst function;function.result=symbol_type(fields[3]);function.external_library=library;function.visibility=Visibility::public_access;if(!fields[4].empty()){auto parameters=split_fields(fields[4],',');for(std::size_t index=0;index<parameters.size();++index)function.parameters.push_back({"arg"+std::to_string(index),symbol_type(parameters[index])});}if(fields[1]=="function"||fields[1]=="函数"){function.name=fields[0];module.functions.push_back(std::move(function));continue;}const auto scoped_tag=fields[1]=="静态方法",scoped_name=fields[0].find("::")!=std::string::npos;auto separator=fields[0].find(scoped_name?"::":".");if(separator==std::string::npos)throw SourceError("invalid method symbol name: "+fields[0]);auto owner=fields[0].substr(0,separator);function.owner=owner;function.name=fields[0].substr(separator+(scoped_name?2:1));function.visibility=fields[1]=="override_method"?Visibility::override_access:scoped_tag?Visibility::static_access:Visibility::public_access;auto space=std::find_if(module.spaces.begin(),module.spaces.end(),[&](const SpaceAst&candidate){return candidate.name==owner;});if(space==module.spaces.end())throw SourceError("method appears before its space symbol: "+fields[0]);if(function.name=="init")space->non_type=false;space->methods.push_back(std::move(function));
    }
    for(auto&space:module.spaces)for(auto&method:space.methods)method.non_type_owner=space.non_type;
}
std::string trim_copy(std::string value){auto first=value.find_first_not_of(" \t\r\n");if(first==std::string::npos)return {};auto last=value.find_last_not_of(" \t\r\n");return value.substr(first,last-first+1);}
Type c_header_type(std::string value){value=trim_copy(std::move(value));if(value.starts_with("const "))value=trim_copy(value.substr(6));if(value=="Axiom::Int"||value=="int64_t"||value=="std::int64_t"||value=="long long")return Type::integer;if(value=="Axiom::Byte"||value=="uint8_t"||value=="std::uint8_t")return Type::byte;if(value=="Axiom::Float"||value=="double"||value=="float")return Type::floating;if(value=="Axiom::Bool"||value=="bool")return Type::boolean;if(value=="Axiom::Str"||value=="Axiom::String"||value=="const char*"||value=="char const*"||value=="char*")return Type::string;if(value=="Axiom::Void"||value=="void")return Type::void_type;throw SourceError("unsupported C extension type in header: "+value);}
void import_c_header(const std::filesystem::path&header,const std::string&library_file,const std::string&owner,ModuleAst&module){
    std::ifstream input(header,std::ios::binary);if(!input)throw SourceError("cannot open C extension header: "+header.string());std::string text(std::istreambuf_iterator<char>(input),{});text=std::regex_replace(text,std::regex(R"(/\*[\s\S]*?\*/|//[^\r\n]*)"),"");
    SpaceAst space;space.name=owner;space.non_type=true;space.visibility=Visibility::public_access;
    const std::regex declaration(R"((?:AXIOM_C_EXPORT|extern\s+"C"(?:\s+__declspec\s*\(\s*dllexport\s*\))?)\s+([A-Za-z_][A-Za-z0-9_:]*(?:\s+const)?\s*\*?)\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(([^)]*)\)\s*;)");
    for(std::sregex_iterator it(text.begin(),text.end(),declaration),end;it!=end;++it){FunctionAst function;function.owner=owner;function.name=(*it)[2].str();function.result=c_header_type((*it)[1].str());function.visibility=Visibility::static_access;function.non_type_owner=true;function.c_external=true;function.external_library=library_file;auto arguments=trim_copy((*it)[3].str());if(!arguments.empty()&&arguments!="void"){for(auto field:split_fields(arguments,',')){field=trim_copy(std::move(field));auto split=field.find_last_of(" \t");auto type_text=split==std::string::npos?field:field.substr(0,split);function.parameters.push_back({"arg"+std::to_string(function.parameters.size()),c_header_type(type_text)});}}space.methods.push_back(std::move(function));}
    if(space.methods.empty())throw SourceError("C extension header contains no AXIOM_C_EXPORT or extern \"C\" declarations: "+header.string());module.spaces.push_back(std::move(space));
}
LoadedModule load_linked_module(const std::filesystem::path&source,const std::vector<std::filesystem::path>&library_paths){
    enum class Visit{visiting,done};std::unordered_map<std::string,Visit> visits;LoadedModule result;
    auto read=[](const std::filesystem::path&path){std::ifstream input(path,std::ios::binary);if(!input)throw SourceError("cannot open source file: "+path.string());std::ostringstream text;text<<input.rdbuf();return text.str();};
    std::function<void(const std::filesystem::path&,bool)> load;
    load=[&](const std::filesystem::path&path,bool root){auto absolute=std::filesystem::weakly_canonical(path);auto key=absolute.generic_string();if(auto state=visits.find(key);state!=visits.end()){if(state->second==Visit::visiting)throw SourceError("circular import detected at: "+key);return;}visits.emplace(key,Visit::visiting);Parser parser(Lexer(read(absolute)).scan());auto module=parser.parse();if(root){result.root_exported=module.exported;result.root_symbols=symbol_text(module);}if(!root&&!module.exported)throw SourceError("imported library does not begin with export: "+key);
        for(const auto&name:module.imports){if(name=="std"){install_std(result.module);continue;}if(name=="cpp"){install_cpp(result.module);continue;}std::vector<std::filesystem::path>directories{absolute.parent_path()};directories.insert(directories.end(),library_paths.begin(),library_paths.end());directories.push_back(std::filesystem::current_path()/"src"/"Clib");directories.push_back(std::filesystem::current_path()/"Clib");bool imported{};for(const auto&directory:directories){auto symbols=directory/(name+".symbol"),binary=directory/(name+".axbin");if(std::filesystem::is_regular_file(symbols)){if(!std::filesystem::is_regular_file(binary))throw SourceError("library binary missing beside symbol file: "+binary.string());import_symbols(symbols,binary.filename().string(),result.module);imported=true;break;}}if(imported)continue;for(const auto&directory:directories){std::filesystem::path binary;for(const auto&candidate:std::array{directory/(name+".dll"),directory/("lib"+name+".so"),directory/(name+".so"),directory/"bin"/(name+".dll"),directory/"bin"/("lib"+name+".so")})if(std::filesystem::is_regular_file(candidate)){binary=candidate;break;}std::filesystem::path header;for(const auto&candidate:std::array{directory/"include"/(name+".hpp"),directory/"include"/(name+".h"),directory/(name+".hpp"),directory/(name+".h")})if(std::filesystem::is_regular_file(candidate)){header=candidate;break;}if(!binary.empty()||!header.empty()){if(binary.empty())throw SourceError("C extension dynamic library missing for import: "+name);if(header.empty())throw SourceError("C extension header missing for import: "+name);import_c_header(header,binary.filename().string(),name,result.module);imported=true;break;}}if(imported)continue;std::vector<std::filesystem::path>candidates;for(const auto&directory:directories)candidates.push_back(directory/(name+".ax"));auto found=std::find_if(candidates.begin(),candidates.end(),[](const auto&candidate){return std::filesystem::is_regular_file(candidate);});if(found==candidates.end())throw SourceError("library not found: "+name);load(*found,false);}
        for(auto&function:module.functions)if(root||function.visibility==Visibility::public_access)result.module.functions.push_back(std::move(function));for(auto&space:module.spaces)if(root||space.visibility==Visibility::public_access)result.module.spaces.push_back(std::move(space));visits[key]=Visit::done;
    };load(source,true);install_core(result.module);return result;
}
std::string symbol_text(const ModuleAst&module){
    std::ostringstream output;
    for(const auto&function:module.functions){if(function.visibility!=Visibility::public_access)continue;std::vector<Type>types;for(const auto&parameter:function.parameters)types.push_back(parameter.type);output<<function.name<<"|function|"<<function_symbol(function.name,types,function.result)<<'|'<<function.result.display()<<'|';for(std::size_t index=0;index<types.size();++index){if(index)output<<',';output<<types[index].display();}output<<'\n';}
    for(const auto&space:module.spaces){if(space.visibility!=Visibility::public_access)continue;output<<space.name<<'|'<<(space.enumeration?"枚举":"空间")<<'|'<<space_symbol(space.name)<<'|'<<space.name<<'|'<<space.base_name<<'\n';for(const auto&member:space.members){auto access=member.visibility==Visibility::private_access?"private":member.visibility==Visibility::static_access?"static":member.visibility==Visibility::override_access?"override":"public";output<<space.name<<'.'<<member.name<<'|'<<(member.visibility==Visibility::override_access?"override_member":"成员")<<'|'<<space_symbol(space.name)<<"@_V"<<member.name<<'|'<<member.type.display()<<'|'<<access<<','<<(member.constant?1:0);if(space.enumeration&&member.initializer)output<<','<<std::get<std::int64_t>(static_cast<LiteralExpr*>(member.initializer.get())->value);output<<'\n';}for(const auto&method:space.methods){if(method.visibility==Visibility::private_access)continue;std::vector<Type>types;for(const auto&parameter:method.parameters)types.push_back(parameter.type);const auto scoped_method=method.visibility==Visibility::static_access||space.non_type;const auto tag=method.visibility==Visibility::override_access?"override_method":scoped_method?"静态方法":"方法";output<<space.name<<(scoped_method?"::":".")<<method.name<<'|'<<tag<<'|'<<function_symbol(method.name,types,method.result,space.name,space.non_type)<<'|'<<method.result.display()<<'|';for(std::size_t index=0;index<types.size();++index){if(index)output<<',';output<<types[index].display();}output<<'\n';}}
    return output.str();
}
}
bytecode::Program compile_file(const std::filesystem::path&source,const std::vector<std::filesystem::path>&library_paths){auto loaded=load_linked_module(source,library_paths);TypeChecker{}.check(loaded.module,true);Optimizer{}.optimize(loaded.module);return Compiler{}.compile(loaded.module,true);}
LibraryArtifacts compile_library_file(const std::filesystem::path&source,const std::vector<std::filesystem::path>&library_paths){auto loaded=load_linked_module(source,library_paths);if(!loaded.root_exported)throw SourceError("library source must begin with export");TypeChecker{}.check(loaded.module,false);Optimizer{}.optimize(loaded.module);return {Compiler{}.compile(loaded.module,false),std::move(loaded.root_symbols)};}
ModuleAst load_aot_module_file(const std::filesystem::path&source,const std::vector<std::filesystem::path>&library_paths){auto loaded=load_linked_module(source,library_paths);TypeChecker{}.check(loaded.module,true);Optimizer{}.optimize(loaded.module);return std::move(loaded.module);}
} // namespace axiom
