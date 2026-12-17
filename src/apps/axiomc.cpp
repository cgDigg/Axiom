#include "axiom/cli.hpp"
#include "axiom/language.hpp"
#include "axiom/debug.hpp"
#include "axiom/assembler.hpp"
#include "axiom/library_paths.hpp"
#include "axiom/lto.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <regex>
#include <sstream>
#include <unordered_set>
#include <vector>

namespace {
std::string read_source(const std::filesystem::path &path) {
    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw axiom::SourceError("cannot open source file: " + path.string());
    return {std::istreambuf_iterator<char>(input), {}};
}

void write_source(const std::filesystem::path &path, const std::string &text) {
    if (!path.parent_path().empty())
        std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output)
        throw axiom::SourceError("cannot write text output file: " + path.string());
    output << text;
    if (!output)
        throw axiom::SourceError("cannot finish text output file: " + path.string());
}

std::string neutralize_linked_imports(std::string text,
                                      const std::unordered_set<std::string> &linked_names) {
    for (const auto &name : linked_names) {
        const std::regex declaration("(^|\\n)([ \\t]*)from[ \\t]+file[ \\t]+import[ \\t]+" + name +
                                         "[ \\t]*;",
                                     std::regex::ECMAScript);
        text =
            std::regex_replace(text, declaration, "$1$2// linked from file import " + name + ";");
    }
    return text;
}
} // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        std::cerr
            << "usage: axiomc <input.ax> [more.ax ...] [linked.axbin ...] [--library] [/asm|--asm] [-o output|output.ax|output.axbin] [-I directory|--library-path directory]\n"
               "       [--source-first|--header-first|--cheader-first|--symbol-first] [--nosymbol] [--lto] [--silent] [--version]\n";
        return 2;
    }
    std::filesystem::path diagnostic_input;
    try {
        std::vector<std::filesystem::path> inputs;
        std::filesystem::path requested_output;
        std::vector<std::filesystem::path> libraries;
        bool library_mode{};
        bool emit_assembly{};
        bool no_symbol{};
        bool silent{};
        bool lto{};
        using Priority = axiom::ImportPriority;
        auto priority = Priority::default_order;
        const auto set_priority = [&](Priority selected) {
            if (priority != Priority::default_order && priority != selected)
                throw axiom::SourceError("import priority options are mutually exclusive");
            priority = selected;
        };
        auto executable = axiom::detail::executable_path();
        if (executable.empty())
            executable = std::filesystem::absolute(argv[0]);
        libraries.push_back((executable.parent_path() / "std").lexically_normal());
        libraries.push_back(executable.parent_path().lexically_normal());
        for (int index = 1; index < argc; ++index) {
            std::string argument = argv[index];
            if (argument == "--version")
                return axiom::cli::print_version("axiomc");
            if (argument == "--silent")
                silent = true;
            else if (argument == "--library")
                library_mode = true;
            else if (argument == "--lto")
                lto = true;
            else if (argument == "--nosymbol")
                no_symbol = true;
            else if (argument == "--source-first")
                set_priority(Priority::source);
            else if (argument == "--header-first")
                set_priority(Priority::header);
            else if (argument == "--cheader-first")
                set_priority(Priority::c_header);
            else if (argument == "--symbol-first")
                set_priority(Priority::symbol);
            else if (argument == "/asm" || argument == "--asm")
                emit_assembly = true;
            else if (argument == "-o") {
                if (++index >= argc)
                    throw axiom::SourceError("-o requires a path");
                requested_output = argv[index];
            } else if (argument == "-I" || argument == "--library-path") {
                if (++index >= argc)
                    throw axiom::SourceError(argument + " requires a directory");
                libraries.emplace_back(argv[index]);
            } else
                inputs.emplace_back(argument);
        }
        std::ostringstream quiet_output;
        std::ostream &status = silent ? quiet_output : std::cout;
        if (inputs.empty())
            throw axiom::SourceError("missing input source file");
        if (no_symbol && library_mode)
            throw axiom::SourceError(
                "--nosymbol requires an executable; libraries need exported function names");
        std::vector<std::filesystem::path> binaries;
        {
            std::vector<std::filesystem::path> sources;
            for (const auto &input : inputs) {
                if (input.extension() == ".axbin")
                    binaries.push_back(std::filesystem::absolute(input).lexically_normal());
                else if (input.extension() == ".ax")
                    sources.push_back(input);
                else
                    throw axiom::SourceError(
                        "Axiom inputs must use the .ax or .axbin extension: " + input.string());
            }
            inputs = std::move(sources);
        }
        if (inputs.empty() && binaries.empty())
            throw axiom::SourceError("missing input source file");
        if (!binaries.empty() && library_mode)
            throw axiom::SourceError("linking .axbin inputs requires an executable, not --library");
        for (const auto &binary : binaries) {
            auto linked = axiom::bytecode::read_file(binary);
            if ((linked.flags & axiom::bytecode::stripped_symbols_flag) && !no_symbol)
                throw axiom::SourceError("linked AXBIN has no function symbols; recompile it with "
                                         "symbols or pass --nosymbol: " +
                                         binary.string());
            libraries.push_back(binary.parent_path());
        }
        if (inputs.empty()) {
            // Pure AXBIN linking: the first binary is the program, the rest are linked into it.
            auto linked = binaries.front();
            auto program = axiom::bytecode::read_file(linked);
            if ((program.flags & axiom::bytecode::stripped_symbols_flag) && binaries.size() > 1)
                throw axiom::SourceError(
                    "main AXBIN has no function symbols and cannot link other binaries: " +
                    linked.string());
            auto output = requested_output.empty() ? std::filesystem::path("linked.axbin")
                                                   : requested_output;
            if (output.extension() != ".axbin")
                throw axiom::SourceError("Axiom bytecode output must use the .axbin extension");
            std::error_code ignored;
            for (const auto &binary : binaries)
                if (std::filesystem::equivalent(binary, output, ignored))
                    throw axiom::SourceError("output would overwrite an input AXBIN: " +
                                             output.string());
            auto debug = linked;
            debug.replace_extension(".axdb");
            if (std::filesystem::is_regular_file(debug)) {
                try {
                    for (auto &record : axiom::read_debug_file(program, debug))
                        program.debug_records.push_back(std::move(record));
                } catch (const std::exception &) {
                }
            }
            if (binaries.size() > 1) {
                axiom::LtoOptions options;
                options.library_paths = libraries;
                options.linked_modules.assign(binaries.begin() + 1, binaries.end());
                options.prune = lto;
                options.allow_anonymous_modules = no_symbol;
                program = axiom::link_time_optimize(std::move(program), linked.parent_path(),
                                                    options);
            } else if (lto) {
                axiom::LtoOptions options;
                options.library_paths = libraries;
                program = axiom::link_time_optimize(std::move(program), linked.parent_path(),
                                                    options);
            }
            auto debug_records = program.debug_records;
            if (no_symbol) {
                for (std::uint32_t index = 0; index < program.functions.size(); ++index) {
                    const auto &function = program.functions[index];
                    debug_records.push_back({"", function.symbol, "@function " + function.name,
                                             index, 0, function.code_offset,
                                             function.code_offset + function.code_count});
                }
                axiom::bytecode::strip_function_symbols(program);
            }
            axiom::bytecode::write_file(program, output);
            axiom::write_debug_file(program, output, no_symbol ? &debug_records : nullptr);
            if (emit_assembly) {
                auto assembly = output;
                assembly.replace_extension(".axasm");
                write_source(assembly, axiom::bytecode::format_assembly(program));
            }
            status << "generated " << output.string() << '\n';
            return 0;
        }
        std::filesystem::path source = inputs.front(), output = requested_output;
        if (inputs.size() > 1) {
            std::filesystem::path combined;
            if (output.empty()) {
                combined = "output.ax";
                output = "output.axbin";
            } else if (output.extension() == ".ax") {
                combined = output;
                output.replace_extension(".axbin");
            } else if (output.extension() == ".axbin") {
                combined = output;
                combined.replace_extension(".ax");
            } else if (output.extension().empty()) {
                combined = output;
                combined.replace_extension(".ax");
                output.replace_extension(".axbin");
            } else
                throw axiom::SourceError(
                    "multi-source -o must name a base, .ax source, or .axbin output");
            std::unordered_set<std::string> linked_names;
            for (const auto &input : inputs)
                linked_names.insert(input.stem().string());
            std::ostringstream merged;
            for (std::size_t index = 0; index < inputs.size(); ++index) {
                if (index)
                    merged << "\n// ---- linked source: " << inputs[index].filename().string()
                           << " ----\n";
                merged << neutralize_linked_imports(read_source(inputs[index]), linked_names)
                       << '\n';
            }
            write_source(combined, merged.str());
            source = combined;
            status << "generated combined source " << combined.string() << '\n';
        } else {
            if (output.empty())
                output = source, output.replace_extension(".axbin");
            if (output.extension() != ".axbin")
                throw axiom::SourceError("Axiom bytecode output must use the .axbin extension");
        }
        diagnostic_input = source;
        const auto write_assembly = [&](const axiom::bytecode::Program &program) {
            if (!emit_assembly)
                return;
            auto assembly = output;
            assembly.replace_extension(".axasm");
            write_source(assembly, axiom::bytecode::format_assembly(program));
            status << "generated bytecode assembly " << assembly.string() << '\n';
        };
        std::vector<axiom::SourceWarning> warnings;
        if (library_mode) {
            auto artifacts =
                axiom::compile_library_file(source, libraries, &warnings, priority, lto);
            axiom::bytecode::write_file(artifacts.program, output);
            axiom::write_debug_file(artifacts.program, output);
            write_assembly(artifacts.program);
            auto symbol_path = output;
            symbol_path.replace_extension(".symbol");
            std::ofstream symbols(symbol_path, std::ios::binary | std::ios::trunc);
            if (!symbols)
                throw axiom::SourceError("cannot write symbol file: " + symbol_path.string());
            symbols << artifacts.symbols;
            if (!symbols)
                throw axiom::SourceError("cannot finish symbol file: " + symbol_path.string());
            status << "generated " << output.string() << " and " << symbol_path.string() << '\n';
        } else {
            auto program = axiom::compile_file(source, libraries, &warnings, priority, lto);
            if (!binaries.empty()) {
                axiom::LtoOptions options;
                options.library_paths = libraries;
                options.linked_modules = binaries;
                options.prune = lto;
                options.allow_anonymous_modules = no_symbol;
                program = axiom::link_time_optimize(
                    std::move(program), std::filesystem::absolute(source).parent_path(), options);
                status << "linked " << binaries.size() << " axbin input(s)\n";
            }
            auto debug_records = program.debug_records;
            if (no_symbol) {
                for (std::uint32_t index = 0; index < program.functions.size(); ++index) {
                    const auto &function = program.functions[index];
                    debug_records.push_back({"", function.symbol, "@function " + function.name,
                                             index, 0, function.code_offset,
                                             function.code_offset + function.code_count});
                }
                axiom::bytecode::strip_function_symbols(program);
            }
            axiom::bytecode::write_file(program, output);
            axiom::write_debug_file(program, output, no_symbol ? &debug_records : nullptr);
            write_assembly(program);
            status << "generated " << output.string() << '\n';
        }
        for (const auto &warning : warnings) {
            const auto path = warning.path.empty() ? source : std::filesystem::path(warning.path);
            std::cerr << axiom::format_source_warning(read_source(path), warning, path.string())
                      << '\n';
        }
        return 0;
    } catch (const axiom::SourceError &e) {
        if (e.has_location() && !diagnostic_input.empty()) {
            auto text = read_source(diagnostic_input);
            std::cerr << axiom::format_source_diagnostic(text, e, diagnostic_input.string())
                      << '\n';
        } else
            std::cerr << "compile error: " << e.what() << '\n';
        return 1;
    } catch (const std::exception &e) {
        std::cerr << "compile error: " << e.what() << '\n';
        return 1;
    }
}
