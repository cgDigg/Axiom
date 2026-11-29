#include "axiom/cli.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

std::string read_file(const std::filesystem::path &path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw std::runtime_error("cannot open object input: " + path.string());
    }
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void write_linked_output(const std::filesystem::path &output, const std::filesystem::path &input,
                         std::string_view kind, std::string_view object) {
    if (!output.parent_path().empty()) {
        std::filesystem::create_directories(output.parent_path());
    }
    std::ofstream stream(output, std::ios::binary | std::ios::trunc);
    if (!stream) {
        throw std::runtime_error("cannot create placeholder linked output: " + output.string());
    }
    stream << "AXIOM_FAKE_LINKED 1\n"
           << "kind=" << kind << '\n'
           << "object=" << input.generic_string() << '\n'
           << "object_size=" << object.size() << '\n';
    if (!stream) {
        throw std::runtime_error("cannot finish placeholder linked output: " + output.string());
    }
}

} // namespace

int main(int argc, char **argv) {
    try {
        bool silent{};
        std::filesystem::path input;
        std::filesystem::path output;
        std::string kind;
        for (int index = 1; index < argc; ++index) {
            const std::string argument = argv[index];
            if (argument == "--version")
                return axiom::cli::print_version("axiom-ld");
            if (argument == "--silent") {
                silent = true;
            } else if (argument == "-o") {
                if (++index >= argc) {
                    throw std::runtime_error("-o requires an output path");
                }
                output = argv[index];
            } else if (argument == "--kind") {
                if (++index >= argc) {
                    throw std::runtime_error("--kind requires executable or library");
                }
                kind = argv[index];
            } else if (argument == "/NOLOGO" || argument == "/NOENTRY" ||
                       argument == "/NODEFAULTLIB" || argument == "/SUBSYSTEM:CONSOLE" ||
                       argument == "/ENTRY:axiom_aot_entry" || argument == "--export-all-symbols" ||
                       argument == "-lkernel32" || argument.starts_with("-L") ||
                       argument.ends_with(".lib") || argument.ends_with(".Lib") ||
                       argument.starts_with("/EXPORT:")) {
                continue;
            } else if (argument == "--entry" || argument == "--subsystem" || argument == "-e" ||
                       argument == "-arch") {
                if (++index >= argc) {
                    throw std::runtime_error(argument + " requires a value");
                }
            } else if (argument == "-platform_version") {
                index += 3;
                if (index >= argc) {
                    throw std::runtime_error(
                        "-platform_version requires platform, minimum and SDK versions");
                }
            } else if (argument == "/DLL" || argument == "--dll" || argument == "-shared" ||
                       argument == "-dylib") {
                kind = "library";
            } else if (argument.starts_with("/OUT:")) {
                output = argument.substr(5);
            } else if (input.empty()) {
                input = argument;
            } else {
                throw std::runtime_error("unexpected argument: " + argument);
            }
        }
        if (input.empty() || output.empty()) {
            throw std::runtime_error(
                "usage: axiom-ld [--silent] [--version] <object> -o <output> --kind <executable|library>");
        }
        if (kind.empty()) {
            kind = "executable";
        }
        if (kind != "executable" && kind != "library") {
            throw std::runtime_error("unsupported placeholder output kind: " + kind);
        }
        const auto object = read_file(input);
        if (!object.starts_with("AXIOM_FAKE_OBJECT 1\n")) {
            throw std::runtime_error("input was not produced by the placeholder assembler");
        }
        write_linked_output(output, input, kind, object);
        if (!silent)
            std::cout << "placeholder linked " << input.string() << " -> " << output.string()
                      << '\n';
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "linker error: " << error.what() << '\n';
        return 1;
    }
}
