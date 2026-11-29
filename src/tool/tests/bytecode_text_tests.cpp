#include "axiom/assembler.hpp"
#include "axiom/language.hpp"
#include <bit>
#include <iostream>

namespace {
void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

void round_trip(axiom::bytecode::Program program) {
    using namespace axiom::bytecode;
    program.constants.emplace_back(std::string("\"#\\\n\r\t\0", 7) + "中文");
    program.constants.emplace_back(std::bit_cast<double>(std::uint64_t{0x8000000000000000}));
    program.constants.emplace_back(std::bit_cast<double>(std::uint64_t{0x7ff8000000000042}));
    program.constants.emplace_back(std::monostate{});
    program.constants.emplace_back(true);
    program.strings.emplace_back("metadata\n\0value", 15);
    const auto text = format_assembly(program);
    require(text.starts_with(".axasm 1\n"), "missing assembly header");
    require(text.find("func main:\n") != std::string::npos, "missing readable function header");
    require(text.find("L0:") == std::string::npos,
            "instruction-address labels must not be generated");
    auto rebuilt = assemble_program(text);
    require(encode(program) == encode(rebuilt), "assembly round-trip changed AXBIN bytes");
    require(program.code == rebuilt.code && program.strings == rebuilt.strings &&
                program.functions == rebuilt.functions &&
                program.dependencies == rebuilt.dependencies,
            "assembly lost program metadata");
    require(std::get<std::int64_t>(axiom::VirtualMachine(rebuilt).call("main")) == 42,
            "rebuilt program result mismatch");
}

template <class Action> void rejects(Action action, const std::string &expected) {
    try {
        action();
    } catch (const std::exception &error) {
        require(std::string(error.what()).find(expected) != std::string::npos, error.what());
        return;
    }
    throw std::runtime_error("expected rejection: " + expected);
}
} // namespace

int main() {
    try {
        round_trip(axiom::compile_source(
            "func twice:int(a:int){return a*2;}func main:int(){return twice(21);}"));
        round_trip(axiom::compile_source(
            "class Box{value x:int;func init:void(a:int){self.x=a;}func get:int(){return self.x;}}"
            "func main:int(){value box:Box=Box(42);return box.get();}"));
        round_trip(axiom::compile_source(
            "func main:int(){try{throw Error(\"expected\");}catch(Error){return 42;}return 0;}"));
        round_trip(
            axiom::compile_source("func main:int(){value a:int=0;while a<42;{a++;}return a;}"));
        round_trip(axiom::compile_source(
            "func main:int(){value a:unsigned int=4294967296;a+=42;"
            "if a==4294967338;{return 42;}return 0;}"));
        auto debug = axiom::compile_source("@debug func main:int(){return 42;}");
        auto stripped = axiom::compile_source(
            "func original_name:int(x:int){return x+1;}func main:int(){return original_name(41);}");
        axiom::bytecode::strip_function_symbols(stripped);
        const auto restored_stripped = axiom::bytecode::assemble_program(
            axiom::bytecode::format_assembly(stripped));
        require(axiom::bytecode::encode(stripped) == axiom::bytecode::encode(restored_stripped),
                "stripped text assembly did not round-trip");
        require(std::get<std::int64_t>(axiom::VirtualMachine(restored_stripped).call("main")) == 42,
                "stripped round-trip lost the entry point");
        require(!debug.debug_records.empty(), "debug fixture has no records");
        debug.debug_records.front().source_hash = UINT64_MAX;
        const auto restored =
            axiom::bytecode::parse_assembly(axiom::bytecode::format_assembly(debug));
        require(restored.debug_records.front().source_hash == UINT64_MAX &&
                    restored.debug_records.front().path == debug.debug_records.front().path,
                "debug mapping was not preserved");
        round_trip(debug);
        const std::string branch =
            ".axasm 1\n.program 1 7 0 0\n.constant bool 1\n.constant int 42\n.constant int 0\n"
            ".function \"main\" \"_Fmaini\" 0 0 0 64 0 6 0\n.code\n"
            "func main:\nentry:\nconstant const=0\nBR true=success false=failure\n"
            "success:\nconstant const=1\nRET returns=1\nfailure:\nconstant const=2\nRET returns=1\n";
        round_trip(axiom::bytecode::parse_assembly(branch));
        rejects(
            [&] {
                auto invalid = branch;
                invalid.replace(invalid.find("false=failure"), 13, "false=missing");
                (void)axiom::bytecode::parse_assembly(invalid);
            },
            "undefined label");
        rejects(
            [&] {
                auto invalid = branch;
                invalid.replace(invalid.find("const=0"), 7, "const=0 a=0");
                (void)axiom::bytecode::parse_assembly(invalid);
            },
            "duplicate operand");
        auto metadata = axiom::compile_source("func main:int(){return 42;}");
        metadata.dependencies.push_back("library#with\\path\n.dll");
        metadata.code.front().format = 255;
        const auto rebuilt_metadata =
            axiom::bytecode::parse_assembly(axiom::bytecode::format_assembly(metadata));
        require(axiom::bytecode::encode(metadata) == axiom::bytecode::encode(rebuilt_metadata) &&
                    rebuilt_metadata.dependencies == metadata.dependencies,
                "dependency or instruction format metadata changed");
        rejects(
            [] {
                (void)axiom::bytecode::parse_assembly(".axasm 2\n");
            },
            "unsupported");
        rejects(
            [] {
                (void)axiom::bytecode::parse_assembly(".axasm 1\n.program -1 7 0 0\n");
            },
            "integer");
        rejects(
            [] {
                (void)axiom::bytecode::parse_assembly(
                    ".axasm 1\n.program 1 7 0 0\n.string \"\\q\"\n");
            },
            "escape");
        auto text =
            axiom::bytecode::format_assembly(axiom::compile_source("func main:int(){return 42;}"));
        const auto code = text.find(".code\n");
        require(code != std::string::npos, "missing code section");
        const auto prefix = text.substr(0, code + 6);
        rejects(
            [&] {
                (void)axiom::bytecode::parse_assembly(prefix + "jump missing 0 0 0 0\n");
            },
            "undefined label");
        rejects(
            [&] {
                (void)axiom::bytecode::parse_assembly(prefix +
                                                      "x: nop 0 0 0 0 0\nx: nop 0 0 0 0 0\n");
            },
            "duplicate label");
        rejects(
            [&] {
                (void)axiom::bytecode::parse_assembly(prefix + "constant 0 0 0 256 0\n");
            },
            "one byte");
        std::cout << "Complete bytecode text round-trip passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
