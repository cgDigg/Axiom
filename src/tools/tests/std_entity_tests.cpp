#include "axiom/bytecode.hpp"
#include "axiom/language.hpp"

#include <cassert>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

int main() {
    const auto root = std::filesystem::path(AXIOM_TEST_SOURCE_DIR);
    const auto source = root / "tools" / "tests" / "std_entity.ax";
    const auto output = std::filesystem::current_path() / "axiom_std_entity_test.txt";
    std::filesystem::remove(output);

    auto program = axiom::compile_file(source, {root / "std"});
    auto encoded = axiom::bytecode::encode(program);
    auto decoded = axiom::bytecode::decode(encoded);
    auto result = axiom::VirtualMachine(std::move(decoded), source.parent_path(),
                                        std::vector<std::string>{"first", "second"})
                      .call("main");

    assert(std::get<std::int64_t>(result) == 42);
    assert(std::filesystem::is_regular_file(output));
    std::filesystem::remove(output);
}
