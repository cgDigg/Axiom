/*
 * Module: C-compatible representation and exported functions of native runtime
 * values.
 */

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
    AXIOM_NATIVE_OBJECT = 6,
    AXIOM_NATIVE_STRING_LIST = 7,
    AXIOM_NATIVE_LIST = 7
};

/* Exactly size bytes follow the header, without a required NUL terminator.
   The caller must supply readable storage. Text is dynamic and remains subject
   to the receiving module's allocation budget, not a 512-byte language limit. */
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

/* Legacy object strings have one member: a STR pointer with tag 5.
   Source str/string compiled by SDK 1.29.2+ uses axiom_native_str instead. */
typedef struct axiom_native_string {
    axiom_native_object header;
    axiom_native_member text;
} axiom_native_string;

/* Legacy object-string List: size <= capacity <= 65536; data has pointer slots.
   A zero capacity permits null data. Each live element is a native string.
   Appending may replace data with module-owned arena storage. Elements are
   shared references; their storage must outlive every list referring to them.
   Concurrent mutation of the same list is not supported. */
typedef struct axiom_native_string_list {
    uint64_t size;
    uint64_t capacity;
    axiom_native_string **data;
} axiom_native_string_list;

/* All typed native Lists use the same three-word layout. Element slots contain
   integer/boolean values, IEEE double bits, or pointers according to the static
   element type. Current List<str>/List<string> elements point to axiom_native_str;
   legacy object-string lists must not be passed as the new value ABI. */
typedef struct axiom_native_list {
    uint64_t size;
    uint64_t capacity;
    uint64_t *data;
} axiom_native_list;

typedef struct axiom_native_str_list {
    uint64_t size;
    uint64_t capacity;
    axiom_native_str **data;
} axiom_native_str_list;

/* Arguments to the entity standard library, not bytecode/VM values. */
typedef struct axiom_native_argument {
    uint64_t value;
    uint64_t tag;
} axiom_native_argument;

/* Host-owned argument storage must outlive its use. A str stored in an object
   member is copied to the native module arena. Module-owned objects/strings
   remain valid until DLL unload/process exit. Do not free these pointers. */

#endif
