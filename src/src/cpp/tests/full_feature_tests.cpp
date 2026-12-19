#include "axiom/bytecode.hpp"
#include "axiom/language.hpp"

#include <cassert>
#include <cstdint>
#include <filesystem>
#include <fstream>

int main() {
    const auto source =
        std::filesystem::path(AXIOM_TEST_SOURCE_DIR) / "tool" / "tests" / "full_features.ax";
    auto program = axiom::compile_file(source);
    assert(program.major == 1 && program.minor >= 3 && program.minor <= 13);
    assert(program.functions.size() >= 15);
    for (const auto &instruction : program.code) {
        if (instruction.opcode == axiom::bytecode::OpCode::jump ||
            instruction.opcode == axiom::bytecode::OpCode::try_begin)
            assert(instruction.a < program.code.size());
        if (instruction.opcode == axiom::bytecode::OpCode::BR)
            assert(instruction.a < program.code.size() && instruction.b < program.code.size());
    }
    for (const auto &function : program.functions)
        for (std::uint32_t offset = 1; offset < function.code_count; ++offset) {
            const auto previous = program.code[function.code_offset + offset - 1].opcode,
                       current = program.code[function.code_offset + offset].opcode;
            assert(!(previous == axiom::bytecode::OpCode::RET &&
                     current == axiom::bytecode::OpCode::jump));
            assert(!(previous == axiom::bytecode::OpCode::throw_value &&
                     current == axiom::bytecode::OpCode::jump));
        }
    auto decoded = axiom::bytecode::decode(axiom::bytecode::encode(program));
    auto result = axiom::VirtualMachine(std::move(decoded), source.parent_path()).call("main");
    assert(std::get<std::int64_t>(result) == 42);

    const auto friend_source =
        std::filesystem::path(AXIOM_TEST_SOURCE_DIR) / "tool" / "tests" / "friend_access.ax";
    auto friend_program = axiom::compile_file(friend_source);
    auto friend_result =
        axiom::VirtualMachine(std::move(friend_program), friend_source.parent_path()).call("main");
    assert(std::get<std::int64_t>(friend_result) == 42);

    const auto friend_library_source = std::filesystem::path(AXIOM_TEST_SOURCE_DIR) / "tool" /
                                       "tests" / "friend_binary_library.ax";
    const auto friend_app_source =
        std::filesystem::path(AXIOM_TEST_SOURCE_DIR) / "tool" / "tests" / "friend_binary_app.ax";
    const auto friend_directory =
        std::filesystem::temp_directory_path() / "axiom_friend_binary_test";
    const auto friend_binary = friend_directory / "friend_binary_library.axbin";
    const auto friend_symbols = friend_directory / "friend_binary_library.symbol";
    std::filesystem::create_directories(friend_directory);
    auto friend_library = axiom::compile_library_file(friend_library_source);
    axiom::bytecode::write_file(friend_library.program, friend_binary);
    {
        std::ofstream output(friend_symbols, std::ios::binary | std::ios::trunc);
        assert(output);
        output << friend_library.symbols;
        assert(output);
    }
    auto friend_app = axiom::compile_file(friend_app_source, {friend_directory});
    auto friend_binary_result =
        axiom::VirtualMachine(std::move(friend_app), friend_directory).call("main");
    assert(std::get<std::int64_t>(friend_binary_result) == 42);
    std::filesystem::remove(friend_symbols);
    std::filesystem::remove(friend_binary);
    std::filesystem::remove(friend_directory);
}
