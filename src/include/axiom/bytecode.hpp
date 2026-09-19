#pragma once
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace axiom::bytecode {

class FormatError final : public std::runtime_error { using runtime_error::runtime_error; };

enum class SectionType : std::uint32_t { strings=1, types=2, constants=3, functions=4, code=5, debug=6, dependencies=7 };
enum class ConstantTag : std::uint8_t { null_value=0, boolean=1, int64=2, float64=3, string=4 };
enum class OpCode : std::uint16_t {
    nop, constant, LLCL, SLCL, pop, ADD, multiply, divide,
    modulo, negate, equal, not_equal, less, less_equal, greater, greater_equal,
    jump, BR, call, RET,
    make_array, load_index, store_index, array_size,
    new_object, load_member, store_member, load_static, store_static,
    try_begin, try_end, throw_value, free_local, list_new, list_delete,
    LADD, LSUB, LMUL, LDIV, LMOD, LNEG,
    LEQ, LNE, LLT, LLE, LGT, LGE, LAND, LOR,
    LCALL, LIFJUMP, make_container, container_type
};

using Constant = std::variant<std::monostate, bool, std::int64_t, double, std::string>;

struct Instruction {
    OpCode opcode{OpCode::nop};
    std::uint8_t format{};
    std::uint8_t flags{};
    std::uint32_t a{}, b{}, c{};
    auto operator==(const Instruction&) const -> bool = default;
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
    auto operator==(const Function&) const -> bool = default;
};

struct Program {
    std::uint16_t major{1}, minor{2};
    std::uint32_t flags{};
    std::uint32_t entry_function{};
    std::vector<std::string> strings;
    std::vector<std::string> dependencies;
    std::vector<Constant> constants;
    std::vector<Function> functions;
    std::vector<Instruction> code;
};

[[nodiscard]] std::vector<std::uint8_t> encode(const Program& program);
[[nodiscard]] Program decode(const std::vector<std::uint8_t>& bytes);
void write_file(const Program& program, const std::filesystem::path& path);
[[nodiscard]] Program read_file(const std::filesystem::path& path);
[[nodiscard]] std::string opcode_name(OpCode opcode);

} // namespace axiom::bytecode
