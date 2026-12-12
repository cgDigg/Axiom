#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>
#include "config.hpp"

namespace axiom::bytecode {

class FormatError final : public std::runtime_error {
    using runtime_error::runtime_error;
};

enum class SectionType : std::uint32_t {
    strings = 1,
    types = 2,
    constants = 3,
    functions = 4,
    code = 5,
    debug = 6,
    dependencies = 7
};
enum class ConstantTag : std::uint8_t {
    null_value = 0,
    boolean = 1,
    int64 = 2,
    float64 = 3,
    string = 4
};
enum class OpCode : std::uint16_t {
    nop = OPNOP,
    constant = OPCONSTANT,
    LLCL = OPLLCL,
    SLCL = OPSLCL,
    pop = OPPOP,
    ADD = OPADD,
    multiply = OPMULTIPLY,
    divide = OPDIVIDE,
    modulo = OPMODULO,
    negate = OPNEGATE,
    equal = OPEQUAL,
    not_equal = OPNOT_EQUAL,
    less = OPLESS,
    less_equal = OPLESS_EQUAL,
    greater = OPGREATER,
    greater_equal = OPGREATER_EQUAL,
    jump = OPJUMP,
    BR = OPBR,
    call = OPCALL,
    RET = OPRET,
    make_array = OPMAKE_ARRAY,
    load_index = OPLOAD_INDEX,
    store_index = OPSTORE_INDEX,
    array_size = OPARRAY_SIZE,
    new_object = OPNEW_OBJECT,
    load_member = OPLOAD_MEMBER,
    store_member = OPSTORE_MEMBER,
    load_static = OPLOAD_STATIC,
    store_static = OPSTORE_STATIC,
    try_begin = OPTRY_BEGIN,
    try_end = OPTRY_END,
    throw_value = OPTHROW_VALUE,
    free_local = OPFREE_LOCAL,
    list_new = OPLIST_NEW,
    list_delete = OPLIST_DELETE,
    LADD = OPLADD,
    LSUB = OPLSUB,
    LMUL = OPLMUL,
    LDIV = OPLDIV,
    LMOD = OPLMOD,
    LNEG = OPLNEG,
    LEQ = OPLEQ,
    LNE = OPLNE,
    LLT = OPLLT,
    LLE = OPLLE,
    LGT = OPLGT,
    LGE = OPLGE,
    LAND = OPLAND,
    LOR = OPLOR,
    LCALL = OPLCALL,
    LIFJUMP = OPLIFJUMP,
    make_container = OPMAKE_CONTAINER,
    container_type = OPCONTAINER_TYPE,
    floor_divide = OPFLOOR_DIVIDE,
    function_ref = OPFUNCTION_REF,
    call_indirect = OPCALL_INDIRECT,
    BITAND = OPBITAND,
    BITOR = OPBITOR,
    BITXOR = OPBITXOR,
    LBITAND = OPLBITAND,
    LBITOR = OPLBITOR,
    LBITXOR = OPLBITXOR,
    BITNOT = OPBITNOT,
    LBITNOT = OPLBITNOT,
    SHL = OPSHL,
    SHR = OPSHR,
    LSHL = OPLSHL,
    LSHR = OPLSHR,
    push_local = OPPUSH_LOCAL,
    pop_local = OPPOP_LOCAL,
    checked_unsigned = 70
};

inline constexpr std::int64_t unsigned_integer_max = 8589934591LL;

using Constant = std::variant<std::monostate, bool, std::int64_t, double, std::string>;

struct Instruction {
    OpCode opcode{OpCode::nop};
    std::uint8_t format{};
    std::uint8_t flags{};
    std::uint32_t a{}, b{}, c{};
    auto operator==(const Instruction &) const -> bool = default;
};

// Existing zero-flag instructions remain compatible. Typed handlers form one
// ordered group; b is a filter string (UINT32_MAX means catch-all), c a message slot.
inline constexpr std::uint8_t typed_catch_flag = 1;
inline constexpr std::uint8_t catch_group_first_flag = 2;
inline constexpr std::uint8_t object_ancestry_flag = 1;
// make_array: b names the element type code in the strings table.
inline constexpr std::uint8_t array_element_type_flag = 1;
// AXBIN 1.3 SLCL: write the top value without consuming it, and check initialization.
// load/store_index operand b identifies checked handle accesses and owner operations.
inline constexpr std::uint32_t handle_access = 1;
inline constexpr std::uint32_t handle_release = 2;
inline constexpr std::uint32_t handle_repoint = 3;
inline constexpr std::uint8_t local_store_keep_flag = 1;
// BITNOT/LBITNOT: invert only eight bits for a byte operand.
inline constexpr std::uint8_t bitnot_byte_flag = 1;
enum class ShiftKind : std::uint8_t {
    integer,
    byte,
    floating,
    boolean,
    string
};

struct Function {
    std::string name;
    std::string symbol;
    std::uint32_t return_type{};
    std::uint32_t parameter_count{};
    std::uint32_t local_count{};
    std::uint32_t max_stack{};
    std::uint32_t code_offset{};
    std::uint32_t code_count{};
    std::uint32_t flags{};
    auto operator==(const Function &) const -> bool = default;
};

inline constexpr std::uint32_t managed_heap_flag = 1u << 8;
inline constexpr std::uint32_t stripped_symbols_flag = 1u << 9;

struct Program {
    struct DebugRecord {
        std::string path, symbol, annotations;
        std::uint32_t line{}, column{}, begin{}, end{};
        std::uint64_t source_hash{};
    };

    std::vector<DebugRecord> debug_records;
    std::uint16_t major{1}, minor{3};
    std::uint32_t flags{};
    std::uint32_t entry_function{};
    std::vector<std::string> strings;
    std::vector<std::string> dependencies;
    std::vector<Constant> constants;
    std::vector<Function> functions;
    std::vector<Instruction> code;
};

[[nodiscard]] std::vector<std::uint8_t> encode(const Program &program);
[[nodiscard]] Program decode(const std::vector<std::uint8_t> &bytes);
void write_file(const Program &program, const std::filesystem::path &path);
[[nodiscard]] Program read_file(const std::filesystem::path &path);
void validate(const Program &program);
void strip_function_symbols(Program &program);
[[nodiscard]] std::string function_label(const Program &program, const Function &function);
void verify(const Program &program);
inline constexpr std::size_t protection_stack_limit = 256;
// Entry depth per function-relative instruction; UINT32_MAX denotes unreachable code.
[[nodiscard]] std::vector<std::uint32_t> protection_depths(const Program &program,
                                                           const Function &function);

struct OptimizationStats {
    std::size_t instructions_before{}, instructions_after{}, rewrites{}, passes{};
};

[[nodiscard]] OptimizationStats optimize(Program &program);
[[nodiscard]] std::string opcode_name(OpCode opcode);
[[nodiscard]] std::string describe_constant(const Constant &constant);
[[nodiscard]] std::string instruction_annotation(const Program &program,
                                                 const Instruction &instruction);

} // namespace axiom::bytecode
