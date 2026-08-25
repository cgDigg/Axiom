#include "sample.hpp"
#include <string>

Axiom::Int add(Axiom::Int left,Axiom::Int right){return left+right;}
Axiom::Float half(Axiom::Int value){return static_cast<double>(value)/2.0;}
Axiom::Str label(Axiom::Int value){static thread_local std::string result;result="value="+std::to_string(value);return result.c_str();}
Axiom::Void observe(Axiom::Int){ }
Axiom::Void crash(){*static_cast<volatile int*>(nullptr)=1;}
