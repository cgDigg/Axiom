/*
 * Module: Bytecode module linking and reachability-based code elimination
 * interface.
 */

#pragma once
#include "bytecode.hpp"

namespace axiom {
struct LtoOptions {
    bool library_mode{};
    std::vector<std::string> public_symbols;
    std::vector<std::filesystem::path> library_paths;
    // Explicit AXBIN inputs. Their defined functions replace same-signature external stubs.
    std::vector<std::filesystem::path> linked_modules{};
    // false keeps every defined function of the program and linked modules.
    bool prune{true};
    // Anonymous modules are merged but cannot replace stubs by symbol.
    bool allow_anonymous_modules{};
};

// Merge ordinary AXBIN dependencies and retain the reachable function graph.
// Library mode preserves external boundaries and its exported/public functions.
// Dynamic declarations remain external. No new bytecode instruction is required.
[[nodiscard]] bytecode::Program link_time_optimize(bytecode::Program program,
                                                   const std::filesystem::path &directory,
                                                   const LtoOptions &options = {});
} // namespace axiom
