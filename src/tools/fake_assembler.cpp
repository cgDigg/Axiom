#include "axiom/cli.hpp"
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

std::string read_file(const std::filesystem::path &path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw std::runtime_error("cannot open assembly input: " + path.string());
    }
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

std::uint64_t fnv1a(std::string_view value) {
    std::uint64_t result = 14695981039346656037ull;
    for (const unsigned char byte : value) {
        result ^= byte;
        result *= 1099511628211ull;
    }
    return result;
}

void write_object(const std::filesystem::path &output, const std::filesystem::path &input,
                  std::string_view syntax, std::string_view source) {
    if (!output.parent_path().empty()) {
        std::filesystem::create_directories(output.parent_path());
    }
    std::ofstream stream(output, std::ios::binary | std::ios::trunc);
    if (!stream) {
        throw std::runtime_error("cannot create placeholder object: " + output.string());
    }
    stream << "AXIOM_FAKE_OBJECT 1\n"
           << "syntax=" << syntax << '\n'
           << "source=" << input.generic_string() << '\n'
           << "source_size=" << source.size() << '\n'
           << "source_fnv1a=" << fnv1a(source) << '\n';
    if (!stream) {
        throw std::runtime_error("cannot finish placeholder object: " + output.string());
    }
}

} // namespace

int main(int argc, char **argv) {
    try {
        bool silent{};
        std::filesystem::path input;
        std::filesystem::path output;
        std::string syntax;
        for (int index = 1; index < argc; ++index) {
            const std::string argument = argv[index];
            if (argument == "--version")
                return axiom::cli::print_version("axiom-as");
            if (argument == "--silent") {
                silent = true;
            } else if (argument == "-o") {
                if (++index >= argc) {
                    throw std::runtime_error("-o requires an object path");
                }
                output = argv[index];
            } else if (argument == "--syntax") {
                if (++index >= argc) {
                    throw std::runtime_error("--syntax requires masm or gas");
                }
                syntax = argv[index];
            } else if (argument == "/nologo" || argument == "/c" || argument == "--64") {
                continue;
            } else if (argument == "-arch") {
                if (++index >= argc) {
                    throw std::runtime_error("-arch requires a target architecture");
                }
            } else if (argument.starts_with("/Fo")) {
                output = argument.substr(3);
            } else if (input.empty()) {
                input = argument;
            } else {
                throw std::runtime_error("unexpected argument: " + argument);
            }
        }
        if (input.empty() || output.empty()) {
            throw std::runtime_error(
                "usage: axiom-as [--silent] [--version] <input> -o <object> [--syntax <masm|gas>] or MASM /Fo<object>");
        }
        const auto source = read_file(input);
        if (syntax.empty()) {
            if (source.starts_with("; axiom-aot-syntax: masm")) {
                syntax = "masm";
            } else if (source.starts_with("# axiom-aot-syntax: gas")) {
                syntax = "gas";
            }
        }
        if (syntax != "masm" && syntax != "gas") {
            throw std::runtime_error("unsupported placeholder assembly syntax: " + syntax);
        }
        const auto marker =
            syntax == "masm" ? "; axiom-aot-syntax: masm" : "# axiom-aot-syntax: gas";
        if (!source.starts_with(marker)) {
            throw std::runtime_error("assembly syntax marker does not match --syntax");
        }
        write_object(output, input, syntax, source);
        if (!silent)
            std::cout << "placeholder assembled " << input.string() << " -> " << output.string()
                      << '\n';
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "assembler error: " << error.what() << '\n';
        return 1;
    }
}
