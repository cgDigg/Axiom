/*
 * Module: Public C ABI for compile and execution entry points, with caller-
 * owned diagnostics.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32)
#if defined(AXIOM_CORE_BUILD)
#define AXIOM_CORE_API __declspec(dllexport)
#else
#define AXIOM_CORE_API __declspec(dllimport)
#endif
#else
#define AXIOM_CORE_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* The returned version string is owned by AxiomCore and must not be freed. */
AXIOM_CORE_API const char *axiom_core_version(void);

/* The assembly dialect selected when AxiomCore was compiled: "masm" or "gas". */
AXIOM_CORE_API const char *axiom_core_aot_assembly_syntax(void);

/* The matching assembly source extension: ".asm" or ".s". */
AXIOM_CORE_API const char *axiom_core_aot_assembly_extension(void);

/* Compile an executable .ax source file to .axbin. */
AXIOM_CORE_API int axiom_core_compile(const char *source_path, const char *output_path,
                                      char *error_message, size_t error_capacity);

/* Run an .axbin file. argv contains only arguments visible to os::argv(). */
AXIOM_CORE_API int axiom_core_run(const char *binary_path, int argc, const char *const *argv,
                                  int64_t *exit_value, char *error_message, size_t error_capacity);

/* Run serialized AXBIN bytes in memory. Each int must be in 0..255.
   library_directory is optional (NULL uses the current directory).
   Data and argv are borrowed only for this call; no temporary file is created. */
AXIOM_CORE_API int axiom_core_run_list(const int *data, size_t count,
    const char *library_directory, int argc, const char *const *argv,
    int64_t *exit_value, char *error_message, size_t error_capacity);

/* Generate assembly, invoke the assembler, and invoke the linker for an .axbin file. */
AXIOM_CORE_API int
axiom_core_generate_aot(const char *binary_path, const char *assembly_output_path,
                        const char *object_output_path, const char *linked_output_path,
                        const char *assembler_path, const char *linker_path, int use_system_tools,
                        int library_mode, char *error_message, size_t error_capacity);

#ifdef __cplusplus
}
#endif
