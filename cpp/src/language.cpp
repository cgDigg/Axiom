#include "mclang/language.hpp"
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
#include <sstream>

namespace mclang {
const Type Type::integer{TypeKind::integer,"int",std::nullopt};
const Type Type::floating{TypeKind::floating,"float",std::nullopt};
const Type Type::boolean{TypeKind::boolean,"bool",std::nullopt};
const Type Type::string{TypeKind::string,"str",std::nullopt};
const Type Type::byte{TypeKind::byte,"byte",std::nullopt};
const Type Type::void_type{TypeKind::void_type,"void",std::nullopt};
Type Type::custom(std::string value){if(value.empty())throw SourceError("custom type name is empty");return {TypeKind::custom,std::move(value),std::nullopt};}
Type Type::array(Type element,std::optional<std::uint32_t> size){if(element.kind==TypeKind::void_type)throw SourceError("void array is invalid");return {TypeKind::array,element.display(),size};}
Type Type::element_type()const{if(!is_array())throw SourceError("type is not an array");if(name=="int")return integer;if(name=="float")return floating;if(name=="bool")return boolean;if(name=="str")return string;if(name=="byte")return byte;return custom(name);}
std::string Type::display()const{if(kind==TypeKind::array)return name+"["+(length?std::to_string(*length):std::string{})+"]";return name;}
std::string type_code(const Type&type){
    if(type.is_array())return type_code(type.element_type())+"a";
    switch(type.kind){case TypeKind::integer:return "i";case TypeKind::floating:return "f";case TypeKind::boolean:return "b";case TypeKind::string:return "s";case TypeKind::byte:return "y";case TypeKind::custom:return type.name;case TypeKind::void_type:return "v";case TypeKind::array:break;}
    throw SourceError("unsupported symbol type: "+type.display());
}
std::string space_symbol(std::string_view name){if(name.empty())throw SourceError("space symbol requires a name");return "_C"+std::string(name);}
std::string function_symbol(std::string_view name,const std::vector<Type>&parameters,const Type&result,std::string_view owner,bool non_type_owner){
    if(name.empty())throw SourceError("function symbol requires a name");std::string symbol="_F"+std::string(name);for(const auto&type:parameters)symbol+=type_code(type);symbol+=type_code(result);if(owner.empty())return symbol;return std::string(non_type_owner?"_NI":"")+space_symbol(owner)+"@"+symbol;
}
namespace {
constexpr std::uint32_t native_flag=0x80000000u;
const std::vector<std::string>&native_names(){static const std::vector<std::string>names=[](){std::vector<std::string>result{"string.init","string.size","string.index","string.paste","string.int_str","file.init","file.read","file.write","file.overwrite","file.size","file.binary","file.bread","file.bwrite","file.boverwrite","oiput.printf","oiput.input","cpp.abs","cpp.sqrt","cpp.pow","cpp.min","cpp.max","cpp.to_string","cpp.stoi","cpp.stod"};const std::array types{"int","float","str","bool","byte","string"};for(auto source:types)for(auto target:types)if(source!=target)result.push_back(std::string("object.convert.")+source+"."+target);return result;}();return names;}
std::uint32_t native_id(const std::string&name){auto found=std::find(native_names().begin(),native_names().end(),name);if(found==native_names().end())throw SourceError("unknown native function: "+name);return static_cast<std::uint32_t>(std::distance(native_names().begin(),found));}
Type named_type(std::string_view name){if(name=="int")return Type::integer;if(name=="float")return Type::floating;if(name=="str")return Type::string;if(name=="bool")return Type::boolean;if(name=="byte")return Type::byte;if(name=="string")return Type::custom("string");throw SourceError("unknown native type");}
void install_std(ModuleAst&module){if(std::any_of(module.spaces.begin(),module.spaces.end(),[](const SpaceAst&space){return space.name=="string";}))return;auto method=[](std::string owner,std::string name,Type result,std::vector<Type>types,std::string native,Visibility visibility){FunctionAst function;function.owner=std::move(owner);function.name=std::move(name);function.result=std::move(result);function.native_name=std::move(native);function.visibility=visibility;for(std::size_t index=0;index<types.size();++index)function.parameters.push_back({"arg"+std::to_string(index),std::move(types[index])});return function;};
    SpaceAst string_space;string_space.name="string";string_space.methods.push_back(method("string","init",Type::integer,{Type::string},"string.init",Visibility::public_access));string_space.methods.push_back(method("string","size",Type::integer,{},"string.size",Visibility::public_access));string_space.methods.push_back(method("string","index",Type::string,{Type::integer},"string.index",Visibility::public_access));string_space.methods.push_back(method("string","paste",Type::custom("string"),{Type::custom("string"),Type::custom("string")},"string.paste",Visibility::static_access));string_space.methods.push_back(method("string","int_str",Type::custom("string"),{Type::integer},"string.int_str",Visibility::static_access));
    SpaceAst file;file.name="file";file.non_type=true;file.methods.push_back(method("file","init",Type::integer,{Type::string},"file.init",Visibility::static_access));file.methods.push_back(method("file","read",Type::custom("string"),{},"file.read",Visibility::static_access));file.methods.push_back(method("file","write",Type::integer,{Type::custom("string")},"file.write",Visibility::static_access));file.methods.push_back(method("file","overwrite",Type::integer,{Type::custom("string")},"file.overwrite",Visibility::static_access));file.methods.push_back(method("file","size",Type::integer,{},"file.size",Visibility::static_access));file.methods.push_back(method("file","binary",Type::boolean,{},"file.binary",Visibility::static_access));file.methods.push_back(method("file","bread",Type::array(Type::byte),{},"file.bread",Visibility::static_access));file.methods.push_back(method("file","bwrite",Type::integer,{Type::array(Type::byte)},"file.bwrite",Visibility::static_access));file.methods.push_back(method("file","boverwrite",Type::integer,{Type::array(Type::byte)},"file.boverwrite",Visibility::static_access));
    SpaceAst output;output.name="oiput";output.non_type=true;output.methods.push_back(method("oiput","printf",Type::integer,{Type::custom("string")},"oiput.printf",Visibility::static_access));output.methods.push_back(method("oiput","input",Type::custom("string"),{Type::custom("string")},"oiput.input",Visibility::static_access));
    SpaceAst object;object.name="object";object.non_type=true;const std::array names{"int","float","str","bool","byte","string"};for(auto source:names)for(auto target:names)if(source!=target)object.methods.push_back(method("object",std::string(source)+"_"+target,named_type(target),{named_type(source)},std::string("object.convert.")+source+"."+target,Visibility::static_access));
    module.spaces.push_back(std::move(string_space));module.spaces.push_back(std::move(file));module.spaces.push_back(std::move(output));module.spaces.push_back(std::move(object));for(auto&space:module.spaces)for(auto&function:space.methods)function.non_type_owner=space.non_type;
}
void install_cpp(ModuleAst&module){if(std::any_of(module.spaces.begin(),module.spaces.end(),[](const SpaceAst&space){return space.name=="cpp";}))return;auto method=[](std::string name,Type result,std::vector<Type>types,std::string native){FunctionAst function;function.owner="cpp";function.name=std::move(name);function.result=std::move(result);function.native_name=std::move(native);function.visibility=Visibility::static_access;function.non_type_owner=true;for(std::size_t index=0;index<types.size();++index)function.parameters.push_back({"arg"+std::to_string(index),std::move(types[index])});return function;};SpaceAst cpp;cpp.name="cpp";cpp.non_type=true;cpp.methods.push_back(method("abs",Type::integer,{Type::integer},"cpp.abs"));cpp.methods.push_back(method("sqrt",Type::floating,{Type::floating},"cpp.sqrt"));cpp.methods.push_back(method("pow",Type::floating,{Type::floating,Type::floating},"cpp.pow"));cpp.methods.push_back(method("min",Type::integer,{Type::integer,Type::integer},"cpp.min"));cpp.methods.push_back(method("max",Type::integer,{Type::integer,Type::integer},"cpp.max"));cpp.methods.push_back(method("to_string",Type::string,{Type::integer},"cpp.to_string"));cpp.methods.push_back(method("stoi",Type::integer,{Type::string},"cpp.stoi"));cpp.methods.push_back(method("stod",Type::floating,{Type::string},"cpp.stod"));module.spaces.push_back(std::move(cpp));}
}

Lexer::Lexer(std::string_view source):source_(source){}
std::vector<Token> Lexer::scan(){
    std::vector<Token> out; auto add=[&](TokenKind k,std::string s,std::uint32_t l,std::uint32_t c){out.push_back({k,std::move(s),l,c});};
    auto advance=[&](){char c=source_[position_++];if(c=='\n'){++line_;column_=1;}else ++column_;return c;};
    while(position_<source_.size()){
        char c=source_[position_];if(std::isspace(static_cast<unsigned char>(c))){advance();continue;}
        auto line=line_,column=column_;
        if(c=='#'||(c=='/'&&position_+1<source_.size()&&source_[position_+1]=='/')){while(position_<source_.size()&&source_[position_]!='\n')advance();continue;}
        if(std::isalpha(static_cast<unsigned char>(c))||c=='_'){std::string s;while(position_<source_.size()&&(std::isalnum(static_cast<unsigned char>(source_[position_]))||source_[position_]=='_'))s+=advance();add(TokenKind::identifier,std::move(s),line,column);continue;}
        if(std::isdigit(static_cast<unsigned char>(c))){std::string s;while(position_<source_.size()&&std::isdigit(static_cast<unsigned char>(source_[position_])))s+=advance();bool f=false;if(position_<source_.size()&&source_[position_]=='.'){f=true;s+=advance();while(position_<source_.size()&&std::isdigit(static_cast<unsigned char>(source_[position_])))s+=advance();}add(f?TokenKind::floating:TokenKind::integer,std::move(s),line,column);continue;}
        if(c=='"'||c=='\''){char quote=advance();std::string s;while(position_<source_.size()&&source_[position_]!=quote){char v=advance();if(v=='\\'&&position_<source_.size()){char e=advance();s+=e=='n'?'\n':e=='t'?'\t':e;}else s+=v;}if(position_>=source_.size())throw SourceError("unterminated string");advance();add(TokenKind::string,std::move(s),line,column);continue;}
        std::string s(1,advance());if(position_<source_.size()){std::string two=s+source_[position_];if(two=="=="||two=="!="||two=="<="||two==">="||two=="=<"||two=="=>"||two=="::"){s+=advance();}}add(TokenKind::symbol,std::move(s),line,column);
    }out.push_back({TokenKind::end,"",line_,column_});return out;
}

Parser::Parser(std::vector<Token> tokens):tokens_(std::move(tokens)){}
bool Parser::accept(std::string_view s){if(tokens_[current_].text==s){++current_;return true;}return false;}
const Token& Parser::expect(std::string_view s){if(!accept(s))error(std::string("expected '")+std::string(s)+"'");return tokens_[current_-1];}
std::string Parser::identifier(){if(tokens_[current_].kind!=TokenKind::identifier)error("expected identifier");return tokens_[current_++].text;}
[[noreturn]] void Parser::error(std::string_view msg)const{const auto&t=tokens_[current_];throw SourceError(std::to_string(t.line)+":"+std::to_string(t.column)+": "+std::string(msg));}
Type Parser::type(){auto n=identifier();Type result=n=="int"?Type::integer:n=="float"?Type::floating:n=="bool"?Type::boolean:n=="str"?Type::string:n=="byte"?Type::byte:n=="void"?Type::void_type:Type::custom(n);if(accept("[")){std::optional<std::uint32_t> length;if(tokens_[current_].kind==TokenKind::integer){const auto raw=std::stoull(tokens_[current_++].text);if(raw==0||raw>std::numeric_limits<std::uint32_t>::max())error("invalid array length");length=static_cast<std::uint32_t>(raw);}expect("]");result=Type::array(std::move(result),length);}return result;}
Visibility Parser::visibility(){if(accept("public"))return Visibility::public_access;if(accept("private"))return Visibility::private_access;if(accept("static"))return Visibility::static_access;error("expected visibility");}
SpaceAst Parser::space(Visibility access){expect("class");SpaceAst result;result.name=identifier();result.visibility=access;expect("{");while(!accept("}")){if(accept("value")){SpaceMember member;member.name=identifier();expect(":");if(tokens_[current_].text=="public"||tokens_[current_].text=="private"||tokens_[current_].text=="static")member.visibility=visibility();member.constant=accept("const");member.type=type();if(accept("="))member.initializer=expression();expect(";");result.members.push_back(std::move(member));}else{auto method=function();method.owner=result.name;result.methods.push_back(std::move(method));}}result.non_type=std::none_of(result.methods.begin(),result.methods.end(),[](const FunctionAst&method){return method.name=="init"&&method.visibility==Visibility::public_access;});for(auto&method:result.methods)method.non_type_owner=result.non_type;return result;}
ModuleAst Parser::parse(){ModuleAst m;if(accept("export")){m.exported=true;accept(";");}while(accept("import")){m.imports.push_back(identifier());expect(";");}while(tokens_[current_].kind!=TokenKind::end){if(tokens_[current_].text=="export"||tokens_[current_].text=="import")error("export must precede imports and imports must precede declarations");if(tokens_[current_].text=="class")m.spaces.push_back(space());else if((tokens_[current_].text=="public"||tokens_[current_].text=="private"||tokens_[current_].text=="static")&&tokens_[current_+1].text=="class"){auto access=visibility();m.spaces.push_back(space(access));}else m.functions.push_back(function());}return m;}
FunctionAst Parser::function(){
    if(!(accept("func")||accept("function")))error("expected function declaration");
    FunctionAst f;
    f.name=identifier();
    if(accept(":")){
        if(tokens_[current_].text=="public"||tokens_[current_].text=="private"||tokens_[current_].text=="static")f.visibility=visibility();
        f.result=type();
    }else f.result=Type::integer;
    expect("(");
    if(!accept(")")){
        do{
            auto first=identifier();Parameter p;
            if(accept(":")){p.name=first;p.type=type();}
            else{
                p.type=first=="int"?Type::integer:first=="float"?Type::floating:first=="bool"?Type::boolean:first=="str"?Type::string:first=="byte"?Type::byte:Type::custom(first);
                if(accept("[")){std::optional<std::uint32_t> length;if(tokens_[current_].kind==TokenKind::integer)length=static_cast<std::uint32_t>(std::stoul(tokens_[current_++].text));expect("]");p.type=Type::array(std::move(p.type),length);}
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
    if(accept("value")){auto s=std::make_unique<VariableStmt>();s->name=identifier();expect(":");s->constant=accept("const");s->type=type();if(accept("="))s->initializer=expression();expect(";");return s;}
    if(accept("return")){auto s=std::make_unique<ReturnStmt>();if(!accept(";")){s->value=expression();expect(";");}return s;}
    if(accept("if")){
        auto root=std::make_unique<IfStmt>(); auto* branch=root.get();
        branch->condition=expression();accept(";");branch->then_body=block();
        while(accept("elif")){auto next=std::make_unique<IfStmt>();next->condition=expression();accept(";");next->then_body=block();branch->else_body.push_back(std::move(next));branch=static_cast<IfStmt*>(branch->else_body.back().get());}
        if(accept("else"))branch->else_body=block();return root;
    }
    if(accept("while")){auto s=std::make_unique<WhileStmt>();s->condition=expression();accept(";");s->body=block();return s;}
    if(accept("loop")){auto s=std::make_unique<LoopStmt>();s->body=block();return s;}
    if(accept("break")){expect(";");return std::make_unique<BreakStmt>();}
    if(accept("continue")){expect(";");return std::make_unique<ContinueStmt>();}
    if(accept("switch")){
        auto s=std::make_unique<SwitchStmt>();expect("(");s->value=expression();expect(")");expect("{");
        while(!accept("}")){expect("case");if(accept("default")){if(!s->default_body.empty())error("duplicate switch default");s->default_body=block();continue;}SwitchCase item;item.value=primary();if(!dynamic_cast<LiteralExpr*>(item.value.get()))error("case requires a literal");item.body=block();s->cases.push_back(std::move(item));}
        return s;
    }
    auto left=expression();
    if(accept("=")){auto s=std::make_unique<AssignStmt>();s->target=std::move(left);s->value=tokens_[current_].text=="("?init_list():expression();expect(";");return s;}
    auto s=std::make_unique<ExprStmt>();s->value=std::move(left);expect(";");return s;
}
ExprPtr Parser::primary(){
    ExprPtr result;
    if(accept("{")){auto array=std::make_unique<ArrayLiteralExpr>();if(!accept("}")){do{array->values.push_back(expression());}while(accept(","));expect("}");}result=std::move(array);}
    else {const auto token=tokens_[current_++];if(token.kind==TokenKind::integer){auto e=std::make_unique<LiteralExpr>();e->value=std::stoll(token.text);result=std::move(e);}else if(token.kind==TokenKind::floating){auto e=std::make_unique<LiteralExpr>();e->value=std::stod(token.text);result=std::move(e);}else if(token.kind==TokenKind::string){auto e=std::make_unique<LiteralExpr>();e->value=token.text;result=std::move(e);}else if(token.text=="true"||token.text=="false"){auto e=std::make_unique<LiteralExpr>();e->value=token.text=="true";result=std::move(e);}else if(token.text=="("){result=expression();expect(")");}else if(token.kind==TokenKind::identifier){if(accept("(")){auto e=std::make_unique<CallExpr>();e->name=token.text;if(!accept(")")){do{e->arguments.push_back(expression());}while(accept(","));expect(")");}result=std::move(e);}else{auto e=std::make_unique<NameExpr>();e->name=token.text;result=std::move(e);}}else error("expected expression");}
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
ExprPtr Parser::expression(int minimum){auto left=primary();static const std::unordered_map<std::string,int> prec{{"or",1},{"and",2},{"==",3},{"!=",3},{"<",3},{">",3},{"<=",3},{">=",3},{"=<",3},{"=>",3},{"+",4},{"-",4},{"*",5},{"/",5},{"%",5}};while(true){auto it=prec.find(tokens_[current_].text);if(it==prec.end()||it->second<minimum)break;auto op=tokens_[current_++].text;auto right=expression(it->second+1);auto e=std::make_unique<BinaryExpr>();e->op=op;e->left=std::move(left);e->right=std::move(right);left=std::move(e);}return left;}
ExprPtr Parser::init_list(){expect("(");auto result=std::make_unique<InitListExpr>();if(!accept(")")){do{result->arguments.push_back(expression());}while(accept(","));expect(")");}return result;}

void TypeChecker::check(ModuleAst& module){
    std::unordered_map<std::string,SpaceAst*> spaces;
    std::unordered_map<std::string,std::uint32_t> static_slots;std::uint32_t next_static_slot{};
    for(auto&space:module.spaces){
        if(!spaces.emplace(space.name,&space).second)throw SourceError("duplicate space: "+space.name);
        std::unordered_map<std::string,bool> member_names;
        for(const auto&member:space.members)if(!member_names.emplace(member.name,true).second)throw SourceError("duplicate member: "+space.name+"."+member.name);
        std::unordered_map<std::string,bool> method_signatures;
        for(const auto&method:space.methods){std::vector<Type>parameters;for(const auto&parameter:method.parameters)parameters.push_back(parameter.type);auto symbol=function_symbol(method.name,parameters,method.result,space.name,space.non_type);if(!method_signatures.emplace(symbol,true).second)throw SourceError("duplicate method: "+symbol);}
    }
    std::function<bool(const Type&)> known_type=[&](const Type&type){if(type.is_array())return known_type(type.element_type());return !type.is_custom()||spaces.contains(type.name);};
    for(const auto&space:module.spaces){
        for(const auto&member:space.members)if(!known_type(member.type))throw SourceError("unknown member type: "+member.type.display());
        for(const auto&method:space.methods){
            if(!known_type(method.result))throw SourceError("unknown method result type: "+method.result.display());
            for(const auto&parameter:method.parameters)if(!known_type(parameter.type))throw SourceError("unknown parameter type: "+parameter.type.display());
        }
        for(std::uint32_t index=0;index<space.members.size();++index)if(space.members[index].visibility==Visibility::static_access)static_slots.emplace(space.name+"."+space.members[index].name,next_static_slot++);
    }
    std::function<Type(Expr&)> initializer_type=[&](Expr&e)->Type{if(auto*literal=dynamic_cast<LiteralExpr*>(&e)){if(std::holds_alternative<std::int64_t>(literal->value))return e.inferred=Type::integer;if(std::holds_alternative<double>(literal->value))return e.inferred=Type::floating;if(std::holds_alternative<bool>(literal->value))return e.inferred=Type::boolean;return e.inferred=Type::string;}if(auto*array=dynamic_cast<ArrayLiteralExpr*>(&e)){if(array->values.empty())throw SourceError("cannot infer empty member initializer");auto element=initializer_type(*array->values.front());for(std::size_t n=1;n<array->values.size();++n)if(initializer_type(*array->values[n])!=element)throw SourceError("member initializer array type mismatch");return e.inferred=Type::array(element,static_cast<std::uint32_t>(array->values.size()));}if(auto*binary=dynamic_cast<BinaryExpr*>(&e)){auto left=initializer_type(*binary->left),right=initializer_type(*binary->right);if(left==Type::integer&&right==Type::integer)return e.inferred=Type::integer;if((left==Type::integer||left==Type::floating)&&(right==Type::integer||right==Type::floating))return e.inferred=Type::floating;if(left==Type::string&&right==Type::string&&binary->op=="+")return e.inferred=Type::string;}throw SourceError("member initializer must be a self-contained expression");};
    for(auto&space:module.spaces)for(auto&member:space.members)if(member.initializer&&initializer_type(*member.initializer)!=member.type)throw SourceError("member initializer type mismatch: "+space.name+"."+member.name);
    std::unordered_map<std::string,FunctionAst*> funcs;for(auto&f:module.functions)if(!funcs.emplace(f.name,&f).second)throw SourceError("duplicate function: "+f.name);if(!funcs.contains("main"))throw SourceError("missing main function");
    std::vector<FunctionAst*> checked_functions;for(auto&function:module.functions)checked_functions.push_back(&function);for(auto&space:module.spaces)for(auto&method:space.methods)checked_functions.push_back(&method);
    for(auto*function:checked_functions){auto&f=*function;if(!f.native_name.empty())continue;std::unordered_map<std::string,std::pair<Type,bool>> env;if(!f.owner.empty()&&f.visibility!=Visibility::static_access)env.emplace("self",std::pair{Type::custom(f.owner),false});for(auto&p:f.parameters)if(!env.emplace(p.name,std::pair{p.type,false}).second)throw SourceError("duplicate parameter: "+p.name);bool returned=false;
        std::function<Type(Expr&)> expr=[&](Expr&e)->Type{
            if(auto*x=dynamic_cast<LiteralExpr*>(&e)){if(std::holds_alternative<std::int64_t>(x->value))return e.inferred=Type::integer;if(std::holds_alternative<double>(x->value))return e.inferred=Type::floating;if(std::holds_alternative<bool>(x->value))return e.inferred=Type::boolean;return e.inferred=Type::string;}
            if(auto*x=dynamic_cast<NameExpr*>(&e)){auto i=env.find(x->name);if(i==env.end())throw SourceError("undefined variable: "+x->name);return e.inferred=i->second.first;}
            if(auto*x=dynamic_cast<CallExpr*>(&e)){
                if(auto space_it=spaces.find(x->name);space_it!=spaces.end()){
                    auto&space=*space_it->second;
                    if(space.non_type)throw SourceError("space is not a constructible type: "+space.name);
                    std::vector<Type>parameter_types;for(auto&argument:x->arguments)parameter_types.push_back(expr(*argument));FunctionAst* init{};
                    for(auto&method:space.methods){if(method.name!="init"||method.visibility!=Visibility::public_access||method.parameters.size()!=parameter_types.size())continue;bool matches=true;for(std::size_t n=0;n<parameter_types.size();++n)matches=matches&&method.parameters[n].type==parameter_types[n];if(matches){if(init)throw SourceError("ambiguous init overload: "+space.name);init=&method;}}
                    if(!init)throw SourceError("no matching public init: "+space.name);
                    x->constructs_space=true;x->member_count=static_cast<std::uint32_t>(std::count_if(space.members.begin(),space.members.end(),[](const SpaceMember&member){return member.visibility!=Visibility::static_access;}));x->resolved_symbol=function_symbol(init->name,parameter_types,init->result,space.name,space.non_type);return e.inferred=Type::custom(space.name);
                }
                auto i=funcs.find(x->name);if(i==funcs.end())throw SourceError("undefined function: "+x->name);if(i->second->parameters.size()!=x->arguments.size())throw SourceError("argument count mismatch: "+x->name);for(std::size_t n=0;n<x->arguments.size();++n)if(expr(*x->arguments[n])!=i->second->parameters[n].type)throw SourceError("argument type mismatch: "+x->name);return e.inferred=i->second->result;
            }
            if(auto*x=dynamic_cast<MethodCallExpr*>(&e)){
                Type owner;bool space_access=false;if(auto*name=dynamic_cast<NameExpr*>(x->receiver.get());name&&spaces.contains(name->name)){owner=Type::custom(name->name);space_access=true;x->receiver->inferred=owner;}else owner=expr(*x->receiver);if(owner.is_array()&&x->name=="size"&&x->arguments.empty()&&!x->scope_access){x->resolved_symbol="$array.size";return e.inferred=Type::integer;}if(space_access!=x->scope_access)throw SourceError(space_access?"space access requires '::'":"instance access requires '.'");if(!owner.is_custom())throw SourceError("method call requires a space object");auto space_it=spaces.find(owner.name);if(space_it==spaces.end())throw SourceError("unknown space type: "+owner.name);
                std::vector<Type>argument_types;for(auto&argument:x->arguments)argument_types.push_back(expr(*argument));
                FunctionAst* selected{};for(auto&method:space_it->second->methods){if(method.name!=x->name||method.parameters.size()!=argument_types.size()||(space_access!=(method.visibility==Visibility::static_access)))continue;bool matches=true;for(std::size_t n=0;n<argument_types.size();++n)matches=matches&&method.parameters[n].type==argument_types[n];if(matches){if(selected)throw SourceError("ambiguous method call: "+owner.name+"."+x->name);selected=&method;}}
                if(!selected)throw SourceError("no matching method: "+owner.name+"."+x->name);if(selected->visibility==Visibility::private_access&&f.owner!=owner.name)throw SourceError("private method access: "+owner.name+"."+x->name);if(space_access&&selected->visibility!=Visibility::static_access)throw SourceError("instance method requires an object: "+owner.name+"."+x->name);if(!space_access&&selected->visibility==Visibility::static_access)throw SourceError("static method requires space access: "+owner.name+"."+x->name);
                x->static_call=space_access;x->resolved_symbol=function_symbol(selected->name,argument_types,selected->result,owner.name,space_it->second->non_type);return e.inferred=selected->result;
            }
            if(auto*x=dynamic_cast<ArrayLiteralExpr*>(&e)){if(x->values.empty())throw SourceError("cannot infer empty array type");auto element=expr(*x->values.front());for(std::size_t n=1;n<x->values.size();++n)if(expr(*x->values[n])!=element)throw SourceError("array elements must have one type");return e.inferred=Type::array(element,static_cast<std::uint32_t>(x->values.size()));}
            if(auto*x=dynamic_cast<IndexExpr*>(&e)){auto container=expr(*x->value);if(!container.is_array())throw SourceError("indexing requires an array");if(expr(*x->index)!=Type::integer)throw SourceError("array index must be int");return e.inferred=container.element_type();}
            if(auto*x=dynamic_cast<SizeExpr*>(&e)){if(!expr(*x->value).is_array())throw SourceError("size() requires an array");return e.inferred=Type::integer;}
            if(auto*x=dynamic_cast<MemberExpr*>(&e)){
                Type owner;bool space_access=false;if(auto*name=dynamic_cast<NameExpr*>(x->value.get());name&&spaces.contains(name->name)){owner=Type::custom(name->name);space_access=true;x->value->inferred=owner;}else owner=expr(*x->value);if(space_access!=x->scope_access)throw SourceError(space_access?"space access requires '::'":"instance access requires '.'");if(!owner.is_custom())throw SourceError("member access requires a space object");
                auto space_it=spaces.find(owner.name);if(space_it==spaces.end())throw SourceError("unknown space type: "+owner.name);
                auto&members=space_it->second->members;auto member=std::find_if(members.begin(),members.end(),[&](const SpaceMember&candidate){return candidate.name==x->name;});
                if(member==members.end())throw SourceError("unknown member: "+owner.name+"."+x->name);
                if(member->visibility==Visibility::private_access&&f.owner!=owner.name)throw SourceError("private member access: "+owner.name+"."+x->name);
                if(space_access&&member->visibility!=Visibility::static_access)throw SourceError("instance member requires an object: "+owner.name+"."+x->name);if(!space_access&&member->visibility==Visibility::static_access)throw SourceError("static member requires space access: "+owner.name+"."+x->name);
                x->static_member=space_access;x->member_index=space_access?static_slots.at(owner.name+"."+x->name):static_cast<std::uint32_t>(std::count_if(members.begin(),member,[](const SpaceMember&candidate){return candidate.visibility!=Visibility::static_access;}));return e.inferred=member->type;
            }
            auto*x=dynamic_cast<BinaryExpr*>(&e);auto l=expr(*x->left),r=expr(*x->right);if(x->op=="=="||x->op=="!="||x->op=="<"||x->op==">"||x->op=="<="||x->op==">="||x->op=="=<"||x->op=="=>")return e.inferred=Type::boolean;if(l==Type::string&&r==Type::string&&x->op=="+")return e.inferred=Type::string;if((l==Type::integer||l==Type::floating)&&(r==Type::integer||r==Type::floating))return e.inferred=(l==Type::floating||r==Type::floating||x->op=="/")?Type::floating:Type::integer;throw SourceError("invalid binary operand types");
        };
        std::function<void(std::vector<StmtPtr>&,int,int)> stmts;
        stmts=[&](std::vector<StmtPtr>&body,int loop_depth,int switch_depth){for(auto&s:body){
            if(auto*x=dynamic_cast<VariableStmt*>(s.get())){if(env.contains(x->name))throw SourceError("duplicate variable: "+x->name);if(x->type==Type::void_type)throw SourceError("variable cannot have void type: "+x->name);if(!known_type(x->type))throw SourceError("unknown variable type: "+x->type.display());if(x->type.is_custom()&&spaces.at(x->type.name)->non_type)throw SourceError("non-type space cannot be used as a value type: "+x->type.name);if(x->initializer&&expr(*x->initializer)!=x->type)throw SourceError("initializer type mismatch: "+x->name);env.emplace(x->name,std::pair{x->type,x->constant});}
            else if(auto*x=dynamic_cast<AssignStmt*>(s.get())){
                Type target_type;
                if(auto*name=dynamic_cast<NameExpr*>(x->target.get())){auto i=env.find(name->name);if(i==env.end())throw SourceError("undefined variable: "+name->name);if(i->second.second)throw SourceError("cannot assign const: "+name->name);target_type=i->second.first;x->target->inferred=target_type;}
                else if(auto*member=dynamic_cast<MemberExpr*>(x->target.get())){target_type=expr(*member);auto owner=member->value->inferred;const auto&members=spaces.at(owner.name)->members;auto layout=std::find_if(members.begin(),members.end(),[&](const SpaceMember&candidate){return candidate.name==member->name;});if(layout->constant)throw SourceError("cannot assign const member: "+owner.name+"."+member->name);}
                else if(auto*index=dynamic_cast<IndexExpr*>(x->target.get()))target_type=expr(*index);
                else throw SourceError("invalid assignment target");
                if(auto*init=dynamic_cast<InitListExpr*>(x->value.get())){
                    if(!target_type.is_custom())throw SourceError("delayed initialization requires a space variable");auto&space=*spaces.at(target_type.name);std::vector<Type>types;for(auto&argument:init->arguments)types.push_back(expr(*argument));FunctionAst* selected{};for(auto&method:space.methods){if(method.name!="init"||method.visibility!=Visibility::public_access||method.parameters.size()!=types.size())continue;bool matches=true;for(std::size_t n=0;n<types.size();++n)matches=matches&&method.parameters[n].type==types[n];if(matches){if(selected)throw SourceError("ambiguous init overload: "+space.name);selected=&method;}}if(!selected)throw SourceError("no matching public init: "+space.name);init->space_name=space.name;init->member_count=static_cast<std::uint32_t>(std::count_if(space.members.begin(),space.members.end(),[](const SpaceMember&member){return member.visibility!=Visibility::static_access;}));init->resolved_symbol=function_symbol(selected->name,types,selected->result,space.name,space.non_type);init->inferred=target_type;
                }else if(expr(*x->value)!=target_type)throw SourceError("assignment type mismatch");
            }
            else if(auto*x=dynamic_cast<ReturnStmt*>(s.get())){if(f.result==Type::void_type){if(x->value)throw SourceError("void function cannot return a value: "+f.name);}else{if(!x->value||expr(*x->value)!=f.result)throw SourceError("return type mismatch: "+f.name);}returned=true;}
            else if(auto*x=dynamic_cast<ExprStmt*>(s.get()))(void)expr(*x->value);
            else if(auto*x=dynamic_cast<IfStmt*>(s.get())){if(expr(*x->condition)!=Type::boolean)throw SourceError("if condition must be bool");stmts(x->then_body,loop_depth,switch_depth);stmts(x->else_body,loop_depth,switch_depth);}
            else if(auto*x=dynamic_cast<WhileStmt*>(s.get())){if(expr(*x->condition)!=Type::boolean)throw SourceError("while condition must be bool");stmts(x->body,loop_depth+1,switch_depth);}
            else if(auto*x=dynamic_cast<LoopStmt*>(s.get()))stmts(x->body,loop_depth+1,switch_depth);
            else if(dynamic_cast<BreakStmt*>(s.get())){if(loop_depth==0&&switch_depth==0)throw SourceError("break outside loop or switch");}
            else if(dynamic_cast<ContinueStmt*>(s.get())){if(loop_depth==0)throw SourceError("continue outside loop");}
            else if(auto*x=dynamic_cast<SwitchStmt*>(s.get())){auto choice=expr(*x->value);for(auto&item:x->cases){if(expr(*item.value)!=choice)throw SourceError("switch case type mismatch");stmts(item.body,loop_depth,switch_depth+1);}stmts(x->default_body,loop_depth,switch_depth+1);}
        }};stmts(f.body,0,0);if(f.result!=Type::void_type&&!returned)throw SourceError("function requires return: "+f.name);}
}

bytecode::Program Compiler::compile(ModuleAst& module){bytecode::Program out;
    std::unordered_map<std::string,SpaceAst*> spaces;std::unordered_map<std::string,std::uint32_t> static_slots;std::uint32_t next_static_slot{};for(auto&space:module.spaces){spaces.emplace(space.name,&space);for(auto&member:space.members)if(member.visibility==Visibility::static_access)static_slots.emplace(space.name+"."+member.name,next_static_slot++);}
    std::vector<FunctionAst*> units;for(auto&function:module.functions)units.push_back(&function);for(auto&space:module.spaces)for(auto&method:space.methods)units.push_back(&method);std::unordered_map<std::string,std::uint32_t> fn_index;for(std::uint32_t i=0;i<units.size();++i){auto&function=*units[i];std::vector<Type>types;for(const auto&parameter:function.parameters)types.push_back(parameter.type);auto symbol=function_symbol(function.name,types,function.result,function.owner,function.non_type_owner);if(!fn_index.emplace(symbol,i).second)throw SourceError("duplicate compiled symbol: "+symbol);if(function.owner.empty())fn_index.emplace(function.name,i);}out.entry_function=fn_index.at("main");
    for(auto*unit:units){auto&f=*unit;auto start=static_cast<std::uint32_t>(out.code.size());std::unordered_map<std::string,std::uint32_t> locals;if(!f.owner.empty()&&f.visibility!=Visibility::static_access)locals["self"]=static_cast<std::uint32_t>(locals.size());for(auto&p:f.parameters)locals[p.name]=static_cast<std::uint32_t>(locals.size());if(!f.native_name.empty()){std::vector<Type>parameter_types;for(const auto&parameter:f.parameters)parameter_types.push_back(parameter.type);auto symbol=function_symbol(f.name,parameter_types,f.result,f.owner,f.non_type_owner);auto has_self=!f.owner.empty()&&f.visibility!=Visibility::static_access;out.strings.push_back(f.name);out.strings.push_back(symbol);out.functions.push_back({f.name,std::move(symbol),static_cast<std::uint32_t>(f.result),static_cast<std::uint32_t>(f.parameters.size()+(has_self?1:0)),static_cast<std::uint32_t>(locals.size()),16,start,0,native_flag|native_id(f.native_name)});continue;}
        std::function<void(Expr&)> expr=[&](Expr&e){
            if(auto*x=dynamic_cast<LiteralExpr*>(&e)){out.constants.push_back(x->value);out.code.push_back({bytecode::OpCode::constant,0,0,static_cast<std::uint32_t>(out.constants.size()-1)});return;}
            if(auto*x=dynamic_cast<NameExpr*>(&e)){out.code.push_back({bytecode::OpCode::load_local,0,0,locals.at(x->name)});return;}
            if(auto*x=dynamic_cast<CallExpr*>(&e)){
                if(x->constructs_space){
                    auto name=std::find(out.strings.begin(),out.strings.end(),x->name);std::uint32_t index;
                    if(name==out.strings.end()){index=static_cast<std::uint32_t>(out.strings.size());out.strings.push_back(x->name);}else index=static_cast<std::uint32_t>(std::distance(out.strings.begin(),name));
                    auto temporary=static_cast<std::uint32_t>(locals.size());locals["$object"+std::to_string(temporary)]=temporary;
                    out.code.push_back({bytecode::OpCode::new_object,0,0,index,x->member_count});out.code.push_back({bytecode::OpCode::store_local,0,0,temporary});std::uint32_t member_index{};for(auto&member:spaces.at(x->name)->members){if(member.visibility==Visibility::static_access)continue;if(member.initializer){out.code.push_back({bytecode::OpCode::load_local,0,0,temporary});expr(*member.initializer);out.code.push_back({bytecode::OpCode::store_member,0,0,member_index});out.code.push_back({bytecode::OpCode::pop});}++member_index;}out.code.push_back({bytecode::OpCode::load_local,0,0,temporary});
                    for(auto&argument:x->arguments)expr(*argument);out.code.push_back({bytecode::OpCode::call,0,0,fn_index.at(x->resolved_symbol),static_cast<std::uint32_t>(x->arguments.size()+1)});out.code.push_back({bytecode::OpCode::pop});out.code.push_back({bytecode::OpCode::load_local,0,0,temporary});return;
                }
                for(auto&a:x->arguments)expr(*a);out.code.push_back({bytecode::OpCode::call,0,0,fn_index.at(x->name),static_cast<std::uint32_t>(x->arguments.size())});return;
            }
            if(auto*x=dynamic_cast<InitListExpr*>(&e)){auto name=std::find(out.strings.begin(),out.strings.end(),x->space_name);std::uint32_t index;if(name==out.strings.end()){index=static_cast<std::uint32_t>(out.strings.size());out.strings.push_back(x->space_name);}else index=static_cast<std::uint32_t>(std::distance(out.strings.begin(),name));auto temporary=static_cast<std::uint32_t>(locals.size());locals["$object"+std::to_string(temporary)]=temporary;out.code.push_back({bytecode::OpCode::new_object,0,0,index,x->member_count});out.code.push_back({bytecode::OpCode::store_local,0,0,temporary});std::uint32_t member_index{};for(auto&member:spaces.at(x->space_name)->members){if(member.visibility==Visibility::static_access)continue;if(member.initializer){out.code.push_back({bytecode::OpCode::load_local,0,0,temporary});expr(*member.initializer);out.code.push_back({bytecode::OpCode::store_member,0,0,member_index});out.code.push_back({bytecode::OpCode::pop});}++member_index;}out.code.push_back({bytecode::OpCode::load_local,0,0,temporary});for(auto&argument:x->arguments)expr(*argument);out.code.push_back({bytecode::OpCode::call,0,0,fn_index.at(x->resolved_symbol),static_cast<std::uint32_t>(x->arguments.size()+1)});out.code.push_back({bytecode::OpCode::pop});out.code.push_back({bytecode::OpCode::load_local,0,0,temporary});return;}
            if(auto*x=dynamic_cast<MethodCallExpr*>(&e)){if(x->resolved_symbol=="$array.size"){expr(*x->receiver);out.code.push_back({bytecode::OpCode::array_size});return;}if(!x->static_call)expr(*x->receiver);for(auto&argument:x->arguments)expr(*argument);out.code.push_back({bytecode::OpCode::call,0,0,fn_index.at(x->resolved_symbol),static_cast<std::uint32_t>(x->arguments.size()+(x->static_call?0:1))});return;}
            if(auto*x=dynamic_cast<ArrayLiteralExpr*>(&e)){for(auto&value:x->values)expr(*value);out.code.push_back({bytecode::OpCode::make_array,0,0,static_cast<std::uint32_t>(x->values.size())});return;}
            if(auto*x=dynamic_cast<IndexExpr*>(&e)){expr(*x->value);expr(*x->index);out.code.push_back({bytecode::OpCode::load_index});return;}
            if(auto*x=dynamic_cast<SizeExpr*>(&e)){expr(*x->value);out.code.push_back({bytecode::OpCode::array_size});return;}
            if(auto*x=dynamic_cast<MemberExpr*>(&e)){if(x->static_member)out.code.push_back({bytecode::OpCode::load_static,0,0,x->member_index});else{expr(*x->value);out.code.push_back({bytecode::OpCode::load_member,0,0,x->member_index});}return;}
            auto*x=dynamic_cast<BinaryExpr*>(&e);expr(*x->left);expr(*x->right);static const std::unordered_map<std::string,bytecode::OpCode>ops{{"+",bytecode::OpCode::add},{"-",bytecode::OpCode::subtract},{"*",bytecode::OpCode::multiply},{"/",bytecode::OpCode::divide},{"%",bytecode::OpCode::modulo},{"==",bytecode::OpCode::equal},{"!=",bytecode::OpCode::not_equal},{"<",bytecode::OpCode::less},{">",bytecode::OpCode::greater},{"<=",bytecode::OpCode::less_equal},{"=<",bytecode::OpCode::less_equal},{">=",bytecode::OpCode::greater_equal},{"=>",bytecode::OpCode::greater_equal}};out.code.push_back({ops.at(x->op)});
        };
        struct Control { std::vector<std::size_t> breaks; std::optional<std::uint32_t> continue_target; };
        std::vector<Control> controls; std::function<void(std::vector<StmtPtr>&)> stmts;
        auto patch_breaks=[&](Control&control,std::uint32_t target){for(auto position:control.breaks)out.code[position].a=target;};
        stmts=[&](std::vector<StmtPtr>&body){for(auto&s:body){
            if(auto*x=dynamic_cast<VariableStmt*>(s.get())){auto slot=static_cast<std::uint32_t>(locals.size());locals[x->name]=slot;if(x->initializer){expr(*x->initializer);out.code.push_back({bytecode::OpCode::store_local,0,0,slot});}}
            else if(auto*x=dynamic_cast<AssignStmt*>(s.get())){
                if(auto*name=dynamic_cast<NameExpr*>(x->target.get())){expr(*x->value);out.code.push_back({bytecode::OpCode::store_local,0,0,locals.at(name->name)});}
                else if(auto*member=dynamic_cast<MemberExpr*>(x->target.get())){if(member->static_member){expr(*x->value);out.code.push_back({bytecode::OpCode::store_static,0,0,member->member_index});}else{expr(*member->value);expr(*x->value);out.code.push_back({bytecode::OpCode::store_member,0,0,member->member_index});}out.code.push_back({bytecode::OpCode::pop});}
                else if(auto*index=dynamic_cast<IndexExpr*>(x->target.get())){expr(*index->value);expr(*index->index);expr(*x->value);out.code.push_back({bytecode::OpCode::store_index});out.code.push_back({bytecode::OpCode::pop});}
            }
            else if(auto*x=dynamic_cast<ReturnStmt*>(s.get())){if(x->value){expr(*x->value);out.code.push_back({bytecode::OpCode::return_value});}else out.code.push_back({bytecode::OpCode::return_void});}
            else if(auto*x=dynamic_cast<ExprStmt*>(s.get())){expr(*x->value);out.code.push_back({bytecode::OpCode::pop});}
            else if(auto*x=dynamic_cast<IfStmt*>(s.get())){expr(*x->condition);auto jf=out.code.size();out.code.push_back({bytecode::OpCode::jump_if_false});stmts(x->then_body);auto je=out.code.size();out.code.push_back({bytecode::OpCode::jump});out.code[jf].a=static_cast<std::uint32_t>(out.code.size());stmts(x->else_body);out.code[je].a=static_cast<std::uint32_t>(out.code.size());}
            else if(auto*x=dynamic_cast<WhileStmt*>(s.get())){auto begin=static_cast<std::uint32_t>(out.code.size());expr(*x->condition);auto finish=out.code.size();out.code.push_back({bytecode::OpCode::jump_if_false});controls.push_back({{},begin});stmts(x->body);out.code.push_back({bytecode::OpCode::jump,0,0,begin});auto target=static_cast<std::uint32_t>(out.code.size());out.code[finish].a=target;patch_breaks(controls.back(),target);controls.pop_back();}
            else if(auto*x=dynamic_cast<LoopStmt*>(s.get())){auto begin=static_cast<std::uint32_t>(out.code.size());controls.push_back({{},begin});stmts(x->body);out.code.push_back({bytecode::OpCode::jump,0,0,begin});auto target=static_cast<std::uint32_t>(out.code.size());patch_breaks(controls.back(),target);controls.pop_back();}
            else if(dynamic_cast<BreakStmt*>(s.get())){auto position=out.code.size();out.code.push_back({bytecode::OpCode::jump});controls.back().breaks.push_back(position);}
            else if(dynamic_cast<ContinueStmt*>(s.get())){auto it=std::find_if(controls.rbegin(),controls.rend(),[](const Control&c){return c.continue_target.has_value();});out.code.push_back({bytecode::OpCode::jump,0,0,it->continue_target.value()});}
            else if(auto*x=dynamic_cast<SwitchStmt*>(s.get())){auto slot=static_cast<std::uint32_t>(locals.size());locals["$switch"+std::to_string(slot)]=slot;expr(*x->value);out.code.push_back({bytecode::OpCode::store_local,0,0,slot});controls.push_back({{},std::nullopt});std::vector<std::size_t>end_jumps;for(auto&item:x->cases){out.code.push_back({bytecode::OpCode::load_local,0,0,slot});expr(*item.value);out.code.push_back({bytecode::OpCode::equal});auto next=out.code.size();out.code.push_back({bytecode::OpCode::jump_if_false});stmts(item.body);end_jumps.push_back(out.code.size());out.code.push_back({bytecode::OpCode::jump});out.code[next].a=static_cast<std::uint32_t>(out.code.size());}stmts(x->default_body);auto target=static_cast<std::uint32_t>(out.code.size());for(auto position:end_jumps)out.code[position].a=target;patch_breaks(controls.back(),target);controls.pop_back();}
        }};if(f.name=="main"&&f.owner.empty())for(auto&space:module.spaces)for(auto&member:space.members)if(member.visibility==Visibility::static_access&&member.initializer){expr(*member.initializer);out.code.push_back({bytecode::OpCode::store_static,0,0,static_slots.at(space.name+"."+member.name)});out.code.push_back({bytecode::OpCode::pop});}stmts(f.body);if(f.result==Type::void_type&&(out.code.size()==start||out.code.back().opcode!=bytecode::OpCode::return_void))out.code.push_back({bytecode::OpCode::return_void});std::vector<Type>parameter_types;for(const auto&p:f.parameters)parameter_types.push_back(p.type);auto symbol=function_symbol(f.name,parameter_types,f.result,f.owner,f.non_type_owner);out.strings.push_back(f.name);out.strings.push_back(symbol);auto has_self=!f.owner.empty()&&f.visibility!=Visibility::static_access;out.functions.push_back({f.name,std::move(symbol),static_cast<std::uint32_t>(f.result),static_cast<std::uint32_t>(f.parameters.size()+(has_self?1:0)),static_cast<std::uint32_t>(locals.size()),64,start,static_cast<std::uint32_t>(out.code.size()-start),has_self?1u:0u});}
    return out;}

static double number(const Value&v){if(auto*i=std::get_if<std::int64_t>(&v))return static_cast<double>(*i);if(auto*f=std::get_if<double>(&v))return *f;throw SourceError("numeric value required");}
VirtualMachine::VirtualMachine(bytecode::Program p):program_(std::move(p)){}
Value VirtualMachine::call(std::string_view name,const std::vector<Value>&args){for(std::uint32_t i=0;i<program_.functions.size();++i)if(program_.functions[i].name==name)return execute(i,args);throw SourceError("unknown function");}
Value VirtualMachine::execute_native(std::uint32_t id,const std::vector<Value>&args){
    const auto&name=native_names().at(id);auto object=[](const Value&value){auto result=std::get_if<std::shared_ptr<ObjectValue>>(&value);if(!result||!*result)throw SourceError("native function requires an object");return *result;};auto text=[&](const Value&value)->const std::string&{auto result=object(value);if(result->type_name!="string")throw SourceError("string object required");return result->native_state;};auto make_string=[](std::string value)->Value{auto result=std::make_shared<ObjectValue>();result->type_name="string";result->native_state=std::move(value);return result;};
    if(name=="string.init"){auto self=object(args.at(0));self->native_state=std::get<std::string>(args.at(1));return std::int64_t{0};}if(name=="string.size")return static_cast<std::int64_t>(text(args.at(0)).size());if(name=="string.index"){const auto&value=text(args.at(0));auto index=std::get<std::int64_t>(args.at(1));if(index<0||static_cast<std::size_t>(index)>=value.size())throw SourceError("string index out of bounds");return std::string(1,value[static_cast<std::size_t>(index)]);}if(name=="string.paste")return make_string(text(args.at(0))+text(args.at(1)));if(name=="string.int_str")return make_string(std::to_string(std::get<std::int64_t>(args.at(0))));
    if(name=="file.init"){native_file_path_=std::get<std::string>(args.at(0));std::ofstream stream(native_file_path_,std::ios::app);if(!stream)throw SourceError("cannot initialize file: "+native_file_path_.string());return std::int64_t{0};}if(name.starts_with("file.")&&native_file_path_.empty())throw SourceError("file is not initialized");if(name=="file.read"){std::ifstream stream(native_file_path_,std::ios::binary);if(!stream)throw SourceError("cannot read file");return make_string(std::string(std::istreambuf_iterator<char>(stream),{}));}if(name=="file.write"||name=="file.overwrite"){const auto&value=text(args.at(0));std::ofstream stream(native_file_path_,std::ios::binary|(name=="file.write"?std::ios::app:std::ios::trunc));if(!stream)throw SourceError("cannot write file");stream.write(value.data(),static_cast<std::streamsize>(value.size()));return static_cast<std::int64_t>(value.size());}if(name=="file.size")return static_cast<std::int64_t>(std::filesystem::file_size(native_file_path_));if(name=="file.binary"){std::ifstream stream(native_file_path_,std::ios::binary);std::string value(std::istreambuf_iterator<char>(stream),{});return value.find('\0')!=std::string::npos;}if(name=="file.bread"){std::ifstream stream(native_file_path_,std::ios::binary);auto result=std::make_shared<ArrayValue>();for(char value;stream.get(value);)result->elements.emplace_back(static_cast<std::int64_t>(static_cast<unsigned char>(value)));return result;}if(name=="file.bwrite"||name=="file.boverwrite"){auto array=std::get<std::shared_ptr<ArrayValue>>(args.at(0));std::ofstream stream(native_file_path_,std::ios::binary|(name=="file.bwrite"?std::ios::app:std::ios::trunc));for(const auto&item:array->elements){auto value=std::get<std::int64_t>(item);if(value<0||value>255)throw SourceError("byte value out of range");stream.put(static_cast<char>(value));}return static_cast<std::int64_t>(array->elements.size());}
    if(name=="oiput.printf"){const auto&value=text(args.at(0));std::cout<<value;return static_cast<std::int64_t>(value.size());}if(name=="oiput.input"){std::cout<<text(args.at(0));std::string value;std::getline(std::cin,value);return make_string(std::move(value));}
    if(name=="cpp.abs")return std::abs(std::get<std::int64_t>(args.at(0)));if(name=="cpp.sqrt")return std::sqrt(std::get<double>(args.at(0)));if(name=="cpp.pow")return std::pow(std::get<double>(args.at(0)),std::get<double>(args.at(1)));if(name=="cpp.min")return std::min(std::get<std::int64_t>(args.at(0)),std::get<std::int64_t>(args.at(1)));if(name=="cpp.max")return std::max(std::get<std::int64_t>(args.at(0)),std::get<std::int64_t>(args.at(1)));if(name=="cpp.to_string")return std::to_string(std::get<std::int64_t>(args.at(0)));if(name=="cpp.stoi")return std::stoll(std::get<std::string>(args.at(0)));if(name=="cpp.stod")return std::stod(std::get<std::string>(args.at(0)));
    if(name.starts_with("object.convert.")){auto split=name.rfind('.');auto target=name.substr(split+1);Value value=args.at(0);std::string string_value;if(auto*raw=std::get_if<std::string>(&value))string_value=*raw;else if(auto*raw=std::get_if<std::shared_ptr<ObjectValue>>(&value))string_value=(*raw)->native_state;else if(auto*raw=std::get_if<std::int64_t>(&value))string_value=std::to_string(*raw);else if(auto*raw=std::get_if<double>(&value))string_value=std::to_string(*raw);else if(auto*raw=std::get_if<bool>(&value))string_value=*raw?"true":"false";if(target=="string")return make_string(string_value);if(target=="str")return string_value;if(target=="int"||target=="byte")return std::stoll(string_value);if(target=="float")return std::stod(string_value);if(target=="bool")return string_value=="true";}
    throw SourceError("unsupported native function: "+name);
}
Value VirtualMachine::execute(std::uint32_t fi,const std::vector<Value>&args){
    const auto&f=program_.functions.at(fi);if(args.size()!=f.parameter_count)throw SourceError("argument count mismatch");if((f.flags&native_flag)!=0)return execute_native(f.flags&~native_flag,args);
    std::vector<Value>locals(f.local_count);std::copy(args.begin(),args.end(),locals.begin());std::vector<Value>stack;
    auto pop=[&](){if(stack.empty())throw SourceError("stack underflow");auto value=std::move(stack.back());stack.pop_back();return value;};
    auto constant=[&](std::uint32_t index)->Value{return std::visit([](const auto&value)->Value{return value;},program_.constants.at(index));};
    auto array_of=[](const Value&value){auto pointer=std::get_if<std::shared_ptr<ArrayValue>>(&value);if(!pointer||!*pointer)throw SourceError("array value required");return *pointer;};
    auto object_of=[](const Value&value){auto pointer=std::get_if<std::shared_ptr<ObjectValue>>(&value);if(!pointer||!*pointer)throw SourceError("object value required");return *pointer;};
    auto index_of=[](const Value&value){auto pointer=std::get_if<std::int64_t>(&value);if(!pointer||*pointer<0)throw SourceError("array index must be a non-negative int");return static_cast<std::size_t>(*pointer);};
    std::uint32_t pc=f.code_offset;
    while(pc<f.code_offset+f.code_count){auto i=program_.code.at(pc++);switch(i.opcode){
        case bytecode::OpCode::constant:stack.push_back(constant(i.a));break;
        case bytecode::OpCode::load_local:stack.push_back(locals.at(i.a));break;
        case bytecode::OpCode::store_local:locals.at(i.a)=pop();break;
        case bytecode::OpCode::pop:(void)pop();break;
        case bytecode::OpCode::make_array:{auto result=std::make_shared<ArrayValue>();result->elements.resize(i.a);for(std::size_t n=i.a;n-->0;)result->elements[n]=pop();stack.push_back(result);break;}
        case bytecode::OpCode::load_index:{auto index=index_of(pop());auto array=array_of(pop());if(index>=array->elements.size())throw SourceError("array index out of bounds");stack.push_back(array->elements[index]);break;}
        case bytecode::OpCode::store_index:{auto value=pop();auto index=index_of(pop());auto array=array_of(pop());if(index>=array->elements.size())throw SourceError("array index out of bounds");array->elements[index]=value;stack.push_back(std::move(value));break;}
        case bytecode::OpCode::array_size:{auto array=array_of(pop());stack.push_back(static_cast<std::int64_t>(array->elements.size()));break;}
        case bytecode::OpCode::new_object:{auto object=std::make_shared<ObjectValue>();object->type_name=program_.strings.at(i.a);object->members.resize(i.b);stack.push_back(object);break;}
        case bytecode::OpCode::load_member:{auto object=object_of(pop());if(i.a>=object->members.size())throw SourceError("object member index out of bounds");stack.push_back(object->members[i.a]);break;}
        case bytecode::OpCode::store_member:{auto value=pop();auto object=object_of(pop());if(i.a>=object->members.size())throw SourceError("object member index out of bounds");object->members[i.a]=value;stack.push_back(std::move(value));break;}
        case bytecode::OpCode::load_static:if(i.a>=statics_.size())throw SourceError("static member is not initialized");stack.push_back(statics_[i.a]);break;
        case bytecode::OpCode::store_static:{auto value=pop();if(i.a>=statics_.size())statics_.resize(static_cast<std::size_t>(i.a)+1);statics_[i.a]=value;stack.push_back(std::move(value));break;}
        case bytecode::OpCode::call:{std::vector<Value>values(i.b);for(std::size_t n=i.b;n-->0;)values[n]=pop();stack.push_back(execute(i.a,values));break;}
        case bytecode::OpCode::jump:pc=i.a;break;
        case bytecode::OpCode::jump_if_false:{auto value=pop();if(!std::get<bool>(value))pc=i.a;break;}
        case bytecode::OpCode::return_value:return pop();
        case bytecode::OpCode::return_void:return std::monostate{};
        default:{auto right=pop(),left=pop();if(i.opcode==bytecode::OpCode::add&&std::holds_alternative<std::string>(left)){stack.push_back(std::get<std::string>(left)+std::get<std::string>(right));break;}double a=number(left),b=number(right);bool integral=std::holds_alternative<std::int64_t>(left)&&std::holds_alternative<std::int64_t>(right);switch(i.opcode){case bytecode::OpCode::add:stack.push_back(integral?Value{static_cast<std::int64_t>(a+b)}:Value{a+b});break;case bytecode::OpCode::subtract:stack.push_back(integral?Value{static_cast<std::int64_t>(a-b)}:Value{a-b});break;case bytecode::OpCode::multiply:stack.push_back(integral?Value{static_cast<std::int64_t>(a*b)}:Value{a*b});break;case bytecode::OpCode::divide:stack.push_back(a/b);break;case bytecode::OpCode::modulo:stack.push_back(static_cast<std::int64_t>(a)%static_cast<std::int64_t>(b));break;case bytecode::OpCode::equal:stack.push_back(a==b);break;case bytecode::OpCode::not_equal:stack.push_back(a!=b);break;case bytecode::OpCode::less:stack.push_back(a<b);break;case bytecode::OpCode::less_equal:stack.push_back(a<=b);break;case bytecode::OpCode::greater:stack.push_back(a>b);break;case bytecode::OpCode::greater_equal:stack.push_back(a>=b);break;default:throw SourceError("unsupported opcode");}}
    }}throw SourceError("function ended without return");
}
bytecode::Program compile_source(std::string_view source){Parser p(Lexer(source).scan());auto ast=p.parse();for(const auto&name:ast.imports){if(name=="std")install_std(ast);else if(name=="cpp")install_cpp(ast);else throw SourceError("external imports require compile_file");}TypeChecker{}.check(ast);return Compiler{}.compile(ast);}
bytecode::Program compile_file(const std::filesystem::path& source,const std::vector<std::filesystem::path>&library_paths){
    enum class Visit{visiting,done};std::unordered_map<std::string,Visit> visits;ModuleAst linked;
    auto read=[](const std::filesystem::path&path){std::ifstream input(path,std::ios::binary);if(!input)throw SourceError("cannot open source file: "+path.string());std::ostringstream text;text<<input.rdbuf();return text.str();};
    std::function<void(const std::filesystem::path&,bool)> load;
    load=[&](const std::filesystem::path&path,bool root){auto absolute=std::filesystem::weakly_canonical(path);auto key=absolute.generic_string();if(auto state=visits.find(key);state!=visits.end()){if(state->second==Visit::visiting)throw SourceError("circular import detected at: "+key);return;}visits.emplace(key,Visit::visiting);Parser parser(Lexer(read(absolute)).scan());auto module=parser.parse();if(!root&&!module.exported)throw SourceError("imported library does not begin with export: "+key);
        for(const auto&name:module.imports){if(name=="std"){install_std(linked);continue;}if(name=="cpp"){install_cpp(linked);continue;}std::vector<std::filesystem::path>candidates{absolute.parent_path()/(name+".lang")};for(const auto&directory:library_paths)candidates.push_back(directory/(name+".lang"));auto found=std::find_if(candidates.begin(),candidates.end(),[](const auto&candidate){return std::filesystem::is_regular_file(candidate);});if(found==candidates.end())throw SourceError("library not found: "+name);load(*found,false);}
        for(auto&function:module.functions)if(root||function.visibility==Visibility::public_access)linked.functions.push_back(std::move(function));for(auto&space:module.spaces)if(root||space.visibility==Visibility::public_access)linked.spaces.push_back(std::move(space));visits[key]=Visit::done;
    };load(source,true);TypeChecker{}.check(linked);return Compiler{}.compile(linked);
}
} // namespace mclang
