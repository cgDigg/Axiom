/*
 * Module: Defines the internal interface between AOT orchestration and native
 * assembly generation.
 */

#pragma once

#include "axiom/aot.hpp"
#include <optional>

namespace axiom {

// Native lowering deliberately has no dependency on VirtualMachine.
[[nodiscard]] AotArtifacts lower_native_aot(const bytecode::Program &program, bool library_mode,
                                            const std::vector<std::string> &exported_symbols,
                                            bool unchecked_integer = false, bool cpp_entry = false,
                                            std::optional<AssemblySyntax> syntax = {});

} // namespace axiom
