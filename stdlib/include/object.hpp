#pragma once
#include <cstdint>

// Stable ABI types used by Axiom C extensions. Returned strings must remain
// valid until the exported function returns control to the VM, which copies them.
namespace Axiom {
using Int = std::int64_t;
using Float = double;
using Bool = bool;
using Str = const char *;
using String = const char *;
using Void = void;
using Byte = std::uint8_t;
} // namespace Axiom

#ifndef AXIOM_C_EXPORT
#if defined(_WIN32)
#define AXIOM_C_EXPORT extern "C" __declspec(dllexport)
#else
#define AXIOM_C_EXPORT extern "C" __attribute__((visibility("default")))
#endif
#endif
