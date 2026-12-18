/*
 * Module: Source mappings, debug records and debug-file serialization.
 */

#pragma once
#include "axiom/bytecode.hpp"
#include <filesystem>

namespace axiom {
std::uint64_t source_fingerprint(const std::filesystem::path &);
void write_debug_file(const bytecode::Program &, const std::filesystem::path &binary,
                      const std::vector<bytecode::Program::DebugRecord> *records = nullptr);
std::vector<bytecode::Program::DebugRecord> read_debug_file(const bytecode::Program &,
                                                            const std::filesystem::path &binary);
} // namespace axiom
