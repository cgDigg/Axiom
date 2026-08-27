#include "axiom/bytecode.hpp"
#include "axiom/language.hpp"

#include <cassert>
#include <cstdint>
#include <filesystem>

int main() {
    const auto source=std::filesystem::path(AXIOM_TEST_SOURCE_DIR)/"tools"/"tests"/"full_features.ax";
    auto program=axiom::compile_file(source);
    assert(program.major==1&&program.minor==2);
    assert(program.functions.size()>=15);
    for(const auto&instruction:program.code){if(instruction.opcode==axiom::bytecode::OpCode::jump||instruction.opcode==axiom::bytecode::OpCode::try_begin)assert(instruction.a<program.code.size());if(instruction.opcode==axiom::bytecode::OpCode::BR)assert(instruction.a<program.code.size()&&instruction.b<program.code.size());}
    for(const auto&function:program.functions)for(std::uint32_t offset=1;offset<function.code_count;++offset){const auto previous=program.code[function.code_offset+offset-1].opcode,current=program.code[function.code_offset+offset].opcode;assert(!(previous==axiom::bytecode::OpCode::RET&&current==axiom::bytecode::OpCode::jump));assert(!(previous==axiom::bytecode::OpCode::throw_value&&current==axiom::bytecode::OpCode::jump));}
    auto decoded=axiom::bytecode::decode(axiom::bytecode::encode(program));
    auto result=axiom::VirtualMachine(std::move(decoded),source.parent_path()).call("main");
    assert(std::get<std::int64_t>(result)==42);
}
