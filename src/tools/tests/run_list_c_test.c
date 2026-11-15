#include "core_header_checks.h"
#include "dump_program.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    if (check_core_header())
        return 13;
    char error[512];
    int64_t result = -1;
    const char *arguments[] = {"one", "two"};
    int invalid[] = {-1, 256};
    if (axiom_core_run_list(axiom_program, axiom_program_count, NULL, 2, arguments, &result, error,
                            sizeof(error)) ||
        result != 42 || error[0]) {
        fprintf(stderr, "run_list failed: %s\n", error);
        return 1;
    }
    if (axiom_core_run_list(axiom_program, axiom_program_count, NULL, 0, NULL, &result, error,
                            sizeof(error)) ||
        result != 40)
        return 2;
    if (!axiom_core_run_list(NULL, 0, NULL, 0, NULL, &result, error, sizeof(error)) || !error[0])
        return 3;
    if (!axiom_core_run_list(invalid, 2, NULL, 0, NULL, &result, error, sizeof(error)))
        return 4;
    invalid[0] = 0;
    if (!axiom_core_run_list(invalid, 2, NULL, 0, NULL, &result, error, sizeof(error)))
        return 5;
    if (!axiom_core_run_list(axiom_program, axiom_program_count, NULL, -1, NULL, &result, error,
                             sizeof(error)))
        return 6;
    if (!axiom_core_run_list(axiom_program, axiom_program_count, NULL, 1, NULL, &result, error,
                             sizeof(error)))
        return 7;
    arguments[0] = NULL;
    if (!axiom_core_run_list(axiom_program, axiom_program_count, NULL, 1, arguments, &result, error,
                             sizeof(error)))
        return 8;
    if (!axiom_core_run_list(axiom_program, 1, NULL, 0, NULL, &result, error, sizeof(error)))
        return 9;
    if (!axiom_core_run_list(axiom_program, 67108865u, NULL, 0, NULL, &result, error,
                             sizeof(error)))
        return 10;
    result = 123;
    if (!axiom_core_run_list(invalid, 2, NULL, 0, NULL, &result, NULL, 0) || result != 123)
        return 11;
    if (axiom_core_run_list(axiom_program, axiom_program_count, NULL, 0, NULL, NULL, NULL, 0))
        return 12;
    return 0;
}
