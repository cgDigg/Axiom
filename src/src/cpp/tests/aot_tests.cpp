#include "axiom/aot.hpp"
#include "axiom/language.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const std::string &message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

std::string read_file(const std::filesystem::path &path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw std::runtime_error("cannot read test output: " + path.string());
    }
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

template <class Operation> void expect_error(Operation operation, std::string_view expected) {
    try {
        operation();
    } catch (const std::exception &error) {
        require(std::string(error.what()).find(expected) != std::string::npos,
                "unexpected AOT error: " + std::string(error.what()));
        return;
    }
    throw std::runtime_error("expected AOT failure containing: " + std::string(expected));
}

std::filesystem::path unique_test_directory() {
    const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
           ("axiom_aot_assembly_test_" + std::to_string(suffix));
}

} // namespace

int main() {
    namespace fs = std::filesystem;
    const auto directory = unique_test_directory();
    fs::create_directories(directory);
    try {
        const auto syntax = axiom::configured_assembly_syntax();
        const auto syntax_name = std::string(axiom::assembly_syntax_name(syntax));
        const auto assembly_extension = std::string(axiom::assembly_file_extension(syntax));
        const auto object_extension = std::string(axiom::object_file_extension());
        const axiom::AotToolchain toolchain{AXIOM_TEST_ASSEMBLER, AXIOM_TEST_LINKER,
                                            axiom::AotToolchainFlavor::placeholder};

        auto program = axiom::compile_source("func main:int(){return 42;}");
        const auto artifacts = axiom::generate_aot(program);
        require(artifacts.syntax == syntax, "AOT did not use the configured assembly syntax");
        require(artifacts.assembly.starts_with(syntax == axiom::AssemblySyntax::masm
                                                   ? "; axiom-aot-syntax: masm"
                                                   : "# axiom-aot-syntax: gas"),
                "assembly syntax marker is missing");
        require(artifacts.assembly.find("axiom_program:") == std::string::npos &&
                    artifacts.assembly.find("axiom_aot_execute") == std::string::npos,
                "native AOT must not embed AXBIN or invoke an interpreter");
        require(artifacts.assembly.find("call axiom_fn_0") != std::string::npos,
                "native entry does not really call main");
        require(artifacts.assembly.find("function[0] main") != std::string::npos,
                "function annotation is missing");
        require(artifacts.assembly.find("constant[0] = int(42)") != std::string::npos,
                "constant annotation is missing");
        require(artifacts.assembly.find("axiom_aot_entry") != std::string::npos,
                "executable assembly entry is missing");
        require(artifacts.assembly.find("#include") == std::string::npos &&
                    artifacts.assembly.find("std::") == std::string::npos,
                "AOT output still contains C++ source");

        const auto binary = directory / "program.axbin";
        auto assembly = directory / "program";
        assembly.replace_extension(assembly_extension);
        auto object = directory / "program";
        object.replace_extension(object_extension);
        const auto linked = directory / "program.fake";
        axiom::bytecode::write_file(program, binary);
        axiom::build_aot(binary, assembly, object, linked, toolchain);

        require(fs::is_regular_file(assembly), "AOT assembly file was not created");
        require(read_file(object).starts_with("AXIOM_FAKE_OBJECT 1\n"),
                "placeholder assembler output is invalid");
        const auto linked_text = read_file(linked);
        require(linked_text.starts_with("AXIOM_FAKE_LINKED 1\n"),
                "placeholder linker output is invalid");
        require(linked_text.find("kind=executable") != std::string::npos,
                "placeholder linker did not receive executable mode");

        auto system_object = directory / "program-system";
        system_object.replace_extension(object_extension);
        const auto system_linked = directory / "program-system.fake";
        const axiom::AotToolchain system_toolchain{AXIOM_TEST_ASSEMBLER, AXIOM_TEST_LINKER,
                                                   axiom::AotToolchainFlavor::system};
        axiom::run_aot_toolchain(assembly, system_object, system_linked, system_toolchain);
        require(read_file(system_object).starts_with("AXIOM_FAKE_OBJECT 1\n"),
                "system assembler argument path did not create an object");
        require(read_file(system_linked).find("kind=executable") != std::string::npos,
                "system linker argument path did not create executable output");

        expect_error(
            [&] {
                axiom::run_aot_toolchain(assembly, object, linked,
                                         {directory / "missing-assembler", AXIOM_TEST_LINKER,
                                          axiom::AotToolchainFlavor::placeholder});
            },
            "AOT assembler does not exist");
        expect_error(
            [&] {
                axiom::run_aot_toolchain(assembly, object, object, toolchain);
            },
            "must be different");

        const auto library_source = directory / "math.ax";
        const auto library_binary = directory / "math.axbin";
        const auto library_symbols = directory / "math.symbol";
        auto library_assembly = directory / "math";
        library_assembly.replace_extension(assembly_extension);
        auto library_object = directory / "math";
        library_object.replace_extension(object_extension);
        const auto library_linked = directory / "math.fake";
        {
            std::ofstream source(library_source, std::ios::binary | std::ios::trunc);
            source << "export\nfunc add:public int(left:int,right:int){return left+right;}\n";
        }
        const auto library = axiom::compile_library_file(library_source);
        axiom::bytecode::write_file(library.program, library_binary);
        {
            std::ofstream symbols(library_symbols, std::ios::binary | std::ios::trunc);
            symbols << library.symbols;
        }
        axiom::build_aot(library_binary, library_assembly, library_object, library_linked,
                         toolchain, true);
        const auto library_text = read_file(library_assembly);
        require(library_text.find("axiom_aot_library_entry") != std::string::npos,
                "library assembly entry is missing");
        require(library_text.find("axiom-export: _Faddiii=axiom_export_0") != std::string::npos,
                "native callable library export is missing");
        require(library_text.find("axiom_aot_load_library") == std::string::npos,
                "library assembly still depends on a missing runtime entry");
        require(library_text.find("export[0] _Faddiii") != std::string::npos,
                "library export metadata is missing");
        require(read_file(library_linked).find("kind=library") != std::string::npos,
                "placeholder linker did not receive library mode");

        auto system_library_object = directory / "math-system";
        system_library_object.replace_extension(object_extension);
        const auto system_library_linked = directory / "math-system.fake";
        axiom::run_aot_toolchain(library_assembly, system_library_object, system_library_linked,
                                 system_toolchain, true);
#if defined(_WIN32)
        if (syntax == axiom::AssemblySyntax::masm) {
            require(read_file(system_library_linked).find("kind=library") != std::string::npos,
                    "MSVC linker did not receive library mode");
        } else {
            require(fs::is_regular_file(system_library_linked),
                    "system linker did not create the native library output");
        }
#else
        require(fs::is_regular_file(system_library_linked),
                "system linker did not create the native library output");
#endif

        auto missing_symbol_binary = directory / "missing-symbol.axbin";
        axiom::bytecode::write_file(program, missing_symbol_binary);
        expect_error(
            [&] {
                axiom::generate_aot_file(missing_symbol_binary, library_assembly, true);
            },
            "requires symbol file");
        expect_error(
            [&] {
                axiom::generate_aot_file(binary, directory / "wrong.cpp", false);
            },
            "assembly output must use");

        fs::remove_all(directory);
        std::cout << "AOT assembly generation passed using " << syntax_name << '\n';
        return 0;
    } catch (const std::exception &error) {
        std::error_code ignored;
        fs::remove_all(directory, ignored);
        std::cerr << error.what() << '\n';
        return 1;
    }
}
