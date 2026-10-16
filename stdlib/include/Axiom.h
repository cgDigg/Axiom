extern "C" {
#include "object.hpp"
AXIOM_C_EXPORT Axiom::Int _FRunstringi(Axiom::String input, Axiom::Int argc, Axiom::String argv,
                                       Axiom::Int exit_value);
AXIOM_C_EXPORT Axiom::Int _FCompilestringstringi(Axiom::String input, Axiom::String output);
}