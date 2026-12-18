/*
 * Module: Shares internal allocation and runtime value helpers between VM
 * translation units.
 */

#pragma once
#include "../language/language_internal.hpp"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#include <csignal>
#include <csetjmp>
#endif

namespace axiom {
template <class T> std::shared_ptr<T> VirtualMachine::allocate_value() {
    const bool managed = (program_.flags & bytecode::managed_heap_flag) != 0;
    if (managed && ++allocations_since_collection_ >= 256)
        collect_cycles();
    auto object = std::make_shared<T>();
    if (managed)
        heap_nodes_.emplace_back(std::weak_ptr<T>{object});
    return object;
}


}
