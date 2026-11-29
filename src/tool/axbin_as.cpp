#include "axiom/cli.hpp"
#include "axiom/assembler.hpp"
#include "axiom/language.hpp"
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <set>
#include <sstream>
#include <cctype>

namespace {
struct AssemblySource {
    std::string text;
    std::map<std::size_t, std::vector<std::string>> signatures;
    std::set<std::size_t> exports;
};

AssemblySource prepare_source(const std::string &source, bool library) {
    AssemblySource result;
    std::vector<std::pair<std::string, std::string>> functions;
    std::vector<std::uint32_t> offsets;
    std::uint32_t pc{};
    std::set<std::size_t> bodies;
    std::istringstream input(source);
    bool code{};
    std::string line;
    while (std::getline(input, line)) {
        std::istringstream row(line);
        std::string token;
        row >> token;
        if (token == ".function") {
            std::string name, symbol;
            if (!(row >> std::quoted(name) >> std::quoted(symbol)))
                throw std::runtime_error("invalid .function declaration");
            functions.emplace_back(name, symbol);
            std::uint32_t ignored{}, offset{};
            if (!(row >> ignored >> ignored >> ignored >> ignored >> offset))
                throw std::runtime_error("invalid .function metadata");
            offsets.push_back(offset);
        } else if (token == ".signature") {
            if (code || functions.empty())
                throw std::runtime_error(".signature must follow .function metadata");
            std::vector<std::string> types;
            row >> std::ws;
            while (row.peek() != EOF && row.peek() != '#') {
                if (row.peek() != '"')
                    throw std::runtime_error(".signature types must be quoted");
                std::string type;
                if (!(row >> std::quoted(type)) || type.empty())
                    throw std::runtime_error("invalid .signature type");
                types.push_back(std::move(type));
                row >> std::ws;
            }
            if (types.empty() || !result.signatures.emplace(functions.size() - 1, types).second)
                throw std::runtime_error("empty or duplicate .signature");
            result.text += '\n';
            continue;
        } else if (token == ".code") {
            code = true;
        } else if (token == "func" || token == "public") {
            const bool exported = token == "public";
            if (!code || (exported && (!(row >> token) || token != "func")))
                throw std::runtime_error("expected public func name: inside .code");
            std::string name, trailing;
            if (!(row >> name) || !name.ends_with(':') ||
                ((row >> trailing) && !trailing.starts_with('#')))
                throw std::runtime_error("expected func name: on its own line");
            name.pop_back();
            std::vector<std::size_t> matches;
            for (std::size_t index = 0; index < functions.size(); ++index) {
                auto readable = functions[index].first;
                for (auto &character : readable)
                    if (!std::isalnum(static_cast<unsigned char>(character)) && character != '_')
                        character = '_';
                if (functions[index].first == name || functions[index].second == name ||
                    readable + "_overload_" + std::to_string(index) == name)
                    matches.push_back(index);
            }
            if (matches.size() != 1 || !bodies.insert(matches.front()).second)
                throw std::runtime_error("unknown, ambiguous or duplicate function body: " + name);
            if (pc != offsets.at(matches.front()))
                throw std::runtime_error("function body does not start at .function code_offset: " +
                                         name);
            if (exported) {
                if (!library)
                    throw std::runtime_error("public func requires --lib");
                result.exports.insert(matches.front());
            }
            result.text += "func " + name + ":\n";
            continue;
        }
        if (code && !token.empty() && token != ".code" && !token.starts_with('#')) {
            if (token.ends_with(':'))
                row >> token;
            if (!token.ends_with(':') && !token.starts_with('#'))
                ++pc;
        }
        result.text += line + '\n';
    }
    if (library && !code)
        throw std::runtime_error("--lib requires complete .axasm metadata");
    return result;
}
} // namespace

int main(int argc, char **argv) {
    try {
        std::filesystem::path input_path, output_path;
        bool library{};
        for (int index = 1; index < argc; ++index) {
            const std::string_view argument(argv[index]);
            if (argument == "--version")
                return axiom::cli::print_version("axbin-as");
            if (argument == "--silent")
                continue;
            else if (argument == "--lib")
                library = true;
            else if (argument == "-o" && index + 1 < argc)
                output_path = argv[++index];
            else if (!argument.starts_with('-') && input_path.empty())
                input_path = argv[index];
            else
                throw std::runtime_error(
                    "usage: axbin-as [--silent] [--version] [--lib] input.axasm -o output.axbin");
        }
        if (input_path.empty() || output_path.empty())
            throw std::runtime_error(
                "usage: axbin-as [--silent] [--version] [--lib] input.axasm -o output.axbin");
        auto symbols_path = output_path;
        symbols_path.replace_extension(".symbol");
        const auto input_absolute = std::filesystem::absolute(input_path).lexically_normal();
        if (input_absolute == std::filesystem::absolute(output_path).lexically_normal() ||
            (library &&
             (input_absolute == std::filesystem::absolute(symbols_path).lexically_normal() ||
              symbols_path == output_path)))
            throw std::runtime_error("input, bytecode and symbol paths must be different");
        std::ifstream input(input_path, std::ios::binary);
        if (!input)
            throw std::runtime_error("cannot open assembly source");
        const std::string source{std::istreambuf_iterator<char>(input),
                                 std::istreambuf_iterator<char>()};
        std::map<std::string, axiom::bytecode::AssemblyLocal> locals;
        for (std::uint32_t slot = 0; slot < 16; ++slot)
            locals.emplace(std::to_string(slot), axiom::bytecode::AssemblyLocal{slot});
        const auto first = source.find_first_not_of(" \t\r\n");
        if (first == std::string::npos ||
            !std::string_view(source).substr(first).starts_with(".axasm")) {
            const auto checked = axiom::bytecode::assemble_block(source, locals, false);
            for (const auto &diagnostic : checked.diagnostics)
                std::cerr << input_path.string() << ": warning: " << diagnostic << '\n';
        }
        const auto prepared = prepare_source(source, library);
        const auto program = axiom::bytecode::assemble_program(prepared.text);
        std::string symbols;
        for (const auto &[index, signature] : prepared.signatures)
            (void)axiom::assembly_function_symbol(program.functions.at(index), signature);
        if (library) {
            for (const auto index : prepared.exports) {
                const auto &function = program.functions.at(index);
                if (function.flags || function.code_count == 0)
                    throw std::runtime_error("only defined free functions can be exported");
                auto signature = prepared.signatures.find(index);
                std::vector<std::string> inferred;
                if (signature == prepared.signatures.end()) {
                    const std::map<std::uint32_t, std::string> builtins{{0, "int"},  {1, "float"},
                                                                        {2, "bool"}, {3, "str"},
                                                                        {4, "byte"}, {7, "void"}};
                    const auto type = builtins.find(function.return_type);
                    if (function.parameter_count || type == builtins.end())
                        throw std::runtime_error("export requires .signature: " + function.name);
                    inferred.push_back(type->second);
                }
                symbols += axiom::assembly_function_symbol(
                    function,
                    signature == prepared.signatures.end() ? inferred : signature->second);
            }
        }
        axiom::bytecode::write_file(program, output_path);
        if (library) {
            std::ofstream output(symbols_path, std::ios::binary | std::ios::trunc);
            output << symbols;
            if (!output)
                throw std::runtime_error("cannot write symbol file: " + symbols_path.string());
        }
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "assembly error: " << error.what() << '\n';
        return 1;
    }
}
