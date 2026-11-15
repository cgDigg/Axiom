#ifndef AXIOM_CORE_PUBLIC_H
#define AXIOM_CORE_PUBLIC_H

/* AxiomCore public C/C++ entry header.
 *
 * Windows: link AxiomCore.lib and deploy AxiomCore.dll (no underscore).
 * Linux:   link libAxiomCore.so.
 * macOS:   link libAxiomCore.dylib.
 *
 * Exposes the authoritative declarations from axiom/runtime.h:
 *   axiom_core_version
 *   axiom_core_aot_assembly_syntax / axiom_core_aot_assembly_extension
 *   axiom_core_compile / axiom_core_run / axiom_core_run_list
 *   axiom_core_generate_aot
 *
 * Operations return 0 on success, nonzero on failure. They do not throw C++
 * exceptions across the C ABI. Supply a writable error buffer and its capacity;
 * NULL/0 is allowed when error text is not needed. Inputs are borrowed for the
 * duration of the call. Returned version/dialect strings are library-owned.
 * run_list accepts serialized AXBIN bytes as int elements in 0..255, not native
 * instructions or an array of function arguments. argv is a separate array of
 * strings visible to os::argv(). Callers must provide valid pointers/lengths.
 *
 * Keep the installed axiom/ directory beside this header. Do not define
 * AXIOM_CORE_BUILD in client code; runtime.h selects C linkage and DLL imports.
 */
#include "axiom/runtime.h"

#endif /* AXIOM_CORE_PUBLIC_H */
