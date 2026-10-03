#ifndef AXIOM_NATIVE_ABI_H
#define AXIOM_NATIVE_ABI_H

#include <stdint.h>

/* Native AOT ABI; these structures are not VirtualMachine values. */
enum axiom_native_member_tag {
    AXIOM_NATIVE_UNINITIALIZED = 0,
    AXIOM_NATIVE_INT = 1,
    AXIOM_NATIVE_FLOAT = 2,
    AXIOM_NATIVE_BOOL = 3,
    AXIOM_NATIVE_STR = 5,
    AXIOM_NATIVE_OBJECT = 6
};

/* Exactly size bytes follow the header, without a required NUL terminator.
   The caller must supply readable storage and size must not exceed 512. */
typedef struct axiom_native_str {
    uint64_t size;
} axiom_native_str;

typedef struct axiom_native_member {
    uint64_t value;
    uint64_t tag;
} axiom_native_member;

/* Exactly member_count initialized/zeroed member slots follow this header. */
typedef struct axiom_native_object {
    uint64_t member_count;
} axiom_native_object;

/* Host-owned argument storage must outlive its use. A str stored in an object
   member is copied to the native module arena. Module-owned objects/strings
   remain valid until DLL unload/process exit. Do not free these pointers. */

#endif
