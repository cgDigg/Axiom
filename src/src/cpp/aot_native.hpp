#pragma once

#include "axiom/aot.hpp"

namespace axiom {

// Native lowering deliberately has no dependency on VirtualMachine.
[[nodiscard]] AotArtifacts lower_native_aot(const bytecode::Program &program, bool library_mode,
                                            const std::vector<std::string> &exported_symbols,
                                            bool unchecked_integer = false);

} // namespace axiom
