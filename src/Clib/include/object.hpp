#include <iostream>
#ifndef AXIOM_OBJECT_H
#define AXIOM_OBJECT_H
namespace Axiom{
struct Str{
    //内置字符串的格式
};
struct Int
{
    //内置整数
};
struct Float
{
    //内置浮点型
};
struct Array
{
    //内置数组
};
struct String
{
    //超长整数

};
struct Void
{
    //空
};
struct Bool{
    //布尔值
};
}
namespace Axiom_Opera{
Axiom::Str FromStr(std::string str);//从标准库变成专用
Axiom::Int FromLong(long number);
Axiom::Float FromDouble(double floatnumber);
Axiom::Bool FromBool(bool Bool);
Axiom::String FromSring(std::string str);
std::string ToStr(Axiom::Str);
std::string ToString(Axiom::String);
long ToLong(Axiom::Int);
double ToDouble(Axiom::Float);
bool ToBool(Axiom::Bool);
//还有一些如加法，减法，乘除法，取模，逻辑符，比较符
}
#endif