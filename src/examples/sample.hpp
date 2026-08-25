#pragma once
#include "object.hpp"

AXIOM_C_EXPORT Axiom::Int add(Axiom::Int left, Axiom::Int right);
AXIOM_C_EXPORT Axiom::Float half(Axiom::Int value);
AXIOM_C_EXPORT Axiom::Str label(Axiom::Int value);
AXIOM_C_EXPORT Axiom::Void observe(Axiom::Int value);
AXIOM_C_EXPORT Axiom::Void crash();
