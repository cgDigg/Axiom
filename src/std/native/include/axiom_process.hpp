#pragma once
#include "object.hpp"

// Source-level interfaces imported as axiom_process::run/start.
AXIOM_C_EXPORT Axiom::Int run(Axiom::Str command);
AXIOM_C_EXPORT Axiom::Bool start(Axiom::Str executable);

// Stable mangled entry points used by the Axiom VM.
AXIOM_C_EXPORT Axiom::Int _Frunsi(Axiom::Str command);
AXIOM_C_EXPORT Axiom::Bool _Fstartsb(Axiom::Str executable);
