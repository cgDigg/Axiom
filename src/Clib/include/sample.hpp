#pragma once
#include "object.hpp"

AXIOM_C_EXPORT Axiom::Int add(Axiom::Int left, Axiom::Int right);
AXIOM_C_EXPORT Axiom::Float half(Axiom::Int value);
AXIOM_C_EXPORT Axiom::Str label(Axiom::Int value);
AXIOM_C_EXPORT Axiom::Void observe(Axiom::Int value);
AXIOM_C_EXPORT Axiom::Void crash();

// ABI entry points used by Axiom. Source code keeps calling sample::add, etc.
AXIOM_C_EXPORT Axiom::Int _Faddiii(Axiom::Int left, Axiom::Int right);
AXIOM_C_EXPORT Axiom::Float _Fhalfif(Axiom::Int value);
AXIOM_C_EXPORT Axiom::Str _Flabelis(Axiom::Int value);
AXIOM_C_EXPORT Axiom::Void _Fobserveiv(Axiom::Int value);
AXIOM_C_EXPORT Axiom::Void _Fcrashv();
