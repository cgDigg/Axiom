/*
 * Module: Declares the internal dependency-linking boundary shared by native
 * emitters.
 */

#pragma once

#include "axiom/bytecode.hpp"

namespace axiom {
bytecode::Program link_aot_dependencies(bytecode::Program root,
                                        const std::filesystem::path &directory);
}
