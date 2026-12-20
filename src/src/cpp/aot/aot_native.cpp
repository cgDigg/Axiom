/*
 * Module: Lowers verified bytecode to x86-64 machine assembly. Tracks native
 * value kinds, control-flow state, register allocation and ABI calls.
 */

#include "aot_native.hpp"
#include "axiom/math_intrinsics.hpp"
#include "axiom/language.hpp"
#include "axiom/register_allocation.hpp"
#include "axiom/dynamic_import.hpp"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cstdlib>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <sstream>

namespace axiom {
namespace {

using bytecode::OpCode;
enum class Kind {
    unset,
    integer,
    floating,
    boolean,
    empty,
    string,
    function_pointer,
    string_list = 7,
    integer_list,
    float_list,
    bool_list,
    str_list,
    byte_list,
    object = 32
};
using ObjectKinds = std::map<std::string, Kind>;
using MemberKinds = std::map<std::pair<Kind, std::uint32_t>, Kind>;

bool object_kind(Kind kind) {
    return static_cast<unsigned>(kind) >= static_cast<unsigned>(Kind::object) &&
           static_cast<unsigned>(kind) < 65536;
}

bool list_kind(Kind kind) {
    return (kind >= Kind::string_list && kind <= Kind::byte_list) ||
           static_cast<unsigned>(kind) >= 65536;
}

Kind element_kind(Kind kind, const ObjectKinds &objects) {
    switch (kind) {
    case Kind::string_list:
        return objects.at("string");
    case Kind::integer_list:
    case Kind::byte_list:
        return Kind::integer;
    case Kind::float_list:
        return Kind::floating;
    case Kind::bool_list:
        return Kind::boolean;
    case Kind::str_list:
        return Kind::string;
    default:
        return static_cast<Kind>(static_cast<unsigned>(kind) - 65536);
    }
}

Kind typed_list(Kind element, bool byte = false) {
    switch (element) {
    case Kind::integer:
        return byte ? Kind::byte_list : Kind::integer_list;
    case Kind::floating:
        return Kind::float_list;
    case Kind::boolean:
        return Kind::bool_list;
    case Kind::string:
        return Kind::str_list;
    case Kind::object:
        return Kind::string_list; // string is the first object kind.
    default:
        return static_cast<Kind>(65536 + static_cast<unsigned>(element));
    }
}

unsigned member_tag(Kind kind) {
    return object_kind(kind) ? 6u : list_kind(kind) ? 7u : static_cast<unsigned>(kind);
}

/*
 * Records the native parameter and return representations needed for ABI
 * lowering.
 */
struct Signature {
    /*
     * Each entry describes the representation of one argument in the native
     * ABI.
     */
    std::vector<Kind> arguments;
    /*
     * Byte arguments require narrower value semantics than the corresponding
     * machine word.
     */
    std::vector<bool> bytes;
    /*
     * Keep unsigned arithmetic information independently of the native
     * representation kind.
     */
    std::vector<bool> unsigned_scalars;
    Kind result{Kind::empty};
};

// Match both the VM builtin identity and its complete signature. External DLL
// functions with similar names must never be treated as builtins.
bool inline_builtin(const bytecode::Function &function) {
    if ((function.flags & 0xe0000000u) != 0x80000000u) {
        return false;
    }
    const auto id = function.flags & 0x7fffffffu;
    return (id == 0 && function.symbol == "_Cstring_____Finitsi") ||
           (id == 1 && function.symbol == "_Cstring_____Fsizei") ||
           (id == 4 && function.symbol == "_F==stringstringb") ||
           (id == 5 && function.symbol == "_F!=stringstringb") ||
           (id == 58 && function.symbol == "_CError_____Finitsv");
}

std::optional<unsigned> system_builtin(const bytecode::Function &function) {
    if ((function.flags & 0xe0000000u) != 0x20000000u)
        return std::nullopt;
    static constexpr const char *symbols[] = {
        "message_boxssii",  "system_errors",    "config_getsssss",     "config_intsssii",
        "config_boolsssbb", "config_setssssb",  "config_set_intsssib", "config_set_boolsssbb",
        "config_hassssb",   "config_erasesssb", "path_existssb",       "path_is_filesb",
        "path_is_dirsb",    "path_filenamess",  "path_parentss",       "path_joinsss",
        "path_extensionss", "path_stemss",      "path_absolutess",     "path_is_absolutesb"};
    for (unsigned index = 0; index < std::size(symbols); ++index)
        if (function.symbol == std::string("_NI_CAxiomStd_____F") + symbols[index])
            return 81 + index;
    return std::nullopt;
}

unsigned runtime_builtin_id(const bytecode::Function &function) {
    if (function.flags == (0x80000000u | 81u) && function.name == "import")
        return function.parameter_count == 1 ? 101u : 102u;
    if ((function.flags & 0xe0000000u) == 0x80000000u && (function.flags & 0x7fffffffu) >= 82u)
        return (function.flags & 0x7fffffffu) + 21u;
    return system_builtin(function).value_or(function.flags & 0x7fffffffu);
}

bool supported_builtin(const bytecode::Function &function) {
    if (system_builtin(function))
        return true;
    if ((function.flags & 0xe0000000u) != 0x80000000u) {
        return false;
    }
    const auto id = function.flags & 0x7fffffffu;
#define MATCH_UNARY(name, libm_function, native_id, runtime_id) \
    if (id == native_id) return function.symbol == "_NI_Ccpp_____F" #name "ff";
    AXIOM_MATH_UNARY_INTRINSICS(MATCH_UNARY)
#undef MATCH_UNARY
#define MATCH_BINARY(name, libm_function, native_id, runtime_id) \
    if (id == native_id) return function.symbol == "_NI_Ccpp_____F" #name "fff";
    AXIOM_MATH_BINARY_INTRINSICS(MATCH_BINARY)
#undef MATCH_BINARY
    if (id == AXIOM_CLOCK_NATIVE_ID)
        return function.symbol == "_NI_Cos_____Ftimestampi";
    if (id == 81)
        return (function.symbol == "_Fimportsv" && function.parameter_count == 1) ||
               (function.symbol == "_Fimportssv" && function.parameter_count == 2);
    // Match full canonical symbols, not merely builtin-looking names.
    static const std::vector<std::vector<std::string>> identities{
        {"init"},    {"size"},  {"index"},  {"paste", "+"}, {"=="},        {"!="},
        {"int_str"}, {"init"},  {"read"},   {"write"},      {"overwrite"}, {"size"},
        {"binary"},  {"bread"}, {"bwrite"}, {"boverwrite"}, {"printf"},    {"input"},
        {"abs"},     {"sqrt"},  {"pow"},    {"min"},        {"max"},       {"to_string"},
        {"stoi"},    {"stod"}};
    if (id < identities.size()) {
        static const std::vector<std::vector<std::string>> symbols{
            {"_Cstring_____Finitsi"},
            {"_Cstring_____Fsizei"},
            {"_Cstring_____Findexis"},
            {"_Cstring_____Fpastestringstringstring", "_F+stringstringstring"},
            {"_F==stringstringb"},
            {"_F!=stringstringb"},
            {"_Cstring_____Fint_stristring"},
            {"_Cfile_____Finitsi"},
            {"_Cfile_____Freadstring"},
            {"_Cfile_____Fwritestringi"},
            {"_Cfile_____Foverwritestringi"},
            {"_Cfile_____Fsizei"},
            {"_Cfile_____Fbinaryb"},
            {"_Cfile_____Fbreadyl"},
            {"_Cfile_____Fbwriteyli"},
            {"_Cfile_____Fboverwriteyli"},
            {"_NI_Coiput_____Fprintfstringi", "_NI_Cioput_____Fprintfstringi"},
            {"_NI_Coiput_____Finputstringstring", "_NI_Cioput_____Finputstringstring"},
            {"_NI_Ccpp_____Fabsii"},
            {"_NI_Ccpp_____Fsqrtif", "_NI_Ccpp_____Fsqrtff"},
            {"_NI_Ccpp_____Fpowiif", "_NI_Ccpp_____Fpowiff", "_NI_Ccpp_____Fpowfif",
             "_NI_Ccpp_____Fpowfff"},
            {"_NI_Ccpp_____Fminiii"},
            {"_NI_Ccpp_____Fmaxiii"},
            {"_NI_Ccpp_____Fto_stringis"},
            {"_NI_Ccpp_____Fstoisi"},
            {"_NI_Ccpp_____Fstodsf"}};
        return std::find(symbols[id].begin(), symbols[id].end(), function.symbol) !=
               symbols[id].end();
    }
    if (id == 29 && function.symbol == "_F$implicit_byteiy")
        return true;
    if (id < 56) {
        static constexpr std::string_view types[]{"int", "float", "str", "bool", "byte", "string"};
        static constexpr std::string_view codes[]{"i", "f", "s", "b", "y", "string"};
        unsigned code = 26;
        for (unsigned source_index = 0; source_index < 6; ++source_index) {
            for (unsigned target_index = 0; target_index < 6; ++target_index) {
                const auto source = types[source_index];
                const auto target = types[target_index];
                if (source != target && code++ == id) {
                    if (function.symbol == "_F()" + std::string(codes[source_index]) +
                                               std::string(codes[target_index]))
                        return true;
                    if (target == "str" && function.parameter_count == 1 &&
                        function.return_type == static_cast<unsigned>(TypeKind::string) &&
                        function.symbol ==
                            "_F$interpolate" + std::string(codes[source_index]) + "s")
                        return true;
                    const auto suffix = "_F" + std::string(source) + "_" + std::string(target) +
                                        std::string(codes[source_index]) +
                                        std::string(codes[target_index]);
                    if (function.symbol == "_NI_Cobject____" + suffix)
                        return true;
                    const bool byte_conversion = (source == "byte" && target == "int") ||
                                                 (source == "int" && target == "byte");
                    return byte_conversion && (function.symbol == "_NI_Cioput____" + suffix ||
                                               function.symbol == "_NI_Coiput____" + suffix);
                }
            }
        }
    }
    static const std::vector<std::vector<std::string>> last{
        {"_NI_Ccpp_____Fsinif", "_NI_Ccpp_____Fsinff"},
        {"_NI_Ccpp_____Fcosif", "_NI_Ccpp_____Fcosff"},
        {"_CError_____Finitsv"},
        {"_Cstring_____Fupperstring"},
        {"_Cstring_____Flowerstring"},
        {"_Cstring_____Fcutstringstringl"},
        {"_NI_Cos_____Fargvsl"},
        {"_NI_Cos_____Fplatforms"},
        {"_NI_Cos_____Fcommandsi"},
        {"_NI_Cos_____Fradomii"},
        {"_NI_Cos_____Fsleepiv"},
        {"_NI_Ccpp_____Fcrc32yli"},
        {"_Cstring_____Fbytesyl", "_NI_Cobject_____Fstring_bytesstringyl", "_F()stringyl"},
        {"_NI_Cobject_____Fint_bytesiyl", "_F()iyl"},
        {"_NI_Cobject_____Ffloat_bytesfyl", "_F()fyl"},
        {"_NI_Cobject_____Fbool_bytesbyl", "_F()byl"},
        {"_NI_Cobject_____Fbyte_bytesyyl", "_F()yyl"},
        {"_NI_Cobject_____Fstr_bytessyl", "_F()syl"},
        {"_NI_Cobject_____Fbytes_intyli", "_F()yli"},
        {"_NI_Cobject_____Fbytes_floatylf", "_F()ylf"},
        {"_NI_Cobject_____Fbytes_boolylb", "_F()ylb"},
        {"_NI_Cobject_____Fbytes_byteyly", "_F()yly"},
        {"_NI_Cobject_____Fbytes_stryls", "_F()yls"},
        {"_NI_Cobject_____Fbytes_stringylstring", "_F()ylstring"},
        {"_Cstring_____Finitii"}};
    static const std::vector<std::vector<std::string>> scalar{
        {"_F$str_upperss"},
        {"_F$str_lowerss"},
        {"_F$str_cutsssl"},
        {"_F$str_bytessyl"},
        {"_F$str_sizesi"},
        {"_F$str_indexsis", "_F[]sis"},
        {"_Fstris", "_F$str_int_stris"},
        {"_F$str_pastesss"},
        {"_NI_Cioput_____Fprintfsi", "_NI_Coiput_____Fprintfsi"},
        {"_NI_Cioput_____Finputss", "_NI_Coiput_____Finputss"},
        {"_Cfile_____Freads"},
        {"_Cfile_____Fwritesi"},
        {"_Cfile_____Foverwritesi"},
        {"_Fstrss"},
        {"_Fstrs"}};
    if (id >= 82 && id - 82 < scalar.size())
        return std::find(scalar[id - 82].begin(), scalar[id - 82].end(), function.symbol) !=
               scalar[id - 82].end();
    return id >= 56 && id - 56 < last.size() &&
           std::find(last[id - 56].begin(), last[id - 56].end(), function.symbol) !=
               last[id - 56].end();
}

[[noreturn]] void fail(const bytecode::Function &function, std::uint32_t pc,
                       const std::string &reason) {
    throw SourceError("native AOT: function " + function.name + " (" + function.symbol +
                      "), instruction " + std::to_string(pc) + ": " + reason);
}

Kind code_kind(char code) {
    switch (code) {
    case 'i':
    case 'y':
        return Kind::integer;
    case 'f':
        return Kind::floating;
    case 'b':
        return Kind::boolean;
    case 's':
        return Kind::string;
    case 'v':
        return Kind::empty;
    default:
        return Kind::unset;
    }
}

Signature signature(const bytecode::Function &function, const ObjectKinds &objects) {
    const auto name = function.name == "=" ? std::string("$assign") : function.name;
    const auto marker = function.symbol.rfind("_F" + name);
    if (marker == std::string::npos) {
        fail(function, function.code_offset, "unsupported native signature");
    }
    auto codes = function.symbol.substr(marker + 2 + name.size());
    // Instance operators encode the self position in their names; it is not
    // a type code. Their implicit receiver is handled separately below.
    if (codes.starts_with("$self_left"))
        codes.erase(0, 10);
    else if (codes.starts_with("$self_right"))
        codes.erase(0, 11);
    Signature result;
    const bool receives_self =
        ((function.flags & 0xe0000000u) == 0 && (function.flags & 1u) != 0) ||
        (supported_builtin(function) &&
         ((function.flags & 0x7fffffffu) <= 2 ||
          ((function.flags & 0x7fffffffu) >= 7 && (function.flags & 0x7fffffffu) <= 15) ||
          ((function.flags & 0x7fffffffu) >= 58 && (function.flags & 0x7fffffffu) <= 61) ||
          ((function.flags & 0x7fffffffu) == 68 && function.symbol == "_Cstring_____Fbytesyl") ||
          (function.flags & 0x7fffffffu) == 80 ||
          ((function.flags & 0x7fffffffu) >= 92 && (function.flags & 0x7fffffffu) <= 94)));
    if (receives_self) {
        const auto owner_begin = function.symbol.find("_C");
        const auto owner_end = function.symbol.find(symbol_separator, owner_begin);
        if (owner_begin == std::string::npos || owner_end == std::string::npos ||
            function.parameter_count == 0) {
            fail(function, function.code_offset, "invalid class method owner/self parameter");
        }
        const auto owner = function.symbol.substr(owner_begin + 2, owner_end - owner_begin - 2);
        result.arguments.push_back(objects.at(owner));
        result.bytes.push_back(false);
        result.unsigned_scalars.push_back(false);
    }
    const auto count = function.parameter_count - (receives_self ? 1u : 0u) + 1u;

    struct Code {
        Kind kind;
        bool byte;
        bool unsigned_scalar{};
    };

    std::vector<std::vector<Code>> matches;
    std::vector<Code> current;
    auto parse = [&](auto &&recurse, std::size_t position) -> void {
        if (matches.size() > 1) {
            return;
        }
        if (current.size() == count) {
            if (position == codes.size()) {
                matches.push_back(current);
            }
            return;
        }
        if (position == codes.size()) {
            return;
        }
        if (codes[position] == 'q') {
            auto end = position + 1;
            bool valid{};
            while (end < codes.size() && codes[end] != 'z') {
                const auto separator = codes.find('_', end);
                if (separator == std::string::npos) {
                    valid = false;
                    break;
                }
                std::size_t size{};
                const auto parsed =
                    std::from_chars(codes.data() + end, codes.data() + separator, size);
                if (parsed.ec != std::errc{} || parsed.ptr != codes.data() + separator ||
                    size == 0 || size > codes.size() - separator - 1) {
                    valid = false;
                    break;
                }
                end = separator + 1 + size;
                valid = true;
            }
            if (valid && end < codes.size() && codes[end] == 'z') {
                if (end + 1 < codes.size() &&
                    (codes[end + 1] == 'l' || codes[end + 1] == 'a' || codes[end + 1] == 'h')) {
                    current.push_back({typed_list(Kind::function_pointer), false});
                    recurse(recurse, end + 2);
                    current.pop_back();
                }
                current.push_back({Kind::function_pointer, false});
                recurse(recurse, end + 1);
                current.pop_back();
            }
        }
        for (const auto &[code, scalar] :
             {std::pair{std::string_view{"__axiom_unsigned_i"}, Kind::integer},
              std::pair{std::string_view{"__axiom_unsigned_f"}, Kind::floating}}) {
            if (codes.compare(position, code.size(), code) != 0)
                continue;
            const auto end = position + code.size();
            if (end < codes.size() &&
                (codes[end] == 'l' || codes[end] == 'a' || codes[end] == 'h')) {
                current.push_back({typed_list(scalar), false});
                recurse(recurse, end + 1);
                current.pop_back();
            }
            current.push_back({scalar, false, true});
            recurse(recurse, end);
            current.pop_back();
        }
        const auto kind = code_kind(codes[position]);
        if (kind != Kind::unset && (kind != Kind::empty || current.size() + 1 == count)) {
            if (kind != Kind::empty && position + 1 < codes.size() &&
                (codes[position + 1] == 'l' || codes[position + 1] == 'a' ||
                 codes[position + 1] == 'h')) {
                current.push_back({typed_list(kind, codes[position] == 'y'), false});
                recurse(recurse, position + 2);
                current.pop_back();
            }
            current.push_back({kind, codes[position] == 'y'});
            recurse(recurse, position + 1);
            current.pop_back();
        }
        for (const auto &[name, object] : objects) {
            if (codes.compare(position, name.size(), name) == 0) {
                if (codes.compare(position + name.size(), 1, "l") == 0 ||
                    codes.compare(position + name.size(), 1, "a") == 0 ||
                    codes.compare(position + name.size(), 1, "h") == 0) {
                    current.push_back({typed_list(object), false});
                    recurse(recurse, position + name.size() + 1);
                    current.pop_back();
                }
                current.push_back({object, false});
                recurse(recurse, position + name.size());
                current.pop_back();
            }
        }
    };
    parse(parse, 0);
    if (matches.size() != 1) {
        fail(function, function.code_offset, "unsupported or ambiguous native type signature");
    }
    for (std::size_t index = 0; index + 1 < matches[0].size(); ++index) {
        const auto &argument = matches[0][index];
        result.arguments.push_back(argument.kind);
        result.bytes.push_back(argument.byte);
        result.unsigned_scalars.push_back(argument.unsigned_scalar);
    }
    result.result = matches[0].back().kind;
    const auto result_type = static_cast<TypeKind>(function.return_type);
    const auto expected =
        result_type == TypeKind::fhandle     ? Kind::function_pointer
        : result_type == TypeKind::floating  ? Kind::floating
        : result_type == TypeKind::boolean   ? Kind::boolean
        : result_type == TypeKind::void_type ? Kind::empty
        : result_type == TypeKind::string    ? Kind::string
        : (result_type == TypeKind::custom || result_type == TypeKind::nullable) &&
                object_kind(result.result)
            ? result.result
        : (result_type == TypeKind::list || result_type == TypeKind::array) &&
                list_kind(result.result)
            ? result.result
        : (result_type == TypeKind::integer || result_type == TypeKind::byte) ? Kind::integer
                                                                              : Kind::unset;
    if (expected != result.result) {
        fail(function, function.code_offset, "signature and return type disagree");
    }
    return result;
}

/*
 * Represents the abstract operand and local kinds at a point in the native
 * control-flow graph.
 */
struct State {
    std::vector<Kind> locals;
    std::vector<Kind> stack;
    std::vector<Kind> statics;
    std::vector<Kind> protection;
    bool operator==(const State &) const = default;
};

OpCode base_operation(OpCode op) {
    switch (op) {
    case OpCode::subtract:
        return OpCode::LSUB;
    case OpCode::LSHL:
        return OpCode::SHL;
    case OpCode::LSHR:
        return OpCode::SHR;
    case OpCode::LBITAND:
        return OpCode::BITAND;
    case OpCode::LBITOR:
        return OpCode::BITOR;
    case OpCode::LBITXOR:
        return OpCode::BITXOR;
    case OpCode::LADD:
        return OpCode::ADD;
    case OpCode::LMUL:
        return OpCode::multiply;
    case OpCode::LDIV:
        return OpCode::divide;
    case OpCode::LMOD:
        return OpCode::modulo;
    case OpCode::LNEG:
        return OpCode::negate;
    case OpCode::LEQ:
        return OpCode::equal;
    case OpCode::LNE:
        return OpCode::not_equal;
    case OpCode::LLT:
        return OpCode::less;
    case OpCode::LLE:
        return OpCode::less_equal;
    case OpCode::LGT:
        return OpCode::greater;
    case OpCode::LGE:
        return OpCode::greater_equal;
    default:
        return op;
    }
}

bool local_binary(OpCode op) {
    return op == OpCode::LADD || op == OpCode::LSUB || op == OpCode::LMUL || op == OpCode::LDIV ||
           op == OpCode::LMOD || op == OpCode::LEQ || op == OpCode::LNE || op == OpCode::LLT ||
           op == OpCode::LLE || op == OpCode::LGT || op == OpCode::LGE || op == OpCode::LAND ||
           op == OpCode::LOR || (op >= OpCode::LBITAND && op <= OpCode::LBITXOR) ||
           op == OpCode::LSHL || op == OpCode::LSHR;
}

/*
 * Evaluate eligible scalar instructions at generation time using checked
 * arithmetic.
 */
std::optional<std::int64_t> fold_scalar(OpCode op, std::int64_t left, std::int64_t right) {
    std::int64_t result{};
    switch (base_operation(op)) {
    case OpCode::ADD:
        if ((right > 0 && left > INT64_MAX - right) ||
            (right < 0 && left < INT64_MIN - right))
            return std::nullopt;
        result = left + right;
        break;
    case OpCode::LSUB:
        if ((right < 0 && left > INT64_MAX + right) ||
            (right > 0 && left < INT64_MIN + right))
            return std::nullopt;
        result = left - right;
        break;
    case OpCode::multiply:
        if (left == 0 || right == 0)
            return std::int64_t{};
        if ((left == -1 && right == INT64_MIN) || (right == -1 && left == INT64_MIN) ||
            (left > 0 ? (right > 0 ? left > INT64_MAX / right : right < INT64_MIN / left)
                      : (right > 0 ? left < INT64_MIN / right : right < INT64_MAX / left)))
            return std::nullopt;
        result = left * right;
        break;
    case OpCode::modulo:
        if (!right || (left == INT64_MIN && right == -1))
            return std::nullopt;
        result = left % right;
        break;
    case OpCode::floor_divide:
        if (!right || (left == INT64_MIN && right == -1))
            return std::nullopt;
        result = left / right;
        if (left % right && ((left < 0) != (right < 0)))
            --result;
        break;
    case OpCode::equal:
        return left == right;
    case OpCode::not_equal:
        return left != right;
    case OpCode::less:
        return left < right;
    case OpCode::less_equal:
        return left <= right;
    case OpCode::greater:
        return left > right;
    case OpCode::greater_equal:
        return left >= right;
    default:
        return std::nullopt;
    }
    return result;
}

Kind operation_kind(OpCode op, Kind left, Kind right) {
    op = base_operation(op);
    if (op >= OpCode::BITAND && op <= OpCode::BITXOR) {
        if (left == Kind::unset || right == Kind::unset)
            return Kind::unset;
        if (left != Kind::integer || right != Kind::integer)
            throw SourceError("native AOT: bitwise operands must be integers");
        return Kind::integer;
    }
    if (op == OpCode::equal || op == OpCode::not_equal || op == OpCode::less ||
        op == OpCode::less_equal || op == OpCode::greater || op == OpCode::greater_equal ||
        op == OpCode::LAND || op == OpCode::LOR) {
        return Kind::boolean;
    }
    if (op == OpCode::divide || left == Kind::floating || right == Kind::floating) {
        return Kind::floating;
    }
    if (op == OpCode::ADD && left == Kind::string && right == Kind::string) {
        return Kind::string;
    }
    return left == Kind::unset || right == Kind::unset ? Kind::unset : Kind::integer;
}

/*
 * Stores the converged type and stack information consumed by native emission.
 */
struct Analysis {
    std::vector<std::optional<State>> states;
    std::size_t stack_slots{};
    std::size_t protection_slots{};
};

/*
 * Propagate abstract execution state through branch targets and merge incoming
 * paths before optimization.
 */
Analysis analyze(const bytecode::Program &program, const bytecode::Function &function,
                 const std::vector<Signature> &signatures, std::size_t static_count,
                 const ObjectKinds &objects, const MemberKinds &members,
                 MemberKinds *inferred = nullptr) {
    Analysis result;
    result.states.resize(function.code_count);
    State initial;
    initial.locals.resize(function.local_count, Kind::unset);
    initial.statics.resize(static_count, Kind::unset);
    const auto function_index = static_cast<std::size_t>(&function - program.functions.data());
    std::copy(signatures[function_index].arguments.begin(),
              signatures[function_index].arguments.end(), initial.locals.begin());
    result.states[0] = initial;
    std::deque<std::uint32_t> pending{function.code_offset};
    const auto end = function.code_offset + function.code_count;
    /*
     * Merge incoming abstract state at each branch target. Changes must
     * propagate through the successor graph before lowering begins.
     */
    auto merge = [&](std::uint32_t target, const State &state) {
        if (target < function.code_offset || target >= end) {
            fail(function, target, "control flow escapes function");
        }
        auto &previous = result.states[target - function.code_offset];
        if (!previous) {
            previous = state;
            pending.push_back(target);
            return;
        }
        if (previous->stack.size() != state.stack.size()) {
            fail(function, target, "incompatible operand slots at control-flow merge");
        }
        if (previous->protection != state.protection)
            fail(function, target, "incompatible protection stack types at control-flow merge");
        auto combined = *previous;
        for (std::size_t index = 0; index < combined.stack.size(); ++index) {
            const auto incoming = state.stack[index];
            if (combined.stack[index] == incoming)
                continue;
            // During member inference, unset is unresolved type information.
            // Keep it conservative until member types converge, then require an exact match.
            if (!inferred || (combined.stack[index] != Kind::unset && incoming != Kind::unset))
                fail(function, target, "incompatible operand slots at control-flow merge");
            combined.stack[index] = Kind::unset;
        }
        auto merge_slots = [&](auto &slots, const auto &incoming) {
            for (std::size_t index = 0; index < slots.size(); ++index) {
                if (slots[index] != incoming[index]) {
                    if (slots[index] != Kind::unset && incoming[index] != Kind::unset) {
                        fail(function, target, "incompatible native slot types");
                    }
                    slots[index] = Kind::unset;
                }
            }
        };
        merge_slots(combined.locals, state.locals);
        merge_slots(combined.statics, state.statics);
        if (combined != *previous) {
            previous = std::move(combined);
            pending.push_back(target);
        }
    };
    while (!pending.empty()) {
        const auto pc = pending.front();
        pending.pop_front();
        auto state = *result.states[pc - function.code_offset];
        const auto &instruction = program.code[pc];
        auto pop = [&]() {
            if (state.stack.empty()) {
                fail(function, pc, "operand stack underflow");
            }
            const auto value = state.stack.back();
            state.stack.pop_back();
            return value;
        };
        const auto op = instruction.opcode;
        switch (op) {
        case OpCode::push_local:
            if (state.locals[instruction.a] == Kind::unset)
                fail(function, pc, "protection push reads an uninitialized local");
            state.protection.push_back(state.locals[instruction.a]);
            result.protection_slots = std::max(result.protection_slots, state.protection.size());
            break;
        case OpCode::pop_local:
            state.locals[instruction.a] = state.protection.back();
            state.protection.pop_back();
            break;
        case OpCode::nop:
            break;
        case OpCode::function_ref:
            state.stack.push_back(Kind::function_pointer);
            break;
        case OpCode::call_indirect: {
            bytecode::Function prototype{"", "_F" + program.strings[instruction.a], instruction.c,
                                         instruction.b};
            const auto target = signature(prototype, objects);
            for (std::size_t index = instruction.b; index-- > 0;) {
                const auto actual = pop();
                if (actual != target.arguments[index] && !(inferred && actual == Kind::unset))
                    fail(function, pc, "indirect call argument type mismatch");
            }
            const auto pointer = pop();
            if (pointer != Kind::function_pointer && !(inferred && pointer == Kind::unset))
                fail(function, pc, "indirect call requires fhandle");
            state.stack.push_back(target.result);
            break;
        }
        case OpCode::constant: {
            const auto &constant = program.constants[instruction.a];
            if (std::holds_alternative<std::int64_t>(constant) ||
                std::holds_alternative<std::uint64_t>(constant)) {
                state.stack.push_back(Kind::integer);
            } else if (std::holds_alternative<double>(constant)) {
                state.stack.push_back(Kind::floating);
            } else if (std::holds_alternative<bool>(constant)) {
                state.stack.push_back(Kind::boolean);
            } else if (std::holds_alternative<std::string>(constant)) {
                state.stack.push_back(Kind::string);
            } else if (std::holds_alternative<std::monostate>(constant) &&
                       pc + 1 < program.code.size() &&
                       program.code[pc + 1].opcode == OpCode::store_index &&
                       program.code[pc + 1].b == bytecode::handle_release) {
                state.stack.push_back(Kind::empty);
            } else {
                fail(function, pc,
                     "unsupported constant: " + bytecode::describe_constant(constant));
            }
            break;
        }
        case OpCode::LLCL:
            state.stack.push_back(state.locals[instruction.a]);
            break;
        case OpCode::SLCL: {
            const auto value = pop();
            state.locals[instruction.a] = value;
            if ((instruction.flags & bytecode::local_store_keep_flag) != 0) {
                state.stack.push_back(value);
            }
            break;
        }
        case OpCode::free_local:
            state.locals[instruction.a] = Kind::unset;
            break;
        case OpCode::pop:
            (void)pop();
            break;
        case OpCode::make_array: {
            if (instruction.a > 65536) {
                fail(function, pc, "native array capacity exceeded");
            }
            Kind element = objects.at("string");
            bool byte = false;
            if ((instruction.flags & bytecode::array_element_type_flag) != 0) {
                const auto &code = program.strings.at(instruction.b);
                element = code.size() == 1               ? code_kind(code[0])
                          : code == "__axiom_unsigned_i" ? Kind::integer
                          : code == "__axiom_unsigned_f" ? Kind::floating
                                                         : Kind::unset;
                byte = code == "y";
                if (element == Kind::unset && objects.contains(code)) {
                    element = objects.at(code);
                } else if (element == Kind::unset && code.starts_with("q")) {
                    bytecode::Function prototype{"", "_F" + code,
                                                 static_cast<std::uint32_t>(TypeKind::fhandle), 0};
                    element = signature(prototype, objects).result;
                }
                if (element == Kind::unset || element == Kind::empty) {
                    fail(function, pc, "unsupported native array element type: " + code);
                }
            } else if (instruction.a != 0 && !state.stack.empty()) {
                element = state.stack.back();
            }
            for (std::uint32_t index = 0; index < instruction.a; ++index) {
                const auto value = pop();
                if (value != element && !(inferred && value == Kind::unset)) {
                    fail(function, pc, "native array element type mismatch");
                }
            }
            state.stack.push_back(typed_list(element, byte));
            break;
        }
        case OpCode::array_size:
            if (const auto list = pop(); !list_kind(list) && !(inferred && list == Kind::unset)) {
                fail(function, pc, "native size requires List/array");
            }
            state.stack.push_back(Kind::integer);
            break;
        case OpCode::load_index: {
            const auto index = pop();
            const auto list = pop();
            if (index != Kind::integer && !(inferred && index == Kind::unset)) {
                fail(function, pc, "native indexing requires int");
            }
            if (list == objects.at("string")) {
                state.stack.push_back(list);
            } else if (list_kind(list)) {
                state.stack.push_back(element_kind(list, objects));
            } else if (inferred && list == Kind::unset) {
                state.stack.push_back(Kind::unset);
            } else {
                fail(function, pc, "native indexing requires List/array or string");
            }
            break;
        }
        case OpCode::store_index: {
            const auto value = pop();
            const auto index = pop();
            const auto list = pop();
            if (!list_kind(list) || index != Kind::integer ||
                (value != element_kind(list, objects) &&
                 !(instruction.b == bytecode::handle_release && value == Kind::empty))) {
                if (!inferred ||
                    (value != Kind::unset && list != Kind::unset && index != Kind::unset)) {
                    fail(function, pc, "native indexed assignment type mismatch");
                }
            }
            state.stack.push_back(value);
            break;
        }
        case OpCode::list_delete: {
            const auto index = pop();
            const auto list = pop();
            if ((!list_kind(list) || index != Kind::integer) &&
                !(inferred && (list == Kind::unset || index == Kind::unset))) {
                fail(function, pc, "native delete requires List and int");
            }
            state.stack.push_back(Kind::integer);
            break;
        }
        case OpCode::list_new: {
            const auto value = pop();
            const auto list = pop();
            if ((!list_kind(list) || value != element_kind(list, objects)) &&
                !(inferred && (list == Kind::unset || value == Kind::unset))) {
                fail(function, pc, "native append element type mismatch");
            }
            state.stack.push_back(Kind::integer);
            break;
        }
        case OpCode::throw_value:
            if (!object_kind(pop())) {
                fail(function, pc, "native throw requires an Error object");
            }
            continue;
        case OpCode::new_object:
            if (instruction.b > 65535) {
                fail(function, pc, "object member count exceeds native arena capacity");
            }
            state.stack.push_back(objects.at(program.strings[instruction.a]));
            break;
        case OpCode::store_member: {
            const auto value = pop();
            const auto receiver = pop();
            if (!object_kind(receiver) || value == Kind::empty ||
                (value == Kind::unset && !inferred)) {
                fail(function, pc, "member store requires an object and initialized value");
            }
            if (inferred && value != Kind::unset) {
                const auto key = std::make_pair(receiver, instruction.a);
                if (auto found = inferred->find(key);
                    found != inferred->end() && found->second != value) {
                    fail(function, pc, "inconsistent native member type");
                }
                (*inferred)[key] = value;
            }
            state.stack.push_back(value);
            break;
        }
        case OpCode::load_member: {
            const auto receiver = pop();
            if (!object_kind(receiver)) {
                fail(function, pc, "member load requires an object");
            }
            const auto found = members.find({receiver, instruction.a});
            if (found == members.end() && !inferred) {
                fail(function, pc,
                     "native member type cannot be inferred from reachable member stores");
            }
            state.stack.push_back(found == members.end() ? Kind::unset : found->second);
            break;
        }
        case OpCode::load_static:
            state.stack.push_back(state.statics[instruction.a]);
            break;
        case OpCode::store_static: {
            const auto value = pop();
            state.statics[instruction.a] = value;
            state.stack.push_back(value);
            break;
        }
        case OpCode::call:
        case OpCode::LCALL: {
            const auto &target = signatures[instruction.a];
            if (instruction.b != target.arguments.size()) {
                fail(function, pc, "call argument count does not match native signature");
            }
            for (std::size_t index = instruction.b; index-- > 0;) {
                const auto actual = pop();
                if (actual != target.arguments[index] && !(inferred && actual == Kind::unset)) {
                    fail(function, pc, "call argument type does not match native signature");
                }
            }
            if (op == OpCode::call) {
                state.stack.push_back(target.result);
            } else {
                state.locals[instruction.c] = target.result;
            }
            break;
        }
        case OpCode::jump:
            merge(instruction.a, state);
            continue;
        case OpCode::BR:
            if (const auto value = pop();
                value != Kind::boolean && !(inferred && value == Kind::unset)) {
                fail(function, pc, "branch requires bool");
            }
            merge(instruction.a, state);
            merge(instruction.b, state);
            continue;
        case OpCode::LIFJUMP:
            if (state.locals[instruction.a] != Kind::boolean &&
                !(inferred && state.locals[instruction.a] == Kind::unset)) {
                fail(function, pc, "branch requires initialized bool slot");
            }
            merge(instruction.b, state);
            merge(instruction.c, state);
            continue;
        case OpCode::RET: {
            const auto value = instruction.a == 1 ? pop() : Kind::empty;
            if (value != signatures[function_index].result && !(inferred && value == Kind::unset)) {
                fail(function, pc, "return type does not match native signature");
            }
            continue;
        }
        case OpCode::negate: {
            const auto kind = pop();
            state.stack.push_back(kind);
            break;
        }
        case OpCode::SHL:
        case OpCode::SHR:
        case OpCode::LSHL:
        case OpCode::LSHR: {
            const bool local = op == OpCode::LSHL || op == OpCode::LSHR;
            const auto count = local ? state.locals[instruction.b] : pop();
            const auto input = local ? state.locals[instruction.a] : pop();
            using S = bytecode::ShiftKind;
            const auto mode = static_cast<S>(instruction.flags);
            const auto expected = mode == S::floating  ? Kind::floating
                                  : mode == S::boolean ? Kind::boolean
                                  : mode == S::string  ? Kind::string
                                                       : Kind::integer;
            if (count != Kind::integer && !(inferred && count == Kind::unset))
                fail(function, pc, "shift count must be integer");
            if (input != expected && !(inferred && input == Kind::unset))
                fail(function, pc, "shift input type does not match encoded kind");
            if (local)
                state.locals[instruction.c] = expected;
            else
                state.stack.push_back(expected);
            break;
        }
        case OpCode::checked_unsigned: {
            const auto right = pop();
            const auto left = instruction.a == 0 ? right : pop();
            const auto expected = instruction.b == 0 || instruction.b == 3 ? Kind::integer : Kind::floating;
            const bool integer_division =
                instruction.a == static_cast<std::uint32_t>(OpCode::divide) &&
                left == Kind::integer && right == Kind::integer;
            if (!integer_division && (left != expected || right != expected) &&
                !(inferred && (left == Kind::unset || right == Kind::unset)))
                fail(function, pc, "invalid unsigned scalar operands");
            const auto operation = static_cast<OpCode>(instruction.a);
            const bool comparison = operation == OpCode::equal || operation == OpCode::not_equal ||
                operation == OpCode::less || operation == OpCode::less_equal ||
                operation == OpCode::greater || operation == OpCode::greater_equal;
            state.stack.push_back(comparison ? Kind::boolean : expected);
            break;
        }
        case OpCode::BITNOT:
        case OpCode::LBITNOT: {
            const auto input = op == OpCode::BITNOT ? pop() : state.locals[instruction.a];
            if (input != Kind::integer && !(inferred && input == Kind::unset))
                fail(function, pc, "! operand must be integer");
            if (op == OpCode::BITNOT)
                state.stack.push_back(Kind::integer);
            else
                state.locals[instruction.c] = Kind::integer;
            break;
        }
        case OpCode::LNEG:
            state.locals[instruction.c] = state.locals[instruction.a];
            break;
        default:
            if (local_binary(op)) {
                state.locals[instruction.c] =
                    operation_kind(op, state.locals[instruction.a], state.locals[instruction.b]);
            } else if (op == OpCode::ADD || op == OpCode::subtract || op == OpCode::multiply || op == OpCode::divide ||
                       op == OpCode::modulo || op == OpCode::floor_divide || op == OpCode::equal ||
                       op == OpCode::not_equal || op == OpCode::less || op == OpCode::less_equal ||
                       op == OpCode::greater || op == OpCode::greater_equal ||
                       (op >= OpCode::BITAND && op <= OpCode::BITXOR)) {
                const auto right = pop();
                const auto left = pop();
                state.stack.push_back(operation_kind(op, left, right));
            } else {
                fail(function, pc,
                     "unsupported opcode " + bytecode::opcode_name(op) +
                         "; native AOT never falls back to VM execution");
            }
        }
        result.stack_slots = std::max(result.stack_slots, state.stack.size());
        merge(pc + 1, state);
    }
    return result;
}

// Both formats use Intel instruction operands. GAS explicitly enables Intel syntax.
/*
 * Centralizes syntax-dependent assembly output so instruction lowering can use
 * common operations.
 */
class Emitter {
  public:
    std::ostringstream text;
    bool masm{configured_assembly_syntax() == AssemblySyntax::masm};
    bool unchecked_integer{};
    bool managed_heap{};
    std::vector<int> local_registers;

    void line(const std::string &value) {
        text << "    " << value << '\n';
    }

    void label(const std::string &value) {
        text << value << ":\n";
    }

    std::string memory(std::size_t slot) const {
        constexpr const char *registers[] = {"rbx", "r12", "r13", "r14", "r15"};
        if (slot < local_registers.size() && local_registers[slot] >= 0)
            return registers[local_registers[slot]];
        return pointer("[rbp-" + std::to_string(8 * (slot + 1)) + "]");
    }

    std::string pointer(const std::string &value) const {
        return (masm ? "QWORD PTR " : "qword ptr ") + value;
    }

    void comment(const std::string &value) {
        text << (masm ? "; " : "# ");
        constexpr char digits[] = "0123456789abcdef";
        std::size_t column{};
        for (const unsigned char byte : value) {
            const auto width = byte >= 32 && byte < 127 ? 1u : 4u;
            if (column + width > 160) {
                text << '\n' << (masm ? "; " : "# ");
                column = 0;
            }
            column += width;
            if (byte >= 32 && byte < 127) {
                text << static_cast<char>(byte);
            } else {
                text << "\\x" << digits[byte >> 4] << digits[byte & 15];
            }
        }
        text << '\n';
    }

    void begin(const std::string &name, bool visible = false) {
#if defined(__APPLE__)
        if (visible && !masm) {
            text << ".globl _" << name << "\n_" << name << ":\n";
        }
#endif
        if (visible) {
            text << (masm ? "PUBLIC " : ".globl ") << name << '\n';
        }
        if (masm) {
            text << name << " PROC\n";
        } else {
            label(name);
        }
    }

    void end(const std::string &name) {
        if (masm) {
            text << name << " ENDP\n";
        }
    }
};

/*
 * Describes whether an ABI argument travels through a register or a stack
 * location.
 */
struct ArgumentLocation {
    std::string reg;
    std::size_t stack_index{};
};

/*
 * Assign parameters to the target ABI locations in declaration order.
 */
std::vector<ArgumentLocation> argument_locations(const Signature &signature) {
    std::vector<ArgumentLocation> result;
#if defined(_WIN32)
    constexpr const char *registers[] = {"rcx", "rdx", "r8", "r9"};
    for (std::size_t index = 0; index < signature.arguments.size(); ++index) {
        if (index < 4) {
            result.push_back({signature.arguments[index] == Kind::floating
                                  ? "xmm" + std::to_string(index)
                                  : registers[index],
                              0});
        } else {
            result.push_back({{}, index - 4});
        }
    }
#else
    constexpr const char *registers[] = {"rdi", "rsi", "rdx", "rcx", "r8", "r9"};
    std::size_t gp{}, fp{}, stack{};
    for (const auto kind : signature.arguments) {
        if (kind == Kind::floating && fp < 8) {
            result.push_back({"xmm" + std::to_string(fp++), 0});
        } else if (kind != Kind::floating && gp < 6) {
            result.push_back({registers[gp++], 0});
        } else {
            result.push_back({{}, stack++});
        }
    }
#endif
    return result;
}

constexpr std::size_t shadow_space() {
#if defined(_WIN32)
    return 32;
#else
    return 0;
#endif
}

std::string fn_label(std::size_t index) {
    return "axiom_fn_" + std::to_string(index);
}

std::string pc_label(std::uint32_t pc) {
    return "axiom_pc_" + std::to_string(pc);
}

std::string runtime_symbol(const std::string &name) {
#if defined(__APPLE__)
    return "_" + name;
#else
    return name;
#endif
}

void native_call(Emitter &output, const std::string &name,
                 const std::vector<std::pair<std::string, Kind>> &arguments) {
    for (std::size_t index = 0; index < arguments.size(); ++index) {
        const auto offset = shadow_space() + index * 16;
        output.line("mov rax, " + arguments[index].first);
        output.line("mov " + output.pointer("[rsp+" + std::to_string(offset) + "]") + ", rax");
        output.line("mov " + output.pointer("[rsp+" + std::to_string(offset + 8) + "]") + ", " +
                    std::to_string(member_tag(arguments[index].second)));
    }
#if defined(_WIN32)
    output.line("lea rcx, [rsp+" + std::to_string(shadow_space()) + "]");
#else
    output.line("lea rdi, [rsp]");
#endif
    output.line("call " + runtime_symbol(name));
}

void check_integer(Emitter &output, const std::string & = "rax") {
    if (output.unchecked_integer)
        return;
    output.line("jo axiom_native_trap");
}

void floating_operand(Emitter &output, const std::string &xmm, const std::string &reg, Kind kind) {
    output.line((kind == Kind::floating ? "movq " : "cvtsi2sd ") + xmm + ", " + reg);
}

void check_unsigned_float(Emitter &output) {
    output.line("mov r11, 9218868437227405312"); // IEEE 754 positive infinity.
    output.line("cmp rax, r11");
    output.line("jae axiom_native_trap");
}

void binary(Emitter &output, OpCode original, Kind left, Kind right, bool unsigned_result = false) {
    if (left == Kind::unset || right == Kind::unset || left == Kind::empty ||
        right == Kind::empty) {
        throw SourceError("native AOT: use of uninitialized or void operand");
    }
    if (left == Kind::string || right == Kind::string || object_kind(left) || object_kind(right)) {
        throw SourceError("native string/object arithmetic is not yet supported");
    }
    const auto op = base_operation(original);
    const bool comparison = op == OpCode::equal || op == OpCode::not_equal || op == OpCode::less ||
                            op == OpCode::less_equal || op == OpCode::greater ||
                            op == OpCode::greater_equal;
    if (unsigned_result && left == Kind::integer && right == Kind::integer) {
        if (comparison) {
            output.line("cmp rax, r10");
            const auto condition = op == OpCode::equal ? "e" : op == OpCode::not_equal ? "ne"
                : op == OpCode::less ? "b" : op == OpCode::less_equal ? "be"
                : op == OpCode::greater ? "a" : "ae";
            output.line("set" + std::string(condition) + " al");
            output.line("movzx eax, al");
            return;
        }
        switch (op) {
        case OpCode::ADD:
        case OpCode::LSUB:
            output.line(std::string(op == OpCode::ADD ? "add" : "sub") + " rax, r10");
            output.line("jc axiom_native_trap");
            return;
        case OpCode::multiply:
            output.line("mul r10");
            output.line("jc axiom_native_trap");
            return;
        case OpCode::modulo:
        case OpCode::floor_divide:
            output.line("test r10, r10");
            output.line("jz axiom_native_trap");
            output.line("xor edx, edx");
            output.line("div r10");
            if (op == OpCode::modulo)
                output.line("mov rax, rdx");
            return;
        case OpCode::divide:
            // Convert each unsigned word via exact 32-bit halves.
            for (const auto &[reg, xmm] : {std::pair{"rax", "xmm4"}, std::pair{"r10", "xmm5"}}) {
                output.line("mov r11, " + std::string(reg));
                output.line("shr r11, 32");
                output.line("cvtsi2sd " + std::string(xmm) + ", r11");
                output.line("mov r11, 4751297606875873280");
                output.line("movq xmm0, r11");
                output.line("mulsd " + std::string(xmm) + ", xmm0");
                output.line("mov r11d, " + std::string(reg == std::string("rax") ? "eax" : "r10d"));
                output.line("cvtsi2sd xmm0, r11");
                output.line("addsd " + std::string(xmm) + ", xmm0");
            }
            output.line("test r10, r10");
            output.line("jz axiom_native_trap");
            output.line("divsd xmm4, xmm5");
            output.line("movq rax, xmm4");
            return;
        default:
            break;
        }
    }
    if (op >= OpCode::BITAND && op <= OpCode::BITXOR) {
        if (left != Kind::integer || right != Kind::integer)
            throw SourceError("native AOT: bitwise operands must be integers");
        output.line(std::string(op == OpCode::BITAND  ? "and"
                                : op == OpCode::BITOR ? "or"
                                                      : "xor") +
                    " rax, r10");
        if (!unsigned_result)
            check_integer(output);
        return;
    }
    if (op == OpCode::LAND || op == OpCode::LOR) {
        if (left != Kind::boolean || right != Kind::boolean) {
            throw SourceError("native AOT: logical operands must be bool");
        }
        output.line(std::string(op == OpCode::LAND ? "and" : "or") + " rax, r10");
        return;
    }
    if (left == Kind::boolean || right == Kind::boolean) {
        if (left != right || (op != OpCode::equal && op != OpCode::not_equal)) {
            throw SourceError("native AOT: unsupported bool operands");
        }
    }
    const bool floating = left == Kind::floating || right == Kind::floating || op == OpCode::divide;
    if (floating) {
        floating_operand(output, "xmm4", "rax", left);
        floating_operand(output, "xmm5", "r10", right);
        if (comparison) {
            output.line("ucomisd xmm4, xmm5");
        } else {
            if (op == OpCode::divide) {
                output.line("xorpd xmm0, xmm0");
                output.line("ucomisd xmm5, xmm0");
                // NaN is not zero. Ordered zero alone traps.
                output.line("sete al");
                output.line("setnp r11b");
                output.line("and al, r11b");
                output.line("test al, al");
                output.line("jnz axiom_native_trap");
            }
            const auto mnemonic = op == OpCode::ADD          ? "addsd"
                                  : op == OpCode::LSUB ? "subsd"
                                  : op == OpCode::multiply   ? "mulsd"
                                  : op == OpCode::divide     ? "divsd"
                                                             : nullptr;
            if (!mnemonic) {
                throw SourceError("native AOT: unsupported floating operation");
            }
            output.line(std::string(mnemonic) + " xmm4, xmm5");
            output.line("movq rax, xmm4");
            return;
        }
    } else if (comparison) {
        output.line("cmp rax, r10");
    } else {
        switch (op) {
        case OpCode::ADD:
            output.line("add rax, r10");
            break;
        case OpCode::LSUB:
            output.line("sub rax, r10");
            break;
        case OpCode::multiply:
            output.line("imul rax, r10");
            break;
        case OpCode::modulo:
            output.line("test r10, r10");
            output.line("jz axiom_native_trap");
            output.line("mov r11, -9223372036854775808");
            output.line("cmp rax, r11");
            output.line("sete r11b");
            output.line("cmp r10, -1");
            output.line("sete dl");
            output.line("and r11b, dl");
            output.line("jnz axiom_native_trap");
            output.line("cqo");
            output.line("idiv r10");
            output.line("mov rax, rdx");
            return;
        case OpCode::floor_divide:
            output.line("test r10, r10");
            output.line("jz axiom_native_trap");
            output.line("mov r11, -9223372036854775808");
            output.line("cmp rax, r11");
            output.line("sete r11b");
            output.line("cmp r10, -1");
            output.line("sete dl");
            output.line("and r11b, dl");
            output.line("jnz axiom_native_trap");
            output.line("cqo");
            output.line("idiv r10");
            // Floor = truncating quotient - 1 when a nonzero remainder and
            // divisor have opposite signs. Avoid labels inside this shared emitter.
            output.line("mov r11, rdx");
            output.line("xor r11, r10");
            output.line("shr r11, 63");
            output.line("test rdx, rdx");
            output.line("setne dl");
            output.line("movzx edx, dl");
            output.line("and r11, rdx");
            output.line("sub rax, r11");
            if (!unsigned_result)
                check_integer(output);
            return;
        default:
            throw SourceError("native AOT: unsupported integer operation");
        }
        if (unsigned_result)
            output.line("jo axiom_native_trap");
        else
            check_integer(output);
        return;
    }
    const auto condition = op == OpCode::equal        ? "e"
                           : op == OpCode::not_equal  ? "ne"
                           : op == OpCode::less       ? (floating ? "b" : "l")
                           : op == OpCode::less_equal ? (floating ? "be" : "le")
                           : op == OpCode::greater    ? (floating ? "a" : "g")
                                                      : (floating ? "ae" : "ge");
    output.line("set" + std::string(condition) + " al");
    if (floating && (op == OpCode::equal || op == OpCode::less || op == OpCode::less_equal)) {
        output.line("setnp r11b");
        output.line("and al, r11b");
    } else if (floating && op == OpCode::not_equal) {
        output.line("setp r11b");
        output.line("or al, r11b");
    }
    output.line("movzx eax, al");
}

// GCC VRP can ICE on this large control-flow emitter. Keep other optimizations enabled.
#if defined(__GNUC__) && !defined(__clang__)
__attribute__((optimize("no-tree-vrp")))
#endif
/*
 * Lower a function using its verified analysis, preserving the native calling
 * convention and stack frame.
 */
void emit_function(Emitter &output, const bytecode::Program &program, std::size_t index,
                   const std::vector<Signature> &signatures, const Analysis &analysis,
                   const MemberKinds &members, const ObjectKinds &objects) {
    const auto &function = program.functions[index];
    const auto &type = signatures[index];
    std::vector<bool> eligible(function.local_count, true);
    for (std::size_t n = 0; n < function.parameter_count; ++n)
        eligible[n] = false; // Incoming arguments are normalized in canonical slots.
    for (const auto &state : analysis.states)
        if (state)
            for (std::size_t n = 0; n < state->locals.size(); ++n)
                if (state->locals[n] != Kind::unset && state->locals[n] != Kind::integer &&
                    state->locals[n] != Kind::boolean)
                    eligible[n] = false;
    /*
     * Allocate eligible live local values to physical registers, allowing non-
     * overlapping live ranges to reuse registers.
     */
    auto allocation = allocate_local_registers(program, function, eligible);
    constexpr const char *saved[] = {"rbx", "r12", "r13", "r14", "r15"};
    output.local_registers = allocation.slots;
    /*
     * Lay out reserved protection-stack storage separately from the expression
     * stack and local spill slots.
     */
    const auto protection_base =
        static_cast<std::size_t>(function.local_count) + analysis.stack_slots;
    const auto depth_slot = protection_base + analysis.protection_slots;
    std::size_t outgoing = shadow_space() + 32; // Two native entity argument records.
    for (std::uint32_t pc = function.code_offset; pc < function.code_offset + function.code_count;
         ++pc) {
        const auto &instruction = program.code[pc];
        if (instruction.opcode == OpCode::call || instruction.opcode == OpCode::LCALL ||
            instruction.opcode == OpCode::call_indirect) {
            bytecode::Function prototype{"",
                                         "_F" + (instruction.opcode == OpCode::call_indirect
                                                     ? program.strings[instruction.a]
                                                     : ""),
                                         instruction.c, instruction.b};
            const auto target = instruction.opcode == OpCode::call_indirect
                                    ? signature(prototype, objects)
                                    : signatures[instruction.a];
            for (const auto &location : argument_locations(target)) {
                if (location.reg.empty()) {
                    outgoing = std::max(outgoing, shadow_space() + (location.stack_index + 1) * 8);
                }
            }
        }
    }
    if (((depth_slot + 1 + allocation.registers) * 8 + outgoing + 15) > 4096) {
        allocation.slots.assign(function.local_count, -1);
        allocation.registers = 0;
        allocation.assigned = 0;
        output.local_registers = allocation.slots;
    }
    /*
     * Reserve aligned stack space for locals, temporaries and saved register
     * state under the target calling convention.
     */
    const auto frame_size =
        ((depth_slot + 1 + allocation.registers) * 8 + outgoing + 15) & ~std::size_t{15};
    if (frame_size > 4096) {
        fail(function, function.code_offset, "native stack frame exceeds 4096 bytes");
    }
    output.comment("function[" + std::to_string(index) + "] " + function.name + " " +
                   function.symbol);
    output.begin(fn_label(index));
    output.line("push rbp");
    output.line("mov rbp, rsp");
    output.line("sub rsp, " + std::to_string(frame_size));
    if (output.managed_heap) {
        for (std::size_t offset = 0; offset < frame_size; offset += 8)
            output.line("mov " + output.pointer("[rsp+" + std::to_string(offset) + "]") + ", 0");
    }
    for (std::size_t n = 0; n < allocation.registers; ++n)
        output.line("mov " + output.memory(depth_slot + 1 + n) + ", " + saved[n]);
    for (std::size_t n = 0; n < allocation.slots.size(); ++n)
        if (allocation.slots[n] >= 0)
            output.comment("local[" + std::to_string(n) +
                           "] register=" + saved[allocation.slots[n]]);
    output.line("cmp r10, 32");
    output.line("jae axiom_native_trap");
    output.line("mov " + output.memory(depth_slot) + ", r10");
    const auto locations = argument_locations(type);
    // Save all incoming registers before normalization uses any scratch registers.
    for (std::size_t argument = 0; argument < locations.size(); ++argument) {
        const auto &location = locations[argument];
        if (location.reg.empty()) {
            output.line("mov rax, " +
                        output.pointer(
                            "[rbp+" +
                            std::to_string(16 + shadow_space() + location.stack_index * 8) + "]"));
            output.line("mov " + output.memory(argument) + ", rax");
        } else {
            output.line(std::string(type.arguments[argument] == Kind::floating ? "movq " : "mov ") +
                        output.memory(argument) + ", " + location.reg);
        }
    }
    for (std::size_t argument = 0; argument < type.arguments.size(); ++argument) {
        if (type.arguments[argument] == Kind::boolean || type.bytes[argument]) {
            output.line("mov rax, " + output.memory(argument));
            output.line("movzx eax, al");
            if (type.arguments[argument] == Kind::boolean) {
                output.line("test eax, eax");
                output.line("setne al");
                output.line("movzx eax, al");
            }
            output.line("mov " + output.memory(argument) + ", rax");
        } else if (type.arguments[argument] == Kind::integer && !type.unsigned_scalars[argument]) {
            output.line("mov rax, " + output.memory(argument));
            output.line("test eax, eax"); // Clear OF before checking caller-provided int.
            check_integer(output);
        } else if (type.arguments[argument] == Kind::string) {
            output.line("mov rax, " + output.memory(argument));
            output.line("test rax, rax");
            output.line("jz axiom_native_trap");
            output.line("cmp " + output.pointer("[rax]") + ", 1073741824");
            output.line("ja axiom_native_trap");
        } else if (object_kind(type.arguments[argument])) {
            output.line("cmp " + output.memory(argument) + ", 0");
            output.line("je axiom_native_trap");
        } else if (list_kind(type.arguments[argument])) {
            output.line("mov rax, " + output.memory(argument));
            output.line("call axiom_native_check_list");
        }
    }
    // Forward scalar expression operands within a basic block. Deferred values
    // are constants or callee-saved local registers, never scratch registers.
    // Materialize snapshots before register writes, calls and control-flow joins.
    /*
     * Refer to an expression-stack slot in the native frame when a value is
     * not available directly in a register.
     */
    auto temporary = [&](std::size_t slot) {
        return output.memory(function.local_count + slot);
    };
    std::map<std::size_t, std::string> forwarded;
    std::vector<std::optional<std::int64_t>> known_locals(function.local_count);
    /*
     * Recover an available compile-time value for a stack operand so safe
     * scalar operations can be folded.
     */
    auto known_operand = [&](std::size_t slot) -> std::optional<std::int64_t> {
        const auto found = forwarded.find(slot);
        if (found == forwarded.end())
            return std::nullopt;
        const auto &value = found->second;
        std::int64_t number{};
        const auto end = value.data() + value.size();
        const auto parsed = std::from_chars(value.data(), end, number);
        if (parsed.ec == std::errc{} && parsed.ptr == end)
            return number;
        return std::nullopt;
    };
    /*
     * Commit pending forwarded values before their registers or backing
     * storage can be overwritten.
     */
    auto materialize = [&](const std::string &overwritten = std::string{}) {
        for (auto it = forwarded.begin(); it != forwarded.end();) {
            if (!overwritten.empty() && it->second != overwritten) {
                ++it;
                continue;
            }
            output.line("mov rax, " + it->second);
            output.line("mov " + temporary(it->first) + ", rax");
            it = forwarded.erase(it);
        }
    };
    std::set<std::uint32_t> block_entries;
    for (std::uint32_t pc = function.code_offset; pc < function.code_offset + function.code_count;
         ++pc) {
        const auto &instruction = program.code[pc];
        if (instruction.opcode == OpCode::jump || instruction.opcode == OpCode::BR)
            block_entries.insert(instruction.a);
        if (instruction.opcode == OpCode::BR || instruction.opcode == OpCode::LIFJUMP)
            block_entries.insert(instruction.b);
        if (instruction.opcode == OpCode::LIFJUMP)
            block_entries.insert(instruction.c);
    }
    std::optional<std::string> fused_condition;
    for (std::uint32_t pc = function.code_offset; pc < function.code_offset + function.code_count;
         ++pc) {
        const auto &incoming = analysis.states[pc - function.code_offset];
        if (!incoming) {
            continue;
        }
        const auto &state = *incoming;
        const auto &instruction = program.code[pc];
        const auto op = instruction.opcode;
        const auto size = state.stack.size();
        std::erase_if(forwarded, [&](const auto &entry) {
            return entry.first >= size;
        });
        if (block_entries.contains(pc)) {
            materialize(); // Fallthrough stores precede the join label.
            std::fill(known_locals.begin(), known_locals.end(), std::nullopt);
        }
        const bool scalar_constant =
            op == OpCode::constant &&
            (std::holds_alternative<std::int64_t>(program.constants[instruction.a]) ||
             std::holds_alternative<bool>(program.constants[instruction.a]));
        const bool scalar_load = op == OpCode::LLCL && (known_locals[instruction.a] ||
                                                        output.local_registers[instruction.a] >= 0);
        const bool scalar_store = op == OpCode::SLCL && (state.stack.back() == Kind::integer ||
                                                         state.stack.back() == Kind::boolean);
        const bool register_arithmetic =
            (op == OpCode::LADD || op == OpCode::LSUB || op == OpCode::LMUL) &&
            state.locals[instruction.a] == Kind::integer &&
            state.locals[instruction.b] == Kind::integer;
        const bool scalar_comparison =
            (op == OpCode::equal || op == OpCode::not_equal || op == OpCode::less ||
             op == OpCode::less_equal || op == OpCode::greater || op == OpCode::greater_equal) &&
            size >= 2 && state.stack[size - 2] == state.stack[size - 1] &&
            (state.stack.back() == Kind::integer ||
             (state.stack.back() == Kind::boolean &&
              (op == OpCode::equal || op == OpCode::not_equal)));
        const bool local_pair = local_binary(op);
        const bool stack_pair = scalar_comparison || op == OpCode::ADD || op == OpCode::subtract || op == OpCode::multiply ||
                                op == OpCode::modulo || op == OpCode::floor_divide;
        std::optional<std::int64_t> folded;
        if (local_pair || (stack_pair && size >= 2)) {
            const auto left_kind = local_pair ? state.locals[instruction.a] : state.stack[size - 2];
            const auto right_kind = local_pair ? state.locals[instruction.b] : state.stack.back();
            const auto base = base_operation(op);
            const bool bool_equality =
                left_kind == Kind::boolean && (base == OpCode::equal || base == OpCode::not_equal);
            if (left_kind == right_kind && (left_kind == Kind::integer || bool_equality)) {
                const auto left =
                    local_pair ? known_locals[instruction.a] : known_operand(size - 2);
                const auto right =
                    local_pair ? known_locals[instruction.b] : known_operand(size - 1);
                if (left && right)
                    folded = fold_scalar(op, *left, *right);
            }
        }
        const auto stored_constant =
            scalar_store ? known_operand(size - 1) : std::optional<std::int64_t>{};
        if (local_pair || op == OpCode::LCALL || op == OpCode::LNEG || op == OpCode::LBITNOT)
            known_locals[instruction.c] = folded;
        else if (op == OpCode::SLCL)
            known_locals[instruction.a] = stored_constant;
        else if (op == OpCode::pop_local || op == OpCode::free_local)
            known_locals[instruction.a].reset();
        if (!(scalar_constant || scalar_load || scalar_store || register_arithmetic ||
              scalar_comparison || folded || op == OpCode::nop || op == OpCode::pop ||
              op == OpCode::RET || op == OpCode::BR))
            materialize();
        if (register_arithmetic || (local_pair && folded))
            materialize(output.memory(instruction.c));
        auto operand = [&](const std::string &address) {
            for (const auto &[slot, source] : forwarded)
                if (temporary(slot) == address)
                    return source;
            return address;
        };
        auto load = [&](const std::string &reg, const std::string &address) {
            const auto source = operand(address);
            if (reg != source)
                output.line("mov " + reg + ", " + source);
        };
        auto store = [&](const std::string &address) {
            std::erase_if(forwarded, [&](const auto &entry) {
                return temporary(entry.first) == address;
            });
            if (address != "rax")
                output.line("mov " + address + ", rax");
        };
        output.label(pc_label(pc));
        output.comment(std::to_string(pc) + " " + bytecode::opcode_name(op) + " " +
                       bytecode::instruction_annotation(program, instruction));
        if (folded) {
            if (local_pair) {
                output.line("mov rax, " + std::to_string(*folded));
                store(output.memory(instruction.c));
            } else {
                forwarded[size - 2] = std::to_string(*folded);
                forwarded.erase(size - 1);
            }
            continue;
        }
        try {
            switch (op) {
            case OpCode::nop:
            case OpCode::pop:
                break;
            case OpCode::free_local:
                if (output.managed_heap)
                    output.line("mov " + output.memory(instruction.a) + ", 0");
                break;
            case OpCode::function_ref:
                output.line("lea rax, [" + std::string(output.masm ? "" : "rip+") +
                            fn_label(instruction.a) + "]");
                store(temporary(size));
                break;
            case OpCode::constant: {
                const auto &constant = program.constants[instruction.a];
                if (auto integer = std::get_if<std::int64_t>(&constant)) {
                    forwarded[size] = std::to_string(*integer);
                    break;
                } else if (auto unsigned_value = std::get_if<std::uint64_t>(&constant)) {
                    output.line("mov rax, " + std::to_string(*unsigned_value));
                } else if (auto floating = std::get_if<double>(&constant)) {
                    output.line("mov rax, " +
                                std::to_string(std::bit_cast<std::uint64_t>(*floating)));
                } else if (std::holds_alternative<std::string>(constant)) {
                    output.line("lea rax, [" + std::string(output.masm ? "" : "rip+") +
                                "axiom_str_" + std::to_string(instruction.a) + "]");
                } else {
                    forwarded[size] = std::holds_alternative<std::monostate>(constant) ? "0"
                                      : std::get<bool>(constant)                       ? "1"
                                                                                       : "0";
                    break;
                }
                store(temporary(size));
                break;
            }
            case OpCode::LLCL:
                if (state.locals[instruction.a] == Kind::unset) {
                    throw SourceError("use of uninitialized local variable");
                }
                if (known_locals[instruction.a]) {
                    forwarded[size] = std::to_string(*known_locals[instruction.a]);
                    break;
                }
                if (scalar_load) {
                    forwarded[size] = output.memory(instruction.a);
                    break;
                }
                load("rax", output.memory(instruction.a));
                store(temporary(size));
                break;
            case OpCode::SLCL:
                if ((instruction.flags & bytecode::local_store_keep_flag) != 0 &&
                    (state.stack.back() == Kind::unset || state.stack.back() == Kind::empty)) {
                    throw SourceError("use of uninitialized local variable");
                }
                {
                    const auto destination = output.memory(instruction.a);
                    const auto source = operand(temporary(size - 1));
                    if (destination != source) {
                        materialize(destination);
                        load("rax", temporary(size - 1));
                        store(destination);
                    }
                    if (stored_constant)
                        forwarded[size - 1] = std::to_string(*stored_constant);
                    else if (scalar_store && output.local_registers[instruction.a] >= 0)
                        forwarded[size - 1] = destination;
                }
                break;
            case OpCode::push_local:
                load("rax", output.memory(instruction.a));
                store(output.memory(protection_base + state.protection.size()));
                break;
            case OpCode::pop_local:
                load("rax", output.memory(protection_base + state.protection.size() - 1));
                store(output.memory(instruction.a));
                break;
            case OpCode::new_object: {
                const auto name = program.strings[instruction.a];
                const auto count = name == "string" || name == "file" ? 1u : instruction.b;
                output.line("mov rax, " + std::to_string(8ull + 16ull * count));
                output.line("call axiom_native_allocate");
                output.line("mov " + output.pointer("[rax]") + ", " + std::to_string(count));
                if (program.strings[instruction.a] == "string") {
                    output.line("lea r11, [" + std::string(output.masm ? "" : "rip+") +
                                "axiom_empty_str]");
                    output.line("mov " + output.pointer("[rax+8]") + ", r11");
                    output.line("mov " + output.pointer("[rax+16]") + ", 5");
                }
                store(temporary(size));
                break;
            }
            case OpCode::make_array:
                if (instruction.a != 0) {
                    load("r11", temporary(size - instruction.a));
                    output.line("mov " +
                                output.pointer("[rsp+" + std::to_string(shadow_space()) + "]") +
                                ", r11");
                }
                output.line("mov eax, 24");
                output.line("call axiom_native_allocate");
                store(temporary(size - instruction.a));
                if (instruction.a != 0) {
                    output.line("mov rax, " + std::to_string(instruction.a * 8ull));
                    output.line("call axiom_native_allocate");
                    // Stack values are copied backwards: destination replaces the first element slot.
                    for (std::uint32_t slot = instruction.a; slot-- > 1;) {
                        load("r11", temporary(size - instruction.a + slot));
                        output.line("mov " +
                                    output.pointer("[rax+" + std::to_string(slot * 8ull) + "]") +
                                    ", r11");
                    }
                    load("r11", output.pointer("[rsp+" + std::to_string(shadow_space()) + "]"));
                    output.line("mov " + output.pointer("[rax]") + ", r11");
                    load("r10", temporary(size - instruction.a));
                    output.line("mov " + output.pointer("[r10]") + ", " +
                                std::to_string(instruction.a));
                    output.line("mov " + output.pointer("[r10+8]") + ", " +
                                std::to_string(instruction.a));
                    output.line("mov " + output.pointer("[r10+16]") + ", rax");
                }
                break;
            case OpCode::array_size:
                load("rax", temporary(size - 1));
                output.line("call axiom_native_check_list");
                load("rax", output.pointer("[rax]"));
                store(temporary(size - 1));
                break;
            case OpCode::load_index:
                if (object_kind(state.stack[size - 2])) {
                    native_call(output, "axiom_native_string_at",
                                {{temporary(size - 2), state.stack[size - 2]},
                                 {temporary(size - 1), Kind::integer}});
                    store(temporary(size - 2));
                    break;
                }
                load("rax", temporary(size - 2));
                output.line("call axiom_native_check_list");
                if (instruction.b == bytecode::handle_access) {
                    output.line("cmp " + output.pointer("[rax]") + ", 0");
                    output.line("je axiom_null_reference");
                }
                load("r10", temporary(size - 1));
                output.line("cmp r10, " + output.pointer("[rax]"));
                output.line("jae axiom_native_trap");
                load("rax", output.pointer("[rax+16]"));
                load("rax", output.pointer("[rax+r10*8]"));
                store(temporary(size - 2));
                break;
            case OpCode::store_index:
                load("rax", temporary(size - 3));
                output.line("call axiom_native_check_list");
                if (instruction.b == bytecode::handle_repoint ||
                    instruction.b == bytecode::handle_release)
                    output.line("mov " + output.pointer("[rax]") + ", 1");
                if (instruction.b == bytecode::handle_access) {
                    output.line("cmp " + output.pointer("[rax]") + ", 0");
                    output.line("je axiom_null_reference");
                }
                if (instruction.b == bytecode::handle_release) {
                    output.line("mov " + output.pointer("[rax]") + ", 0");
                    load("r11", output.pointer("[rax+16]"));
                    output.line("mov " + output.pointer("[r11]") + ", 0");
                    output.line("xor eax, eax");
                    store(temporary(size - 3));
                    break;
                }
                load("r10", temporary(size - 2));
                output.line("cmp r10, " + output.pointer("[rax]"));
                output.line("jae axiom_native_trap");
                load("r11", output.pointer("[rax+16]"));
                load("rax", temporary(size - 1));
                if (state.stack[size - 3] == Kind::byte_list) {
                    output.line("cmp rax, 255");
                    output.line("ja axiom_native_trap");
                }
                output.line("mov " + output.pointer("[r11+r10*8]") + ", rax");
                store(temporary(size - 3));
                break;
            case OpCode::list_delete: {
                load("rax", temporary(size - 2));
                output.line("call axiom_native_check_list");
                load("r10", temporary(size - 1));
                load("rcx", output.pointer("[rax]"));
                output.line("cmp r10, rcx");
                output.line("jae axiom_native_trap");
                output.line("dec rcx");
                output.line("mov " + output.pointer("[rax]") + ", rcx");
                load("rdx", output.pointer("[rax+16]"));
                const auto loop = "axiom_delete_" + std::to_string(pc);
                output.label(loop);
                output.line("cmp r10, rcx");
                output.line("jae " + loop + "_done");
                output.line("mov r11, " + output.pointer("[rdx+r10*8+8]"));
                output.line("mov " + output.pointer("[rdx+r10*8]") + ", r11");
                output.line("inc r10");
                output.line("jmp " + loop);
                output.label(loop + "_done");
                if (output.managed_heap)
                    output.line("mov " + output.pointer("[rdx+rcx*8]") + ", 0");
                output.line("mov rax, rcx");
                store(temporary(size - 2));
                break;
            }
            case OpCode::list_new:
                load("rax", temporary(size - 2));
                load("r10", temporary(size - 1));
                if (object_kind(state.stack[size - 1]) || state.stack[size - 1] == Kind::string) {
                    output.line("test r10, r10");
                    output.line("jz axiom_native_trap");
                }
                if (state.stack[size - 2] == Kind::byte_list) {
                    output.line("cmp r10, 255");
                    output.line("ja axiom_native_trap");
                }
                output.line("call axiom_native_list_append");
                store(temporary(size - 2));
                break;
            case OpCode::throw_value:
                // There are no native catch handlers yet. An uncaught throw
                // terminates just like the existing native runtime guards.
                output.line("jmp axiom_native_trap");
                break;
            case OpCode::store_member: {
                const auto kind = state.stack.back();
                load("r10", temporary(size - 2));
                output.line("test r10, r10");
                output.line("jz axiom_native_trap");
                output.line("cmp " + output.pointer("[r10]") + ", " +
                            std::to_string(instruction.a));
                output.line("jbe axiom_native_trap");
                load("rax", temporary(size - 1));
                if (kind == Kind::string) {
                    output.line("call axiom_native_copy_str");
                    load("r10", temporary(size - 2));
                }
                const auto offset = 8ull + 16ull * instruction.a;
                store(output.pointer("[r10+" + std::to_string(offset) + "]"));
                output.line("mov " + output.pointer("[r10+" + std::to_string(offset + 8) + "]") +
                            ", " + std::to_string(member_tag(kind)));
                store(temporary(size - 2));
                break;
            }
            case OpCode::load_member: {
                const auto kind = members.at({state.stack.back(), instruction.a});
                load("r10", temporary(size - 1));
                output.line("test r10, r10");
                output.line("jz axiom_native_trap");
                output.line("cmp " + output.pointer("[r10]") + ", " +
                            std::to_string(instruction.a));
                output.line("jbe axiom_native_trap");
                if (instruction.a == 1 &&
                    std::any_of(objects.begin(), objects.end(), [&](const auto &entry) {
                        return entry.second == state.stack.back() &&
                               entry.first.starts_with("__axiom_nullable_");
                    })) {
                    output.line("cmp " + output.pointer("[r10+8]") + ", 0");
                    output.line("je axiom_null_reference");
                }
                const auto offset = 8ull + 16ull * instruction.a;
                output.line("cmp " + output.pointer("[r10+" + std::to_string(offset + 8) + "]") +
                            ", " + std::to_string(member_tag(kind)));
                output.line("jne axiom_native_trap");
                load("rax", output.pointer("[r10+" + std::to_string(offset) + "]"));
                store(temporary(size - 1));
                break;
            }
            case OpCode::load_static:
                if (state.statics[instruction.a] == Kind::unset) {
                    throw SourceError("static value has no known initialized native type");
                }
                load("rax", output.pointer("[" + std::string(output.masm ? "" : "rip+") +
                                           "axiom_static_" + std::to_string(instruction.a) + "]"));
                store(temporary(size));
                break;
            case OpCode::store_static:
                load("rax", temporary(size - 1));
                store(output.pointer("[" + std::string(output.masm ? "" : "rip+") +
                                     "axiom_static_" + std::to_string(instruction.a) + "]"));
                break;
            case OpCode::jump:
                output.line("jmp " + pc_label(instruction.a));
                break;
            case OpCode::BR:
            case OpCode::LIFJUMP:
                if (op == OpCode::BR && fused_condition) {
                    output.line("j" + *fused_condition + " " + pc_label(instruction.a));
                    output.line("jmp " + pc_label(instruction.b));
                    fused_condition.reset();
                    break;
                }
                if (const auto condition =
                        op == OpCode::BR ? known_operand(size - 1) : known_locals[instruction.a]) {
                    if (op == OpCode::BR)
                        forwarded.erase(size - 1);
                    materialize();
                    const auto target = op == OpCode::BR
                                            ? (*condition ? instruction.a : instruction.b)
                                            : (*condition ? instruction.b : instruction.c);
                    output.line("jmp " + pc_label(target));
                    break;
                }
                load("rax", op == OpCode::BR ? temporary(size - 1) : output.memory(instruction.a));
                // rax holds the consumed condition; preserve only surviving operands.
                if (op == OpCode::BR)
                    forwarded.erase(size - 1);
                if (!forwarded.empty()) {
                    output.line("mov r10, rax");
                    materialize();
                    output.line("mov rax, r10");
                }
                output.line("test rax, rax");
                output.line("jnz " + pc_label(op == OpCode::BR ? instruction.a : instruction.b));
                output.line("jmp " + pc_label(op == OpCode::BR ? instruction.b : instruction.c));
                break;
            case OpCode::call_indirect:
            case OpCode::call:
            case OpCode::LCALL: {
                const bool indirect = op == OpCode::call_indirect;
                bytecode::Function prototype{"",
                                             indirect ? "_F" + program.strings[instruction.a] : "",
                                             instruction.c, instruction.b};
                const auto target =
                    indirect ? signature(prototype, objects) : signatures[instruction.a];
                const auto arguments = argument_locations(target);
                for (std::size_t argument = 0; argument < arguments.size(); ++argument) {
                    const auto &location = arguments[argument];
                    const auto source = temporary(size - instruction.b + argument);
                    if (location.reg.empty()) {
                        load("rax", source);
                        store(output.pointer(
                            "[rsp+" + std::to_string(shadow_space() + location.stack_index * 8) +
                            "]"));
                    } else {
                        output.line(std::string(target.arguments[argument] == Kind::floating
                                                    ? "movq "
                                                    : "mov ") +
                                    location.reg + ", " + source);
                    }
                }
                load("r10", output.memory(depth_slot));
                output.line("inc r10");
                if (indirect) {
                    load("r11", temporary(size - instruction.b - 1));
                    output.line("call r11");
                } else
                    output.line("call " + fn_label(instruction.a));
                if (target.result == Kind::floating) {
                    output.line("movq rax, xmm0");
                }
                store(indirect             ? temporary(size - instruction.b - 1)
                      : op == OpCode::call ? temporary(size - instruction.b)
                                           : output.memory(instruction.c));
                break;
            }
            case OpCode::RET:
                if (instruction.a == 1) {
                    load("rax", temporary(size - 1));
                    if (type.result == Kind::floating) {
                        output.line("movq xmm0, rax");
                    }
                } else {
                    output.line("xor eax, eax");
                }
                for (std::size_t n = 0; n < allocation.registers; ++n)
                    output.line("mov " + std::string(saved[n]) + ", " +
                                output.memory(depth_slot + 1 + n));
                output.line("mov rsp, rbp");
                output.line("pop rbp");
                output.line("ret");
                break;
            case OpCode::SHL:
            case OpCode::SHR:
            case OpCode::LSHL:
            case OpCode::LSHR: {
                const bool local = op == OpCode::LSHL || op == OpCode::LSHR;
                const bool left = op == OpCode::SHL || op == OpCode::LSHL;
                const auto input = local ? output.memory(instruction.a) : temporary(size - 2);
                const auto count = local ? output.memory(instruction.b) : temporary(size - 1);
                const auto destination = local ? output.memory(instruction.c) : temporary(size - 2);
                using S = bytecode::ShiftKind;
                const auto mode = static_cast<S>(instruction.flags);
                if (mode == S::string) {
                    native_call(output, left ? "axiom_native_str_shl" : "axiom_native_str_shr",
                                {{input, Kind::string}, {count, Kind::integer}});
                } else {
                    load("rax", input);
                    load("rcx", count);
                    output.line("test rcx, rcx");
                    output.line("js axiom_native_trap");
                    if (mode == S::byte) {
                        output.line("cmp rax, 255");
                        output.line("ja axiom_native_trap");
                    }
                    const auto width = mode == S::byte || mode == S::boolean ? 8 : 64;
                    const auto large = "axiom_shift_large_" + std::to_string(pc);
                    const auto done = "axiom_shift_done_" + std::to_string(pc);
                    output.line("cmp rcx, " + std::to_string(width));
                    output.line("jae " + large);
                    output.line(std::string(left ? "shl" : "shr") + " rax, cl");
                    if (width == 8)
                        output.line("and rax, 255");
                    if (mode == S::boolean) {
                        output.line("test rax, rax");
                        output.line("setne al");
                        output.line("movzx eax, al");
                    }
                    output.line("jmp " + done);
                    output.label(large);
                    output.line("xor eax, eax");
                    output.label(done);
                }
                store(destination);
                break;
            }
            case OpCode::BITNOT:
            case OpCode::LBITNOT:
                load("rax",
                     op == OpCode::BITNOT ? temporary(size - 1) : output.memory(instruction.a));
                if ((instruction.flags & bytecode::bitnot_byte_flag) != 0) {
                    output.line("cmp rax, 255");
                    output.line("ja axiom_native_trap");
                    output.line("xor rax, 255");
                } else {
                    output.line("not rax");
                }
                store(op == OpCode::BITNOT ? temporary(size - 1) : output.memory(instruction.c));
                break;
            case OpCode::checked_unsigned: {
                const auto operation = static_cast<OpCode>(instruction.a);
                const auto right = state.stack.back();
                auto destination = size - 1;
                if (operation == OpCode::nop) {
                    load("rax", temporary(destination));
                } else {
                    --destination;
                    const auto left = state.stack[destination];
                    load("rax", temporary(destination));
                    load("r10", temporary(size - 1));
                    binary(output, operation, left, right, true);
                }
                if (instruction.b == 1 || instruction.b == 2) {
                    // Clear the sign bit only for negative zero.
                    output.line("mov r11, -9223372036854775808");
                    output.line("cmp rax, r11");
                    output.line("mov r11, 0");
                    output.line("cmove rax, r11");
                    check_unsigned_float(output);
                } else if (operation == OpCode::nop &&
                           (instruction.b == 3 || program.minor < 13)) {
                    output.line("test rax, rax");
                    output.line("js axiom_native_trap");
                }
                store(temporary(destination));
                break;
            }
            case OpCode::negate:
            case OpCode::LNEG: {
                const auto kind =
                    op == OpCode::negate ? state.stack.back() : state.locals[instruction.a];
                load("rax",
                     op == OpCode::negate ? temporary(size - 1) : output.memory(instruction.a));
                if (kind == Kind::floating) {
                    output.line("mov r11, -9223372036854775808");
                    output.line("xor rax, r11");
                } else if (kind == Kind::integer) {
                    output.line("neg rax");
                    check_integer(output);
                } else {
                    throw SourceError("negation requires initialized numeric operand");
                }
                store(op == OpCode::negate ? temporary(size - 1) : output.memory(instruction.c));
                break;
            }
            default:
                if ((local_binary(op) && state.locals[instruction.a] == Kind::string &&
                     state.locals[instruction.b] == Kind::string) ||
                    (!local_binary(op) && size >= 2 && state.stack[size - 2] == Kind::string &&
                     state.stack[size - 1] == Kind::string)) {
                    const auto operation = base_operation(op);
                    if (operation != OpCode::ADD && operation != OpCode::equal &&
                        operation != OpCode::not_equal && operation != OpCode::less &&
                        operation != OpCode::less_equal && operation != OpCode::greater &&
                        operation != OpCode::greater_equal) {
                        throw SourceError("unsupported native str operation");
                    }
                    native_call(
                        output,
                        operation == OpCode::ADD ? "axiom_native_str_concat"
                                                 : "axiom_native_str_compare",
                        {{local_binary(op) ? output.memory(instruction.a) : temporary(size - 2),
                          Kind::string},
                         {local_binary(op) ? output.memory(instruction.b) : temporary(size - 1),
                          Kind::string}});
                    if (operation != OpCode::ADD) {
                        output.line("test rax, rax");
                        const std::string condition = operation == OpCode::equal        ? "e"
                                                      : operation == OpCode::not_equal  ? "ne"
                                                      : operation == OpCode::less       ? "l"
                                                      : operation == OpCode::less_equal ? "le"
                                                      : operation == OpCode::greater    ? "g"
                                                                                        : "ge";
                        output.line("set" + condition + " al");
                        output.line("movzx eax, al");
                    }
                    store(local_binary(op) ? output.memory(instruction.c) : temporary(size - 2));
                    break;
                }
                if (register_arithmetic && output.local_registers[instruction.c] >= 0 &&
                    output.memory(instruction.c) == output.memory(instruction.a)) {
                    const auto destination = output.memory(instruction.c);
                    output.line(std::string(op == OpCode::LADD   ? "add "
                                            : op == OpCode::LSUB ? "sub "
                                                                 : "imul ") +
                                destination + ", " + output.memory(instruction.b));
                    check_integer(output, destination);
                } else if (scalar_comparison &&
                           pc + 1 < function.code_offset + function.code_count &&
                           program.code[pc + 1].opcode == OpCode::BR &&
                           !block_entries.contains(pc + 1)) {
                    const auto left = operand(temporary(size - 2));
                    const auto right = operand(temporary(size - 1));
                    forwarded.erase(size - 2);
                    forwarded.erase(size - 1);
                    materialize();
                    const bool left_register = left == "rbx" || left == "r12" || left == "r13" ||
                                               left == "r14" || left == "r15";
                    if (!left_register)
                        output.line("mov rax, " + left);
                    output.line("mov r10, " + right);
                    output.line("cmp " + (left_register ? left : std::string("rax")) + ", r10");
                    fused_condition = op == OpCode::equal        ? "e"
                                      : op == OpCode::not_equal  ? "ne"
                                      : op == OpCode::less       ? "l"
                                      : op == OpCode::less_equal ? "le"
                                      : op == OpCode::greater    ? "g"
                                                                 : "ge";
                } else if (local_binary(op)) {
                    load("rax", output.memory(instruction.a));
                    load("r10", output.memory(instruction.b));
                    binary(output, op, state.locals[instruction.a], state.locals[instruction.b]);
                    store(output.memory(instruction.c));
                } else {
                    load("rax", temporary(size - 2));
                    load("r10", temporary(size - 1));
                    binary(output, op, state.stack[size - 2], state.stack[size - 1]);
                    store(temporary(size - 2));
                }
            }
        } catch (const SourceError &error) {
            fail(function, pc, error.message());
        }
    }
    output.end(fn_label(index));
    output.local_registers.clear();
}

void emit_object_helpers(Emitter &output) {
    const auto relative = std::string(output.masm ? "" : "rip+");
    output.begin("axiom_native_allocate");
    if (output.managed_heap) {
        output.line("mov r11, rsp");
        output.line("sub rsp, " + std::to_string(shadow_space() + 40));
        native_call(output, "axiom_native_gc_allocate",
                    {{"rax", Kind::integer}, {"r11", Kind::integer}});
        output.line("add rsp, " + std::to_string(shadow_space() + 40));
        output.line("test rax, rax");
        output.line("jz axiom_native_trap");
        output.line("ret");
        output.end("axiom_native_allocate");
    } else {
        output.line("mov rcx, rax");
        output.line("lock xadd " + output.pointer("[" + relative + "axiom_arena_used]") + ", rax");
        output.line("mov rdx, 1048576");
        output.line("sub rdx, rcx");
        output.line("jc axiom_native_trap");
        output.line("cmp rax, rdx");
        output.line("ja axiom_native_trap");
        output.line("lea r11, [" + relative + "axiom_object_arena]");
        output.line("add rax, r11");
        output.line("ret");
        output.end("axiom_native_allocate");
    }

    output.begin("axiom_native_copy_str");
    output.line("test rax, rax");
    output.line("jz axiom_native_trap");
    output.line("mov rcx, " + output.pointer("[rax]"));
    output.line("cmp rcx, 1073741824");
    output.line("ja axiom_native_trap");
    // Preserve Windows nonvolatile registers and align the helper call on both ABIs.
    output.line("push rsi");
    output.line("push rdi");
    output.line("sub rsp, 40");
    output.line("mov rsi, rax");
    output.line("lea rax, [rcx+15]");
    output.line("and rax, -8");
    output.line("call axiom_native_allocate");
    output.line("mov rdi, rax");
    output.line("mov rcx, " + output.pointer("[rsi]"));
    output.line("add rcx, 8");
    output.line("cld");
    output.line("rep movsb");
    output.line("add rsp, 40");
    output.line("pop rdi");
    output.line("pop rsi");
    output.line("ret");
    output.end("axiom_native_copy_str");
}

void emit_list_helpers(Emitter &output) {
    output.begin("axiom_native_check_list");
    output.line("test rax, rax");
    output.line("jz axiom_native_trap");
    output.line("cmp " + output.pointer("[rax+8]") + ", 65536");
    output.line("ja axiom_native_trap");
    output.line("mov r11, " + output.pointer("[rax]"));
    output.line("cmp r11, " + output.pointer("[rax+8]"));
    output.line("ja axiom_native_trap");
    output.line("cmp " + output.pointer("[rax+8]") + ", 0");
    output.line("je axiom_list_checked");
    output.line("cmp " + output.pointer("[rax+16]") + ", 0");
    output.line("je axiom_native_trap");
    output.label("axiom_list_checked");
    output.line("ret");
    output.end("axiom_native_check_list");

    // rax = typed list, r10 = element bits. Preserve nonvolatile registers on both ABIs.
    output.begin("axiom_native_list_append");
    output.line("call axiom_native_check_list");
    output.line("push rbx");
    output.line("push rsi");
    output.line("push rdi");
    output.line("sub rsp, 32");
    output.line("mov rbx, rax");
    output.line("mov rsi, r10");
    output.line("mov rcx, " + output.pointer("[rbx]"));
    output.line("cmp rcx, " + output.pointer("[rbx+8]"));
    output.line("jb axiom_list_room");
    output.line("mov rdi, " + output.pointer("[rbx+8]"));
    output.line("test rdi, rdi");
    output.line("jnz axiom_list_grow");
    output.line("mov edi, 2");
    output.label("axiom_list_grow");
    output.line("add rdi, rdi");
    output.line("cmp rdi, 65536");
    output.line("ja axiom_native_trap");
    output.line("lea rax, [rdi*8]");
    output.line("call axiom_native_allocate");
    output.line("mov " + output.pointer("[rbx+8]") + ", rdi");
    output.line("mov rdx, " + output.pointer("[rbx+16]"));
    output.line("mov " + output.pointer("[rbx+16]") + ", rax");
    output.line("xor ecx, ecx");
    output.label("axiom_list_copy");
    output.line("cmp rcx, " + output.pointer("[rbx]"));
    output.line("jae axiom_list_room");
    output.line("mov r11, " + output.pointer("[rdx+rcx*8]"));
    output.line("mov " + output.pointer("[rax+rcx*8]") + ", r11");
    output.line("inc rcx");
    output.line("jmp axiom_list_copy");
    output.label("axiom_list_room");
    output.line("mov rax, " + output.pointer("[rbx]"));
    output.line("mov rdx, " + output.pointer("[rbx+16]"));
    output.line("mov " + output.pointer("[rdx+rax*8]") + ", rsi");
    output.line("inc rax");
    output.line("mov " + output.pointer("[rbx]") + ", rax");
    output.line("add rsp, 32");
    output.line("pop rdi");
    output.line("pop rsi");
    output.line("pop rbx");
    output.line("ret");
    output.end("axiom_native_list_append");
}

void emit_dynamic(Emitter &output, const bytecode::Function &function, std::size_t index,
                  const Signature &signature, const std::vector<std::size_t> &constants) {
    const auto locations = argument_locations(signature);
    output.comment("runtime dynamic import " + function.symbol);
    output.begin(fn_label(index));
    output.line("push rbp");
    output.line("mov rbp, rsp");
    const auto frame = (shadow_space() + (locations.size() + 4) * 24 + 15) & ~std::size_t{15};
    output.line("sub rsp, " + std::to_string(frame));
    for (std::size_t argument = 0; argument < locations.size(); ++argument) {
        if (locations[argument].reg.empty())
            fail(function, 0, "dynamic imports support at most four scalar parameters");
        output.line(
            std::string(signature.arguments[argument] == Kind::floating ? "movq " : "mov ") +
            output.memory(argument) + ", " + locations[argument].reg);
    }
    std::vector<std::pair<std::string, Kind>> arguments;
    for (std::size_t item = 0; item < constants.size(); ++item) {
        output.line("lea rax, [" + std::string(output.masm ? "" : "rip+") + "axiom_str_" +
                    std::to_string(constants[item]) + "]");
        output.line("mov " + output.memory(locations.size() + item) + ", rax");
        arguments.push_back({output.memory(locations.size() + item), Kind::string});
    }
    for (std::size_t argument = 0; argument < locations.size(); ++argument)
        arguments.push_back({output.memory(argument), signature.arguments[argument]});
    native_call(output, "axiom_native_dynamic_call", arguments);
    if (signature.result == Kind::floating)
        output.line("movq xmm0, rax");
    output.line("mov rsp, rbp");
    output.line("pop rbp");
    output.line("ret");
    output.end(fn_label(index));
}

void emit_builtin(Emitter &output, const bytecode::Function &function, std::size_t index,
                  const Signature &signature) {
    const auto locations = argument_locations(signature);
    if (!inline_builtin(function)) {
        output.comment("entity standard library " + function.symbol);
        output.begin(fn_label(index));
        output.line("push rbp");
        output.line("mov rbp, rsp");
        const auto frame = (shadow_space() + locations.size() * 24 + 15) & ~std::size_t{15};
        output.line("sub rsp, " + std::to_string(std::max<std::size_t>(frame, 16)));
        output.line("cmp r10, 32");
        output.line("jae axiom_native_trap");
        std::vector<std::pair<std::string, Kind>> arguments;
        for (std::size_t argument = 0; argument < locations.size(); ++argument) {
            const auto &location = locations[argument];
            if (location.reg.empty()) {
                output.line("mov rax, " + output.pointer("[rbp+" +
                                                         std::to_string(16 + shadow_space() +
                                                                        location.stack_index * 8) +
                                                         "]"));
                output.line("mov " + output.memory(argument) + ", rax");
            } else {
                output.line(std::string(signature.arguments[argument] == Kind::floating ? "movq "
                                                                                        : "mov ") +
                            output.memory(argument) + ", " + location.reg);
            }
            arguments.push_back({output.memory(argument), signature.arguments[argument]});
        }
        native_call(output, "axiom_native_builtin_" + std::to_string(runtime_builtin_id(function)),
                    arguments);
        if (signature.result == Kind::floating) {
            output.line("movq xmm0, rax");
        }
        output.line("mov rsp, rbp");
        output.line("pop rbp");
        output.line("ret");
        output.end(fn_label(index));
        return;
    }
    output.comment("native builtin " + function.symbol);
    output.begin(fn_label(index));
    output.line("push rbp");
    output.line("mov rbp, rsp");
    output.line("sub rsp, 48");
    output.line("cmp r10, 32");
    output.line("jae axiom_native_trap");
    output.line("mov rax, " + locations[0].reg);
    if (locations.size() > 1) {
        output.line("mov r10, " + locations[1].reg);
    }
    output.line("test rax, rax");
    output.line("jz axiom_native_trap");
    if (function.name == "init") {
        output.line("cmp " + output.pointer("[rax]") + ", 1");
        output.line("jb axiom_native_trap");
        output.line("mov " + output.memory(0) + ", rax");
        output.line("mov rax, r10");
        output.line("call axiom_native_copy_str");
        output.line("mov r10, " + output.memory(0));
        output.line("mov " + output.pointer("[r10+8]") + ", rax");
        output.line("mov " + output.pointer("[r10+16]") + ", 5");
        output.line("xor eax, eax");
    } else {
        output.line("cmp " + output.pointer("[rax]") + ", 1");
        output.line("jb axiom_native_trap");
        output.line("cmp " + output.pointer("[rax+16]") + ", 5");
        output.line("jne axiom_native_trap");
        output.line("mov rax, " + output.pointer("[rax+8]"));
        output.line("test rax, rax");
        output.line("jz axiom_native_trap");
        if (function.name == "size") {
            output.line("mov rax, " + output.pointer("[rax]"));
            output.line("test eax, eax");
            check_integer(output);
        } else {
            output.line("test r10, r10");
            output.line("jz axiom_native_trap");
            output.line("cmp " + output.pointer("[r10]") + ", 1");
            output.line("jb axiom_native_trap");
            output.line("cmp " + output.pointer("[r10+16]") + ", 5");
            output.line("jne axiom_native_trap");
            output.line("mov r10, " + output.pointer("[r10+8]"));
            output.line("test r10, r10");
            output.line("jz axiom_native_trap");
            output.line("mov rcx, " + output.pointer("[rax]"));
            output.line("cmp rcx, " + output.pointer("[r10]"));
            const auto prefix = "axiom_string_compare_" + std::to_string(index);
            output.line("jne " + prefix + "_different");
            output.line("xor edx, edx");
            output.label(prefix + "_loop");
            output.line("cmp rdx, rcx");
            output.line("jae " + prefix + "_equal");
            output.line("mov r11b, BYTE PTR [rax+rdx+8]");
            output.line("cmp r11b, BYTE PTR [r10+rdx+8]");
            output.line("jne " + prefix + "_different");
            output.line("inc rdx");
            output.line("jmp " + prefix + "_loop");
            output.label(prefix + "_equal");
            output.line(std::string("mov eax, ") + (function.name == "==" ? "1" : "0"));
            output.line("jmp " + prefix + "_done");
            output.label(prefix + "_different");
            output.line(std::string("mov eax, ") + (function.name == "==" ? "0" : "1"));
            output.label(prefix + "_done");
        }
    }
    output.line("mov rsp, rbp");
    output.line("pop rbp");
    output.line("ret");
    output.end(fn_label(index));
}

} // namespace

AotArtifacts lower_native_aot(const bytecode::Program &input, bool library_mode,
                              const std::vector<std::string> &exported_symbols,
                              bool unchecked_integer, bool cpp_entry,
                              std::optional<AssemblySyntax> syntax) {
#if !defined(__x86_64__) && !defined(_M_X64)
    throw SourceError("native AOT currently requires an x86-64 compiler target");
#endif
    auto program = input;
    restore_native_function_symbols(program);
    const bool managed_heap = (program.flags & bytecode::managed_heap_flag) != 0;
    if (managed_heap && (library_mode || !program.dependencies.empty()))
        throw SourceError("native gc requires a standalone executable without external libraries");
    std::map<std::size_t, std::vector<std::size_t>> dynamic_functions;
    for (std::size_t index = 0; index < program.functions.size(); ++index) {
        const auto &function = program.functions[index];
        const auto dependency = function.flags & 0x1fffffffu;
        if (dependency >= program.dependencies.size())
            continue;
        const auto &dependency_name = program.dependencies[dependency];
        const bool dynamic = (function.flags & 0x40000000u) != 0 &&
                             detail::is_dynamic_import(dependency_name);
        // SDK C extensions are already linked through AxiomStd. Reuse the
        // scalar native ABI bridge for the additional exported signatures.
        const bool standard = (function.flags & 0xe0000000u) == 0x20000000u &&
                              !supported_builtin(function) &&
                              function.symbol.starts_with("_NI_CAxiomStd_____F") &&
                              (dependency_name == "AxiomStd.dll" ||
                               dependency_name == "libAxiomStd.so" ||
                               dependency_name == "libAxiomStd.dylib");
        if (dynamic || standard) {
            const auto spec = dynamic ? detail::parse_dynamic_import(dependency_name)
                                      : detail::DynamicImportSpec{"__axiom_stdlib", dependency_name};
            const auto marker = function.symbol.rfind("_F" + function.name);
            if (marker == std::string::npos)
                fail(function, 0, "invalid dynamic function signature");
            for (const auto &text : {spec.path, spec.alias, function.symbol.substr(marker),
                                     function.symbol.substr(marker + 2 + function.name.size())}) {
                dynamic_functions[index].push_back(program.constants.size());
                program.constants.emplace_back(text);
            }
        }
    }
    (void)bytecode::encode(program);
    if (std::any_of(program.code.begin(), program.code.end(), [](const auto &i) {
            return i.opcode == OpCode::push_local || i.opcode == OpCode::pop_local;
        })) {
        try {
            bytecode::verify(program);
        } catch (const bytecode::FormatError &error) {
            throw SourceError(error.what());
        }
    }
    if (program.functions.empty()) {
        throw SourceError("native AOT requires a function");
    }
    // Only reachable functions are lowered; unused VM-only standard-library functions do not block AOT.
    std::vector<bool> reachable(program.functions.size());
    std::deque<std::size_t> pending;
    auto retain = [&](std::size_t index) {
        if (!reachable[index]) {
            reachable[index] = true;
            pending.push_back(index);
        }
    };
    std::vector<std::size_t> exports;
    for (const auto &symbol : exported_symbols) {
        const auto found = std::find_if(program.functions.begin(), program.functions.end(),
                                        [&](const auto &function) {
                                            return function.symbol == symbol;
                                        });
        if (found == program.functions.end()) {
            // Class/enum metadata is not a callable export.
            continue;
        }
        if (std::any_of(symbol.begin(), symbol.end(), [](unsigned char ch) {
                return ch <= 32 || ch == '"' || ch == '=' || ch == ';' || ch == '\\';
            })) {
            throw SourceError("unsupported native export symbol: " + symbol);
        }
        const auto index = static_cast<std::size_t>(found - program.functions.begin());
        exports.push_back(index);
        retain(index);
    }
    if (!library_mode || exports.empty()) {
        retain(program.entry_function);
    }
    while (!pending.empty()) {
        const auto index = pending.front();
        pending.pop_front();
        const auto &function = program.functions[index];
        if (supported_builtin(function) || dynamic_functions.contains(index)) {
            continue;
        }
        if ((function.flags & 0xe0000000u) != 0 || function.code_count == 0) {
            fail(function, function.code_offset,
                 "native/external library function is not yet supported by native AOT");
        }
        if (function.parameter_count > function.local_count || function.local_count > 512) {
            fail(function, function.code_offset, "invalid or excessive native local slot count");
        }
        for (std::uint32_t pc = function.code_offset;
             pc < function.code_offset + function.code_count; ++pc) {
            const auto &instruction = program.code[pc];
            const auto op = instruction.opcode;
            auto check_local = [&](std::uint32_t slot) {
                if (slot >= function.local_count) {
                    fail(function, pc, "local slot is outside function frame");
                }
            };
            if (op == OpCode::LLCL || op == OpCode::SLCL || op == OpCode::free_local ||
                op == OpCode::LIFJUMP || op == OpCode::LNEG || op == OpCode::LBITNOT ||
                local_binary(op)) {
                check_local(instruction.a);
            }
            if (local_binary(op)) {
                check_local(instruction.b);
            }
            if (local_binary(op) || op == OpCode::LNEG || op == OpCode::LBITNOT ||
                op == OpCode::LCALL) {
                check_local(instruction.c);
            }
            if ((op == OpCode::load_static || op == OpCode::store_static) &&
                instruction.a >= 65536) {
                fail(function, pc, "native static slot limit exceeded");
            }
            if ((op == OpCode::load_member || op == OpCode::store_member) &&
                instruction.a >= 65536) {
                fail(function, pc, "native member slot limit exceeded");
            }
            if (instruction.opcode == OpCode::call || instruction.opcode == OpCode::LCALL ||
                instruction.opcode == OpCode::function_ref) {
                retain(instruction.a);
            }
        }
    }
    ObjectKinds objects;
    auto add_object = [&](const std::string &name) {
        if (!objects.contains(name)) {
            objects.emplace(
                name, static_cast<Kind>(static_cast<unsigned>(Kind::object) + objects.size()));
        }
    };
    add_object("string");
    for (const auto &name : program.strings)
        if (name.starts_with("__axiom_nullable_"))
            add_object(name);
    for (const auto &function : program.functions) {
        if (const auto begin = function.symbol.find("_C"); begin != std::string::npos) {
            if (const auto end = function.symbol.find(symbol_separator, begin);
                end != std::string::npos) {
                add_object(function.symbol.substr(begin + 2, end - begin - 2));
            }
        }
    }
    for (const auto &instruction : program.code) {
        if (instruction.opcode == OpCode::new_object) {
            add_object(program.strings[instruction.a]);
        }
    }
    std::vector<Signature> signatures(program.functions.size());
    std::size_t static_count{};
    bool object_runtime{};
    for (std::size_t index = 0; index < program.functions.size(); ++index) {
        if (reachable[index]) {
            signatures[index] = signature(program.functions[index], objects);
            const auto &function = program.functions[index];
            object_runtime = object_runtime || supported_builtin(function) ||
                             dynamic_functions.contains(index) ||
                             list_kind(signatures[index].result) ||
                             std::any_of(signatures[index].arguments.begin(),
                                         signatures[index].arguments.end(), list_kind);
            for (std::uint32_t pc = function.code_offset;
                 pc < function.code_offset + function.code_count; ++pc) {
                const auto &instruction = program.code[pc];
                if (instruction.opcode == OpCode::new_object ||
                    instruction.opcode == OpCode::store_member ||
                    instruction.opcode == OpCode::make_array ||
                    instruction.opcode == OpCode::array_size ||
                    instruction.opcode == OpCode::load_index ||
                    instruction.opcode == OpCode::store_index ||
                    instruction.opcode == OpCode::list_new ||
                    instruction.opcode == OpCode::list_delete) {
                    object_runtime = true;
                }
                if (instruction.opcode == OpCode::load_static ||
                    instruction.opcode == OpCode::store_static) {
                    static_count =
                        std::max(static_count, static_cast<std::size_t>(instruction.a) + 1);
                }
            }
        }
    }
    MemberKinds members;
    for (std::size_t iteration = 0; iteration <= program.code.size(); ++iteration) {
        auto inferred = members;
        for (std::size_t index = 0; index < program.functions.size(); ++index) {
            if (reachable[index] && !supported_builtin(program.functions[index]) &&
                !dynamic_functions.contains(index)) {
                (void)analyze(program, program.functions[index], signatures, static_count, objects,
                              members, &inferred);
            }
        }
        if (inferred == members) {
            break;
        }
        members = std::move(inferred);
    }
    std::set<std::string> runtime_imports;
    const bool nullable_runtime =
        std::any_of(objects.begin(), objects.end(),
                    [](const auto &entry) {
                        return entry.first.starts_with("__axiom_nullable_");
                    }) ||
        std::any_of(program.code.begin(), program.code.end(), [](const auto &instruction) {
            return (instruction.opcode == OpCode::load_index ||
                    instruction.opcode == OpCode::store_index) &&
                   instruction.b == bytecode::handle_access;
        });
    if (nullable_runtime)
        runtime_imports.insert("axiom_native_null_reference");
    for (std::size_t index = 0; index < program.functions.size(); ++index) {
        if (!reachable[index]) {
            continue;
        }
        const auto &function = program.functions[index];
        if (dynamic_functions.contains(index)) {
            runtime_imports.insert("axiom_native_dynamic_call");
            continue;
        }
        if (supported_builtin(function)) {
            if (!inline_builtin(function)) {
                runtime_imports.insert("axiom_native_builtin_" +
                                       std::to_string(runtime_builtin_id(function)));
            }
            continue;
        }
        const auto analysis =
            analyze(program, function, signatures, static_count, objects, members);
        for (std::uint32_t pc = function.code_offset;
             pc < function.code_offset + function.code_count; ++pc) {
            if (!analysis.states[pc - function.code_offset]) {
                continue;
            }
            const auto &state = *analysis.states[pc - function.code_offset];
            const auto op = program.code[pc].opcode;
            if (op == OpCode::load_index && state.stack.size() >= 2 &&
                state.stack[state.stack.size() - 2] == objects.at("string")) {
                runtime_imports.insert("axiom_native_string_at");
            }
            const auto &instruction = program.code[pc];
            if ((op == OpCode::SHL || op == OpCode::SHR || op == OpCode::LSHL ||
                 op == OpCode::LSHR) &&
                instruction.flags == static_cast<std::uint8_t>(bytecode::ShiftKind::string))
                runtime_imports.insert(op == OpCode::SHL || op == OpCode::LSHL
                                           ? "axiom_native_str_shl"
                                           : "axiom_native_str_shr");
            const auto operation = base_operation(op);
            if (((local_binary(op) && state.locals[instruction.a] == Kind::string &&
                  state.locals[instruction.b] == Kind::string) ||
                 (!local_binary(op) && state.stack.size() >= 2 &&
                  state.stack[state.stack.size() - 2] == Kind::string &&
                  state.stack.back() == Kind::string)) &&
                (operation == OpCode::ADD || operation == OpCode::equal ||
                 operation == OpCode::not_equal || operation == OpCode::less ||
                 operation == OpCode::less_equal || operation == OpCode::greater ||
                 operation == OpCode::greater_equal)) {
                runtime_imports.insert(operation == OpCode::ADD ? "axiom_native_str_concat"
                                                                : "axiom_native_str_compare");
            }
        }
    }
    if (managed_heap && !runtime_imports.empty())
        throw SourceError("native gc does not support calls into the native standard library");
    if (managed_heap) {
        runtime_imports.insert("axiom_native_gc_begin");
        runtime_imports.insert("axiom_native_gc_allocate");
        runtime_imports.insert("axiom_native_gc_end");
    }
    Emitter output;
    output.managed_heap = managed_heap;
    output.masm = syntax.value_or(configured_assembly_syntax()) == AssemblySyntax::masm;
    output.unchecked_integer = unchecked_integer;
    output.comment(std::string("axiom-aot-syntax: ") + (output.masm ? "masm" : "gas"));
    if (unchecked_integer)
        output.comment("-O: unchecked integer arithmetic; overflow/range guards omitted");
    output.comment("native x86-64 lowering; no AXBIN payload or VM interpreter");
    if (!runtime_imports.empty()) {
        output.comment("axiom-native-runtime: required");
        for (const auto &symbol : runtime_imports) {
            if (output.masm) {
                output.text << "EXTERN " << symbol << ":PROC\n";
            } else {
                output.text << ".extern " << runtime_symbol(symbol) << '\n';
            }
        }
    }
    if (output.masm) {
        output.text << "OPTION CASEMAP:NONE\n";
        if (!library_mode && !cpp_entry) {
            output.text << "EXTERN ExitProcess:PROC\n";
        }
    } else {
        output.text << ".intel_syntax noprefix\n";
    }
    if (output.masm) {
        output.text << ".const\n";
    } else {
#if defined(__APPLE__)
        output.text << ".section __TEXT,__const\n";
#elif defined(_WIN32)
        output.text << ".section .rdata,\"dr\"\n";
#else
        output.text << ".section .rodata\n";
#endif
    }
    for (std::size_t index = 0; index < program.constants.size(); ++index) {
        if (const auto *value = std::get_if<std::string>(&program.constants[index])) {
            output.text << (output.masm ? "ALIGN 8\n" : ".balign 8\n");
            output.label("axiom_str_" + std::to_string(index));
            output.line(std::string(output.masm ? "DQ " : ".quad ") +
                        std::to_string(value->size()));
            for (const unsigned char byte : *value) {
                output.line(std::string(output.masm ? "DB " : ".byte ") + std::to_string(byte));
            }
        }
    }
    output.text << (output.masm ? "ALIGN 8\n" : ".balign 8\n");
    output.label("axiom_empty_str");
    output.line(output.masm ? "DQ 0" : ".quad 0");
    if (object_runtime && !managed_heap) {
        if (output.masm) {
            output.text << ".data?\nALIGN 8\naxiom_arena_used DQ ?\n"
                           "axiom_object_arena BYTE 1048576 DUP(?)\n";
        } else {
#if defined(__APPLE__)
            output.text << ".zerofill __DATA,__bss,axiom_arena_used,8,3\n"
                           ".zerofill __DATA,__bss,axiom_object_arena,1048576,3\n";
#else
            output.text << ".bss\n.balign 8\naxiom_arena_used:\n.zero 8\n"
                           "axiom_object_arena:\n.zero 1048576\n";
#endif
        }
    }
    output.text << ".data\n";
    if (managed_heap) {
        output.text << (output.masm ? "ALIGN 8\n" : ".balign 8\n");
        output.label("axiom_gc_statics");
        if (!static_count)
            output.line(output.masm ? "DQ 0" : ".quad 0");
    }
    for (std::size_t index = 0; index < static_count; ++index) {
        if (output.masm) {
            output.text << "axiom_static_" << index << " DQ 0\n";
        } else {
            output.label("axiom_static_" + std::to_string(index));
            output.line(".quad 0");
        }
    }
    output.text << (output.masm ? ".code\n" : ".text\n");
    for (std::size_t index = 0; index < program.functions.size(); ++index) {
        if (reachable[index]) {
            if (dynamic_functions.contains(index)) {
                emit_dynamic(output, program.functions[index], index, signatures[index],
                             dynamic_functions.at(index));
                continue;
            }
            if (supported_builtin(program.functions[index])) {
                emit_builtin(output, program.functions[index], index, signatures[index]);
                continue;
            }
            const auto analysis = analyze(program, program.functions[index], signatures,
                                          static_count, objects, members);
            emit_function(output, program, index, signatures, analysis, members, objects);
        }
    }
    if (object_runtime) {
        emit_object_helpers(output);
        emit_list_helpers(output);
    }
    std::vector<std::string> native_exports;
    for (std::size_t number = 0; number < exports.size(); ++number) {
        const auto index = exports[number];
        const auto &symbol = program.functions[index].symbol;
        native_exports.push_back(symbol);
        output.comment("export[" + std::to_string(number) + "] " + symbol);
        const auto alias = "axiom_export_" + std::to_string(number);
        output.comment("axiom-export: " + symbol + "=" + alias);
        output.begin(alias, true);
        output.line("xor r10d, r10d");
        output.line("jmp " + fn_label(index));
        output.end(alias);
        const auto scalar = [](Kind kind) {
            return kind == Kind::integer || kind == Kind::floating || kind == Kind::boolean ||
                   kind == Kind::empty;
        };
        if (program.functions[index].flags == 0 && symbol.starts_with("_Faxiom_vm_") &&
            symbol.size() <= 200 &&
            std::all_of(symbol.begin(), symbol.end(),
                        [](unsigned char ch) {
                            return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                                   (ch >= '0' && ch <= '9') || ch == '_';
                        }) &&
            scalar(signatures[index].result) &&
            std::all_of(signatures[index].arguments.begin(), signatures[index].arguments.end(),
                        scalar)) {
            const auto named = "axiom_cabi" + symbol;
            output.begin(named, true);
            output.line("jmp " + alias);
            output.end(named);
        }
        if (!output.masm) {
#if defined(__APPLE__)
            output.text << ".globl \"_" << symbol << "\"\n\"_" << symbol << "\":\n";
#else
            output.text << ".globl \"" << symbol << "\"\n\"" << symbol << "\":\n";
#endif
            output.line("jmp " + alias);
        }
    }
    const std::string entry = library_mode ? "axiom_aot_library_entry" : "axiom_aot_entry";
    output.begin(entry, true);
    if (library_mode) {
        // Capability/version marker only. Public functions are ordinary native exports.
        output.line("mov eax, 1");
        output.line("ret");
    } else {
        const auto &type = signatures[program.entry_function];
        if (!type.arguments.empty() ||
            (type.result != Kind::integer && type.result != Kind::empty)) {
            fail(program.functions[program.entry_function],
                 program.functions[program.entry_function].code_offset,
                 "executable main must take no parameters and return int or void");
        }
        if (managed_heap) {
#if defined(_WIN32)
            output.line("sub rsp, 88");
#else
            if (!cpp_entry)
                output.line("and rsp, -16");
            output.line(cpp_entry ? "sub rsp, 56" : "sub rsp, 48");
#endif
            output.line("mov r11, rsp");
            output.line("lea r10, [" + std::string(output.masm ? "" : "rip+") +
                        "axiom_gc_statics]");
            native_call(output, "axiom_native_gc_begin",
                        {{"r11", Kind::integer},
                         {"r10", Kind::integer},
                         {std::to_string(static_count), Kind::integer}});
            output.line("test rax, rax");
            output.line("jz axiom_native_trap");
            output.line("xor r10d, r10d");
            output.line("call " + fn_label(program.entry_function));
            const auto result_slot = output.pointer("[rsp+" + std::to_string(shadow_space()) + "]");
            output.line("mov " + result_slot + ", rax");
            native_call(output, "axiom_native_gc_end", {});
            output.line("mov rax, " + result_slot);
#if defined(_WIN32)
            if (cpp_entry)
                output.line("add rsp, 88");
            else {
                output.line("mov ecx, eax");
                output.line("call ExitProcess");
            }
#else
            if (cpp_entry)
                output.line("add rsp, 56");
            else {
                output.line("mov rdi, rax");
#if defined(__APPLE__)
                output.line("mov eax, 33554433");
#else
                output.line("mov eax, 60");
#endif
                output.line("syscall");
            }
#endif
        } else {
#if defined(_WIN32)
            output.line("sub rsp, 40");
            output.line("xor r10d, r10d");
            output.line("call " + fn_label(program.entry_function));
            if (cpp_entry) {
                output.line("add rsp, 40");
            } else {
                output.line("mov ecx, eax");
                output.line("call ExitProcess");
            }
#elif defined(__APPLE__)
            output.line(cpp_entry ? "sub rsp, 8" : "and rsp, -16");
            output.line("xor r10d, r10d");
            output.line("call " + fn_label(program.entry_function));
            if (cpp_entry) {
                output.line("add rsp, 8");
            } else {
                output.line("mov rdi, rax");
                output.line("mov eax, 33554433");
                output.line("syscall");
            }
#else
            output.line(cpp_entry ? "sub rsp, 8" : "and rsp, -16");
            output.line("xor r10d, r10d");
            output.line("call " + fn_label(program.entry_function));
            if (cpp_entry) {
                output.line("add rsp, 8");
            } else {
                output.line("mov rdi, rax");
                output.line("mov eax, 60");
                output.line("syscall");
            }
#endif
        }
        if (cpp_entry) {
            if (type.result == Kind::empty)
                output.line("xor eax, eax");
            output.line("ret");
        } else {
            output.line("ud2");
        }
    }
    output.end(entry);
    output.label("axiom_native_trap");
    output.line("ud2");
    if (nullable_runtime) {
        output.label("axiom_null_reference");
        output.line("and rsp, -16");
#ifdef _WIN32
        output.line("sub rsp, 32");
#endif
        output.line("call axiom_native_null_reference");
        output.line("ud2");
    }
    if (output.masm) {
        output.text << "END\n";
    } else {
#if !defined(_WIN32) && !defined(__APPLE__)
        output.text << ".section .note.GNU-stack,\"\",@progbits\n";
#endif
    }
    return {output.masm ? AssemblySyntax::masm : AssemblySyntax::gas, output.text.str(),
            native_exports};
}

} // namespace axiom
