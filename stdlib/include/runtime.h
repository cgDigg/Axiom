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

/* Compile an executable .ax source file to .axbin. */
AXIOM_CORE_API int axiom_core_compile(const char *source_path, const char *output_path,
                                      char *error_message, size_t error_capacity);

/* Run an .axbin file. argv contains only arguments visible to os::argv(). */
AXIOM_CORE_API int axiom_core_run(const char *binary_path, int argc, const char *const *argv,
                                  int64_t *exit_value, char *error_message, size_t error_capacity);

/* Run serialized AXBIN bytes (int elements in 0..255) without a temporary file.
   NULL library_directory uses the current directory. Inputs are borrowed. */
AXIOM_CORE_API int axiom_core_run_list(const int *data, size_t count,
    const char *library_directory, int argc, const char *const *argv,
    int64_t *exit_value, char *error_message, size_t error_capacity);

/* Generate a standalone C++20 source/header pair from an .axbin file. */
AXIOM_CORE_API int axiom_core_generate_aot(const char *binary_path, const char *cpp_output_path,
                                           const char *header_output_path, char *error_message,
                                           size_t error_capacity);

#ifdef __cplusplus
}
#endif
