/*
 * Module: Implements the versioned AXBIN binary format, bounds checking,
 * section encoding and human-readable instruction descriptions.
 */

#include "axiom/bytecode.hpp"
#include "axiom/crc32.hpp"
#if defined(AXIOM_RUNTIME_REWRITE) && defined(AXIOM_RUNTIME_EXPERIMENTAL_KERNELS)
#include "axiom/runtime_primitives.hpp"
#endif
#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <unordered_map>

namespace axiom::bytecode {
namespace {
constexpr std::array<std::uint8_t, 8> magic{'A', 'X', 'I', 'O', 'M', 0, 1, 0};
constexpr std::size_t header_size = 40, section_entry_size = 32, instruction_size = 16;

/*
 * Collects serialized bytes in a deterministic little-endian representation.
 */
struct Writer {
    std::vector<std::uint8_t> data;

    template <class T> void put(T value) {
        static_assert(std::is_integral_v<T>);
        using U = std::make_unsigned_t<T>;
        U raw = static_cast<U>(value);
        for (std::size_t i = 0; i < sizeof(T); ++i)
            data.push_back(static_cast<std::uint8_t>(raw >> (i * 8)));
    }

    void bytes(const void *source, std::size_t size) {
        const auto *first = static_cast<const std::uint8_t *>(source);
        data.insert(data.end(), first, first + size);
    }
};

/*
 * Reads from a bounded byte sequence and rejects truncated input.
 */
struct Reader {
    const std::vector<std::uint8_t> &data;
    std::size_t position{}, end{};

    Reader(const std::vector<std::uint8_t> &value, std::size_t begin, std::size_t length)
        : data(value), position(begin), end(begin + length) {
        if (begin > value.size() || length > value.size() - begin)
            throw FormatError("section is outside file bounds");
    }

    template <class T> T get() {
        static_assert(std::is_integral_v<T>);
        if (sizeof(T) > end - position)
            throw FormatError("unexpected end of bytecode");
        using U = std::make_unsigned_t<T>;
        U value{};
        for (std::size_t i = 0; i < sizeof(T); ++i)
            value |= static_cast<U>(data[position++]) << (i * 8);
        return static_cast<T>(value);
    }

    std::string text(std::size_t size) {
        if (size > end - position)
            throw FormatError("truncated UTF-8 string");
        std::string value(reinterpret_cast<const char *>(data.data() + position), size);
        position += size;
        return value;
    }

    void finished() const {
        if (position != end)
            throw FormatError("section contains trailing bytes");
    }
};

std::uint32_t crc32(const std::vector<std::uint8_t> &value, std::size_t offset = 0,
                    std::size_t size = std::numeric_limits<std::size_t>::max()) {
    size = std::min(size, value.size() - offset);
    std::uint32_t crc = 0xffffffffu;
    for (std::size_t i = offset; i < offset + size; ++i) {
#if defined(AXIOM_RUNTIME_REWRITE) && defined(AXIOM_RUNTIME_EXPERIMENTAL_KERNELS)
        crc = axiom::detail::runtime_crc32_step(crc, value[i]);
#else
        crc = axiom::detail::crc32_table[(crc ^ value[i]) & 255u] ^ (crc >> 8);
#endif
    }
    return ~crc;
}

/*
 * Describes an encoded table using byte offsets and counts in the AXBIN image.
 */
struct Section {
    SectionType type;
    std::uint32_t flags{};
    std::vector<std::uint8_t> bytes;
    std::uint32_t count{};
    std::uint64_t offset{};
};

std::uint32_t checked_u32(std::size_t value, const char *what) {
    if (value > std::numeric_limits<std::uint32_t>::max())
        throw FormatError(std::string(what) + " is too large");
    return static_cast<std::uint32_t>(value);
}

/*
 * Reject malformed indices, flags and ranges before any consumer interprets
 * the program.
 */
void validate_program(const Program &p) {
    if (p.major != 1 || (p.minor < 2 || p.minor > 13)) {
        throw FormatError("unsupported AXBIN instruction-set version");
    }
    if (p.functions.empty())
        throw FormatError("program has no functions");
    if (p.minor < 13 && std::any_of(p.constants.begin(), p.constants.end(), [](const auto &value) {
            return std::holds_alternative<std::uint64_t>(value);
        }))
        throw FormatError("uint64 constants require AXBIN 1.13");
    if ((p.flags & managed_heap_flag) && p.minor < 10)
        throw FormatError("managed heap requires AXBIN 1.10");
    if ((p.flags & stripped_symbols_flag) && p.minor < 12)
        throw FormatError("stripped functions require AXBIN 1.12");
    const bool nullable =
        std::any_of(p.strings.begin(), p.strings.end(),
                    [](const auto &name) {
                        return name.starts_with("__axiom_nullable_");
                    }) ||
        std::any_of(p.functions.begin(), p.functions.end(), [](const auto &function) {
            return function.return_type == 13;
        });
    if (nullable && p.minor < 9)
        throw FormatError("nullable values require AXBIN 1.9");
    if (p.entry_function >= p.functions.size())
        throw FormatError("entry function index is invalid");
    for (const auto &fn : p.functions)
        if (fn.code_offset > p.code.size() || fn.code_count > p.code.size() - fn.code_offset)
            throw FormatError("function code range is invalid");
    for (const auto &ins : p.code) {
        if (ins.opcode == OpCode::push_local || ins.opcode == OpCode::pop_local) {
            if (p.minor < 8)
                throw FormatError("protection stack instructions require AXBIN 1.8");
            if (ins.format || ins.flags || ins.b || ins.c)
                throw FormatError("invalid protection stack instruction fields");
        }
        if (ins.opcode >= OpCode::SHL && ins.opcode <= OpCode::LSHR) {
            if (p.minor < 7)
                throw FormatError("shift instructions require AXBIN 1.7");
            if (ins.flags > static_cast<std::uint8_t>(ShiftKind::string))
                throw FormatError("invalid shift kind");
            if (ins.opcode >= OpCode::LSHL && (ins.a >= 16 || ins.b >= 16 || ins.c >= 16))
                throw FormatError("shift slot must be in 0..15");
        }
        if (ins.opcode == OpCode::BITNOT || ins.opcode == OpCode::LBITNOT) {
            if (p.minor < 6)
                throw FormatError("bitwise not requires AXBIN 1.6");
            if ((ins.flags & ~bitnot_byte_flag) != 0)
                throw FormatError("invalid BITNOT width flag");
            if (ins.opcode == OpCode::LBITNOT && (ins.a >= 16 || ins.c >= 16))
                throw FormatError("local bitwise slot must be in 0..15");
        }
        if (ins.opcode >= OpCode::BITAND && ins.opcode <= OpCode::LBITXOR && p.minor < 5)
            throw FormatError("bitwise instructions require AXBIN 1.5");
        if ((ins.opcode == OpCode::function_ref || ins.opcode == OpCode::call_indirect) &&
            p.minor < 4)
            throw FormatError("fhandle instructions require AXBIN 1.4");
        if (ins.opcode == OpCode::SLCL && (ins.flags & local_store_keep_flag) != 0 && p.minor < 3) {
            throw FormatError("SLCL keep requires AXBIN 1.3");
        }
        if (ins.opcode == OpCode::checked_unsigned) {
            const auto operation = static_cast<OpCode>(ins.a);
            const bool common = operation == OpCode::nop || operation == OpCode::ADD ||
                                operation == OpCode::LSUB || operation == OpCode::multiply;
            const bool valid_operation =
                common || (ins.b == 1 ? operation == OpCode::divide
                                      : operation == OpCode::modulo ||
                                            operation == OpCode::floor_divide ||
                                            (operation >= OpCode::BITAND && operation <= OpCode::BITXOR));
            if (p.minor < 11)
                throw FormatError("unsigned operations require AXBIN 1.11");
            const bool comparison = operation == OpCode::equal || operation == OpCode::not_equal ||
                                    operation == OpCode::less || operation == OpCode::less_equal ||
                                    operation == OpCode::greater || operation == OpCode::greater_equal;
            const bool wide_operation = p.minor >= 13 &&
                ((ins.b == 0 && comparison) || (ins.b == 2 && operation == OpCode::divide) ||
                 (ins.b == 3 && operation == OpCode::nop));
            if (((ins.b <= 1 && !valid_operation && !wide_operation) ||
                 (ins.b > 1 && !wide_operation)) || ins.a > 70 ||
                ins.b > (p.minor >= 13 ? 3u : 1u) || ins.c != 0 ||
                ins.flags != 0 || ins.format != 0)
                throw FormatError("invalid checked_unsigned operands");
        }
        if (ins.opcode == OpCode::subtract && p.minor < 13)
            throw FormatError("subtract requires AXBIN 1.13");
        if (static_cast<std::uint16_t>(ins.opcode) >
            static_cast<std::uint16_t>(OpCode::subtract))
            throw FormatError("unknown opcode");
        if (ins.opcode == OpCode::call_indirect && ins.a >= p.strings.size())
            throw FormatError("indirect call signature index is invalid");
        if (ins.opcode == OpCode::constant && ins.a >= p.constants.size())
            throw FormatError("constant index is invalid");
        if ((ins.opcode == OpCode::call || ins.opcode == OpCode::function_ref) &&
            ins.a >= p.functions.size())
            throw FormatError("function index is invalid");
        if (ins.opcode >= OpCode::LBITAND && ins.opcode <= OpCode::LBITXOR &&
            (ins.a >= 16 || ins.b >= 16 || ins.c >= 16))
            throw FormatError("local bitwise slot must be in 0..15");
        if (ins.opcode == OpCode::LCALL && (ins.a >= p.functions.size() || ins.c >= 16))
            throw FormatError("LCALL operand is invalid");
        if (ins.opcode == OpCode::RET && ins.a > 1)
            throw FormatError("RET value flag is invalid");
        if (ins.opcode == OpCode::new_object && ins.a >= p.strings.size())
            throw FormatError("object type string index is invalid");
        if (ins.opcode == OpCode::make_array && (ins.flags & array_element_type_flag) != 0 &&
            ins.b >= p.strings.size()) {
            throw FormatError("array element type string index is invalid");
        }
        if (ins.opcode == OpCode::new_object && (ins.flags & object_ancestry_flag) != 0 &&
            ins.c >= p.strings.size()) {
            throw FormatError("object ancestry string index is invalid");
        }
        if (ins.opcode == OpCode::try_begin && (ins.flags & typed_catch_flag) != 0) {
            if (ins.b != UINT32_MAX && ins.b >= p.strings.size()) {
                throw FormatError("catch type string index is invalid");
            }
            const auto owner =
                std::find_if(p.functions.begin(), p.functions.end(), [&](const Function &fn) {
                    const auto pc = static_cast<std::uint32_t>(&ins - p.code.data());
                    return pc >= fn.code_offset && pc - fn.code_offset < fn.code_count;
                });
            if (owner == p.functions.end() || ins.c >= owner->local_count) {
                throw FormatError("catch message slot is invalid");
            }
            if (ins.a < owner->code_offset || ins.a - owner->code_offset >= owner->code_count) {
                throw FormatError("catch target is outside function");
            }
        }
        if (ins.opcode == OpCode::make_container && ins.a >= p.strings.size())
            throw FormatError("container type string index is invalid");
        if ((ins.opcode == OpCode::jump || ins.opcode == OpCode::try_begin) &&
            ins.a >= p.code.size())
            throw FormatError("control-flow target is outside code");
        if (ins.opcode == OpCode::BR && (ins.a >= p.code.size() || ins.b >= p.code.size()))
            throw FormatError("branch target is outside code");
        if (ins.opcode == OpCode::LIFJUMP &&
            (ins.a >= 16 || ins.b >= p.code.size() || ins.c >= p.code.size()))
            throw FormatError("LIFJUMP operand is invalid");
        if (ins.opcode >= OpCode::LADD && ins.opcode <= OpCode::LOR && ins.opcode != OpCode::LNEG &&
            (ins.a >= 16 || ins.b >= 16 || ins.c >= 16))
            throw FormatError("local operation slot is outside the 16-slot window");
        if (ins.opcode == OpCode::LNEG && (ins.a >= 16 || ins.c >= 16))
            throw FormatError("LNEG slot is outside the 16-slot window");
    }
}
} // namespace

void validate(const Program &program) {
    validate_program(program);
}

std::string function_label(const Program &program, const Function &function) {
    if (program.flags & stripped_symbols_flag)
        return "??";
    return function.name + " [" + function.symbol + "]";
}

/*
 * Remove identifying function names while retaining executable metadata and
 * required external contracts.
 */
void strip_function_symbols(Program &program) {
    if (program.flags & stripped_symbols_flag)
        return;
    std::vector<std::pair<std::string, std::string>> replacements;
    for (std::size_t index = 0; index < program.functions.size(); ++index) {
        auto &function = program.functions[index];
        // Dynamic dependencies resolve the library's exported ABI by name.
        if ((function.flags & 0x60000000u) != 0)
            continue;
        const auto marker = function.symbol.rfind("_F" + function.name);
        if (marker == std::string::npos)
            throw FormatError("cannot strip an invalid function signature");
        const auto anonymous = "__fn" + std::to_string(index);
        auto symbol = function.symbol.substr(0, marker + 2) + anonymous +
                      function.symbol.substr(marker + 2 + function.name.size());
        replacements.emplace_back(function.symbol, symbol);
        replacements.emplace_back(function.name, anonymous);
        function.name = anonymous;
        function.symbol = std::move(symbol);
    }
    std::vector<bool> runtime_strings(program.strings.size());
    for (const auto &instruction : program.code) {
        if (instruction.opcode == OpCode::new_object ||
            instruction.opcode == OpCode::make_container)
            runtime_strings.at(instruction.a) = true;
        if (instruction.opcode == OpCode::new_object &&
            (instruction.flags & object_ancestry_flag))
            runtime_strings.at(instruction.c) = true;
        if (instruction.opcode == OpCode::make_array &&
            (instruction.flags & array_element_type_flag))
            runtime_strings.at(instruction.b) = true;
        if (instruction.opcode == OpCode::try_begin &&
            (instruction.flags & typed_catch_flag) && instruction.b != UINT32_MAX)
            runtime_strings.at(instruction.b) = true;
    }
    for (std::size_t index = 0; index < program.strings.size(); ++index) {
        if (runtime_strings[index])
            continue;
        auto &text = program.strings[index];
        for (const auto &[original, anonymous] : replacements) {
            if (text == original) {
                text = anonymous;
                break;
            }
            const auto hint = "@axiom.hint|" + original + "|";
            if (text.starts_with(hint)) {
                text = "@axiom.hint|" + anonymous + "|" + text.substr(hint.size());
                break;
            }
        }
    }
    program.debug_records.clear();
    program.flags |= stripped_symbols_flag;
    program.minor = std::max<std::uint16_t>(program.minor, 12);
}

/*
 * Write fixed-format sections using checked sizes and offsets instead of host
 * struct layout.
 */
std::vector<std::uint8_t> encode(const Program &p) {
    validate_program(p);
    std::vector<std::string> strings = p.strings;
    auto string_index = [&](const std::string &value) {
        auto it = std::find(strings.begin(), strings.end(), value);
        if (it == strings.end()) {
            strings.push_back(value);
            return checked_u32(strings.size() - 1, "string table");
        }
        return checked_u32(static_cast<std::size_t>(it - strings.begin()), "string table");
    };
    for (const auto &fn : p.functions) {
        (void)string_index(fn.name);
        (void)string_index(fn.symbol);
    }
    for (const auto &c : p.constants)
        if (const auto *s = std::get_if<std::string>(&c))
            (void)string_index(*s);
    for (const auto &dependency : p.dependencies)
        (void)string_index(dependency);
    std::vector<Section> sections;
    Writer sw;
    for (const auto &s : strings) {
        sw.put(checked_u32(s.size(), "string"));
        sw.bytes(s.data(), s.size());
    }
    sections.push_back(
        {SectionType::strings, 0, std::move(sw.data), checked_u32(strings.size(), "strings")});
    Writer dw;
    for (const auto &dependency : p.dependencies)
        dw.put(string_index(dependency));
    sections.push_back({SectionType::dependencies, 0, std::move(dw.data),
                        checked_u32(p.dependencies.size(), "dependencies")});
    Writer cw;
    for (const auto &c : p.constants) {
        if (std::holds_alternative<std::monostate>(c))
            cw.put<std::uint8_t>(0);
        else if (const auto *boolean_value = std::get_if<bool>(&c)) {
            cw.put<std::uint8_t>(1);
            cw.put<std::uint8_t>(*boolean_value);
        } else if (const auto *integer_value = std::get_if<std::int64_t>(&c)) {
            cw.put<std::uint8_t>(2);
            cw.put(*integer_value);
        } else if (const auto *unsigned_value = std::get_if<std::uint64_t>(&c)) {
            if (p.minor < 13)
                throw FormatError("uint64 constants require AXBIN 1.13");
            cw.put<std::uint8_t>(5);
            cw.put(*unsigned_value);
        } else if (const auto *float_value = std::get_if<double>(&c)) {
            cw.put<std::uint8_t>(3);
            cw.put(std::bit_cast<std::uint64_t>(*float_value));
        } else
            cw.put<std::uint8_t>(4), cw.put(string_index(std::get<std::string>(c)));
    }
    sections.push_back({SectionType::constants, 0, std::move(cw.data),
                        checked_u32(p.constants.size(), "constants")});
    Writer fw;
    for (const auto &fn : p.functions) {
        fw.put(string_index(fn.name));
        fw.put(string_index(fn.symbol));
        fw.put(fn.return_type);
        fw.put(fn.parameter_count);
        fw.put(fn.local_count);
        fw.put(fn.max_stack);
        fw.put(fn.code_offset);
        fw.put(fn.code_count);
        fw.put(fn.flags);
    }
    sections.push_back({SectionType::functions, 0, std::move(fw.data),
                        checked_u32(p.functions.size(), "functions")});
    Writer iw;
    for (const auto &ins : p.code) {
        iw.put(static_cast<std::uint16_t>(ins.opcode));
        iw.put(ins.format);
        iw.put(ins.flags);
        iw.put(ins.a);
        iw.put(ins.b);
        iw.put(ins.c);
    }
    sections.push_back(
        {SectionType::code, 0, std::move(iw.data), checked_u32(p.code.size(), "instructions")});

    const std::uint64_t table_offset = header_size;
    std::uint64_t payload_offset = table_offset + sections.size() * section_entry_size;
    for (auto &section : sections) {
        section.offset = payload_offset;
        payload_offset += section.bytes.size();
    }
    Writer out;
    out.bytes(magic.data(), magic.size());
    out.put(p.major);
    out.put(p.minor);
    out.put(p.flags);
    out.put(payload_offset);
    out.put(table_offset);
    out.put(checked_u32(sections.size(), "sections"));
    out.put(p.entry_function);
    for (const auto &s : sections) {
        out.put(static_cast<std::uint32_t>(s.type));
        out.put(s.flags);
        out.put(s.offset);
        out.put(static_cast<std::uint64_t>(s.bytes.size()));
        out.put(s.count);
        out.put(crc32(s.bytes));
    }
    for (const auto &s : sections)
        out.bytes(s.bytes.data(), s.bytes.size());
    return out.data;
}

/*
 * Validate the on-disk format and reconstruct owned program data from bounded
 * sections.
 */
Program decode(const std::vector<std::uint8_t> &bytes) {
    if (bytes.size() < header_size)
        throw FormatError("file is smaller than AXBIN header");
    if (!std::equal(magic.begin(), magic.end(), bytes.begin()))
        throw FormatError("invalid AXBIN magic");
    Reader head(bytes, 8, header_size - 8);
    Program p;
    p.major = head.get<std::uint16_t>();
    p.minor = head.get<std::uint16_t>();
    p.flags = head.get<std::uint32_t>();
    const auto file_size = head.get<std::uint64_t>(), table_offset = head.get<std::uint64_t>();
    const auto section_count = head.get<std::uint32_t>();
    p.entry_function = head.get<std::uint32_t>();
    if (p.major != 1 || (p.minor < 2 || p.minor > 13)) {
        throw FormatError("unsupported AXBIN instruction-set version");
    }
    if (file_size != bytes.size()) {
        throw FormatError("declared file size does not match");
    }
    if (table_offset > bytes.size() ||
        static_cast<std::uint64_t>(section_count) * section_entry_size >
            bytes.size() - table_offset)
        throw FormatError("invalid section table");

    struct View {
        SectionType type;
        std::uint32_t flags;
        std::uint64_t offset, size;
        std::uint32_t count, crc;
    };

    std::vector<View> views;
    Reader table(bytes, static_cast<std::size_t>(table_offset), section_count * section_entry_size);
    for (std::uint32_t i = 0; i < section_count; ++i) {
        View v{static_cast<SectionType>(table.get<std::uint32_t>()),
               table.get<std::uint32_t>(),
               table.get<std::uint64_t>(),
               table.get<std::uint64_t>(),
               table.get<std::uint32_t>(),
               table.get<std::uint32_t>()};
        if (v.offset > bytes.size() || v.size > bytes.size() - v.offset)
            throw FormatError("section outside file");
        if (crc32(bytes, static_cast<std::size_t>(v.offset), static_cast<std::size_t>(v.size)) !=
            v.crc)
            throw FormatError("section CRC32 mismatch");
        views.push_back(v);
    }
    auto ordered = views;
    std::sort(ordered.begin(), ordered.end(), [](auto &a, auto &b) {
        return a.offset < b.offset;
    });
    for (std::size_t i = 1; i < ordered.size(); ++i)
        if (ordered[i - 1].offset + ordered[i - 1].size > ordered[i].offset)
            throw FormatError("overlapping sections");
    auto find = [&](SectionType type) -> const View & {
        auto it = std::find_if(views.begin(), views.end(), [&](auto &v) {
            return v.type == type;
        });
        if (it == views.end())
            throw FormatError("missing required section");
        return *it;
    };
    const auto &sv = find(SectionType::strings);
    Reader sr(bytes, sv.offset, sv.size);
    for (std::uint32_t i = 0; i < sv.count; ++i)
        p.strings.push_back(sr.text(sr.get<std::uint32_t>()));
    sr.finished();
    if (auto dependency_view = std::find_if(views.begin(), views.end(),
                                            [](const View &view) {
                                                return view.type == SectionType::dependencies;
                                            });
        dependency_view != views.end()) {
        Reader dependencies(bytes, dependency_view->offset, dependency_view->size);
        for (std::uint32_t i = 0; i < dependency_view->count; ++i) {
            auto index = dependencies.get<std::uint32_t>();
            if (index >= p.strings.size())
                throw FormatError("dependency string index is invalid");
            p.dependencies.push_back(p.strings[index]);
        }
        dependencies.finished();
    }
    const auto &cv = find(SectionType::constants);
    Reader cr(bytes, cv.offset, cv.size);
    for (std::uint32_t i = 0; i < cv.count; ++i) {
        switch (cr.get<std::uint8_t>()) {
        case 0:
            p.constants.emplace_back(std::monostate{});
            break;
        case 1:
            p.constants.emplace_back(cr.get<std::uint8_t>() != 0);
            break;
        case 2:
            p.constants.emplace_back(cr.get<std::int64_t>());
            break;
        case 3:
            p.constants.emplace_back(std::bit_cast<double>(cr.get<std::uint64_t>()));
            break;
        case 4: {
            auto n = cr.get<std::uint32_t>();
            if (n >= p.strings.size())
                throw FormatError("constant string index is invalid");
            p.constants.emplace_back(p.strings[n]);
            break;
        }
        case 5:
            if (p.minor < 13)
                throw FormatError("uint64 constants require AXBIN 1.13");
            p.constants.emplace_back(cr.get<std::uint64_t>());
            break;
        default:
            throw FormatError("unknown constant tag");
        }
    }
    cr.finished();
    const auto &fv = find(SectionType::functions);
    Reader fr(bytes, fv.offset, fv.size);
    for (std::uint32_t i = 0; i < fv.count; ++i) {
        auto ni = fr.get<std::uint32_t>(), si = fr.get<std::uint32_t>();
        if (ni >= p.strings.size() || si >= p.strings.size())
            throw FormatError("function string index is invalid");
        Function fn{p.strings[ni], p.strings[si]};
        fn.return_type = fr.get<std::uint32_t>();
        fn.parameter_count = fr.get<std::uint32_t>();
        fn.local_count = fr.get<std::uint32_t>();
        fn.max_stack = fr.get<std::uint32_t>();
        fn.code_offset = fr.get<std::uint32_t>();
        fn.code_count = fr.get<std::uint32_t>();
        fn.flags = fr.get<std::uint32_t>();
        p.functions.push_back(std::move(fn));
    }
    fr.finished();
    const auto &iv = find(SectionType::code);
    if (iv.size != static_cast<std::uint64_t>(iv.count) * instruction_size)
        throw FormatError("invalid code section length");
    Reader ir(bytes, iv.offset, iv.size);
    for (std::uint32_t i = 0; i < iv.count; ++i)
        p.code.push_back({static_cast<OpCode>(ir.get<std::uint16_t>()), ir.get<std::uint8_t>(),
                          ir.get<std::uint8_t>(), ir.get<std::uint32_t>(), ir.get<std::uint32_t>(),
                          ir.get<std::uint32_t>()});
    validate_program(p);
    return p;
}

void write_file(const Program &p, const std::filesystem::path &path) {
    auto bytes = encode(p);
    std::ofstream out(path, std::ios::binary);
    if (!out)
        throw FormatError("cannot open output file");
    out.write(reinterpret_cast<const char *>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    if (!out)
        throw FormatError("cannot write bytecode file");
}

Program read_file(const std::filesystem::path &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw FormatError("cannot open bytecode file");
    std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in),
                                    std::istreambuf_iterator<char>()};
    return decode(bytes);
}

std::string opcode_name(OpCode op) {
    static const std::array names{"nop",
                                  "constant",
                                  "LLCL",
                                  "SLCL",
                                  "pop",
                                  "ADD",
                                  "multiply",
                                  "divide",
                                  "modulo",
                                  "negate",
                                  "equal",
                                  "not_equal",
                                  "less",
                                  "less_equal",
                                  "greater",
                                  "greater_equal",
                                  "jump",
                                  "BR",
                                  "call",
                                  "RET",
                                  "make_array",
                                  "load_index",
                                  "store_index",
                                  "array_size",
                                  "new_object",
                                  "load_member",
                                  "store_member",
                                  "load_static",
                                  "store_static",
                                  "try_begin",
                                  "try_end",
                                  "throw_value",
                                  "free_local",
                                  "list_new",
                                  "list_delete",
                                  "LADD",
                                  "LSUB",
                                  "LMUL",
                                  "LDIV",
                                  "LMOD",
                                  "LNEG",
                                  "LEQ",
                                  "LNE",
                                  "LLT",
                                  "LLE",
                                  "LGT",
                                  "LGE",
                                  "LAND",
                                  "LOR",
                                  "LCALL",
                                  "LIFJUMP",
                                  "make_container",
                                  "container_type",
                                  "floor_divide",
                                  "function_ref",
                                  "call_indirect",
                                  "BITAND",
                                  "BITOR",
                                  "BITXOR",
                                  "LBITAND",
                                  "LBITOR",
                                  "LBITXOR",
                                  "BITNOT",
                                  "LBITNOT",
                                  "SHL",
                                  "SHR",
                                  "LSHL",
                                  "LSHR",
                                  "push",
                                  "pop",
                                  "checked_unsigned",
                                  "subtract"};
    auto i = static_cast<std::size_t>(op);
    return i < names.size() ? names[i] : "<invalid>";
}

std::string describe_constant(const Constant &constant) {
    if (std::holds_alternative<std::monostate>(constant))
        return "null";
    if (const auto *value = std::get_if<bool>(&constant))
        return *value ? "bool(true)" : "bool(false)";
    if (const auto *value = std::get_if<std::uint64_t>(&constant))
        return "unsigned int(" + std::to_string(*value) + ")";
    if (const auto *value = std::get_if<std::int64_t>(&constant))
        return "int(" + std::to_string(*value) + ")";
    if (const auto *value = std::get_if<double>(&constant)) {
        std::ostringstream out;
        out << "float(" << std::setprecision(std::numeric_limits<double>::max_digits10) << *value
            << ')';
        return out.str();
    }
    std::string result = "str(\"";
    for (const char value : std::get<std::string>(constant))
        switch (value) {
        case '\\':
            result += "\\\\";
            break;
        case '"':
            result += "\\\"";
            break;
        case '\n':
            result += "\\n";
            break;
        case '\r':
            result += "\\r";
            break;
        case '\t':
            result += "\\t";
            break;
        default:
            result += value;
            break;
        }
    return result + "\")";
}

std::string instruction_annotation(const Program &program, const Instruction &instruction) {
    if (instruction.opcode == OpCode::push_local)
        return "protection.push(local[" + std::to_string(instruction.a) + "])";
    if (instruction.opcode == OpCode::pop_local)
        return "local[" + std::to_string(instruction.a) + "] = protection.pop()";
    if (instruction.opcode >= OpCode::SHL && instruction.opcode <= OpCode::LSHR) {
        constexpr std::string_view types[]{"int (64 bits)", "byte (8 bits)", "float (64 raw bits)",
                                           "bool (8 bits, normalized)", "str (4096 bits)"};
        return instruction.flags < 5 ? std::string(types[instruction.flags])
                                     : "<invalid shift kind>";
    }
    if (instruction.opcode == OpCode::SLCL && (instruction.flags & local_store_keep_flag) != 0) {
        return "local[" + std::to_string(instruction.a) + "] = stack.top (keep, checked)";
    }
    if (instruction.opcode == OpCode::try_begin && (instruction.flags & typed_catch_flag) != 0) {
        const auto type = instruction.b == UINT32_MAX ? std::string("*")
                                                      : (instruction.b < program.strings.size()
                                                             ? program.strings[instruction.b]
                                                             : "<invalid>");
        return "catch(" + type + "), Error.message -> local[" + std::to_string(instruction.c) + "]";
    }
    if (instruction.opcode == OpCode::constant) {
        if (instruction.a >= program.constants.size())
            return "constant[" + std::to_string(instruction.a) + "] <invalid>";
        return "constant[" + std::to_string(instruction.a) +
               "] = " + describe_constant(program.constants[instruction.a]);
    }
    if (instruction.opcode == OpCode::call_indirect)
        return "indirect call signature: " + program.strings.at(instruction.a);
    if (instruction.opcode == OpCode::call || instruction.opcode == OpCode::LCALL ||
        instruction.opcode == OpCode::function_ref) {
        if (instruction.a >= program.functions.size())
            return "function[" + std::to_string(instruction.a) + "] <invalid>";
        const auto &function = program.functions[instruction.a];
        if (program.flags & stripped_symbols_flag)
            return "function[" + std::to_string(instruction.a) + "] ??";
        return "function[" + std::to_string(instruction.a) + "] " + function.name + " " +
               function.symbol;
    }
    return {};
}
} // namespace axiom::bytecode
