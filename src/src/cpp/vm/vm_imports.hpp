/*
 * Module: Defines per-VM dynamic-import ownership and lookup state.
 */

#pragma once
#include "vm_internal.hpp"
namespace axiom {
/*
 * Owns loaded dependency state for the VM lifetime so resolved function
 * pointers remain valid.
 */
struct VirtualMachine::DynamicImports {
    struct Library {
        std::filesystem::path path;
        std::unique_ptr<VirtualMachine> machine;
        std::unordered_set<std::string> exports;
        void *native{};

        ~Library() {
            if (native) {
#ifdef _WIN32
                FreeLibrary(static_cast<HMODULE>(native));
#else
                dlclose(native);
#endif
            }
        }
    };

    std::unordered_map<std::string, std::unique_ptr<Library>> aliases;
};

}
