#include "runtime.h"
#include "object.h"
#include <stdint.h>
#include <stdio.h>

AXIOM_C_EXPORT Axiom::Int _FCompilestringstringi(Axiom::String input, Axiom::String output) {
    char[1024] error;
    if (axiom_core_compile(input, output, error, sizeof error)) {
        fprintf(stderr, "Error: %s\n", error);
        return 1;
    }
    return 0;
}

AXIOM_C_EXPORT Axiom::Int _FRunstringi(Axiom::String input, Axiom::Int argc, Axiom::String argv,
                                       Axiom::Int exit_value) {
    char[1024] error;
    const char **c_argv = new const char *[argc];
    for (Axiom::Int i = 0; i < argc; ++i) {
        c_argv[i] = argv[i].value().c_str();
    }
    if (axiom_core_run(input, argc, c_argv, exit_value, error, sizeof error)) {
        fprintf(stderr, "Error: %s\n", error);
        return 1;
    }
    delete[] c_argv;
    return 0;
}