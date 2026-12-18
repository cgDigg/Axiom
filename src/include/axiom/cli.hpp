/*
 * Module: Common command-line handling shared by SDK executables.
 */

#pragma once

#ifndef VERSION
#include "config.hpp"
#endif
#include <iostream>
#include <string_view>

namespace axiom::cli {
inline int print_version(std::string_view tool) {
    std::cout << tool << ' ' << VERSION << '\n';
    return 0;
}
} // namespace axiom::cli
