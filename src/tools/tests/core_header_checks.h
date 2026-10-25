#ifndef AXIOM_TEST_CORE_HEADER_CHECKS_H
#define AXIOM_TEST_CORE_HEADER_CHECKS_H

#include "Axiom_Core.h"
#include "Axiom_Core.h"
#include "axiom/runtime.h"

/* Compiled as both C and C++; exercises every public entry through the header. */
static int check_core_header(void) {
    char error[8];
    const char *version = axiom_core_version();
    const char *syntax = axiom_core_aot_assembly_syntax();
    const char *extension = axiom_core_aot_assembly_extension();
    if (!version || !*version || !syntax || !*syntax || !extension || extension[0] != '.')
        return 1;
    if (!axiom_core_compile(NULL, NULL, error, sizeof(error)) || error[7] != '\0')
        return 2;
    if (!axiom_core_run(NULL, 0, NULL, NULL, error, sizeof(error)) || !error[0])
        return 3;
    if (!axiom_core_run_list(NULL, 0, NULL, 0, NULL, NULL, error, sizeof(error)) || !error[0])
        return 4;
    if (!axiom_core_generate_aot(NULL, NULL, NULL, NULL, NULL, NULL, 0, 0, error, sizeof(error)) ||
        !error[0])
        return 5;
    return 0;
}

#endif
