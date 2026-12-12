#include "axiom/cli.hpp"
#include "axiom/language.hpp"
#include "axiom/jit.hpp"
#include "axiom/library_paths.hpp"
#include <iostream>
#include <limits>
#include <unordered_set>
#include <algorithm>

namespace {
bool complete_input(const std::string &source) {
    std::vector<axiom::Token> tokens;
    try {
        tokens = axiom::Lexer(source).scan();
    } catch (const axiom::SourceError &error) {
        // Let incomplete literals span input lines; report other lexical errors now.
        return error.message().find("unterminated") == std::string::npos;
    }
    int braces = 0, parentheses = 0, brackets = 0;
    std::string last;
    for (const auto &token : tokens) {
        if (token.kind == axiom::TokenKind::end)
            continue;
        last = token.text;
        if (token.kind != axiom::TokenKind::symbol)
            continue;
        if (token.text == "{")
            ++braces;
        if (token.text == "}")
            --braces;
        if (token.text == "(")
            ++parentheses;
        if (token.text == ")")
            --parentheses;
        if (token.text == "[")
            ++brackets;
        if (token.text == "]")
            --brackets;
    }
    return last.empty() ||
           (braces <= 0 && parentheses <= 0 && brackets <= 0 && (last == ";" || last == "}"));
}

int repl(bool silent) {
    using namespace axiom;
    const auto executable = detail::executable_path();
    const std::vector<std::filesystem::path> libraries = {executable.parent_path() / "std",
                                                          executable.parent_path(),
                                                          std::filesystem::current_path()};
    const std::string prelude = "import std;\nfunc __axiom_repl_boundary:int(){return 0;}\n"
                                "func __axiom_repl_keep:void(a:auto){return;}\n";
    std::string definitions = prelude;
    std::string body, pending, line;
    std::vector<Value> saved;
    std::vector<std::string> saved_symbols;
    if (!silent)
        std::cout << "Axiom source REPL. :quit, :reset, :help\n";
    while (true) {
        if (!silent)
            std::cout << (pending.empty() ? ">>> " : "... ") << std::flush;
        if (!std::getline(std::cin, line))
            break;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (pending.empty() && line == ":quit")
            return 0;
        if (line == ":cancel") {
            pending.clear();
            continue;
        }
        if (pending.empty() && line == ":help") {
            std::cout << "Enter declarations or statements ending in ; or a complete block.\n"
                         ":reset clears the session; :quit exits. Statements run once.\n";
            continue;
        }
        if (pending.empty() && line == ":reset") {
            definitions = prelude;
            body.clear();
            saved.clear();
            saved_symbols.clear();
            continue;
        }
        pending += line + '\n';
        if (!complete_input(pending))
            continue;
        std::string source = pending;
        try {
            const auto tokens = Lexer(pending).scan();
            if (tokens.empty() || tokens.front().kind == TokenKind::end) {
                pending.clear();
                continue;
            }
            const auto &first = tokens.front().text;
            const bool declaration =
                first == "func" || first == "class" || first == "model" || first == "namespace" ||
                first == "enum" || first == "rmtype" ||
                (first == "import" && (tokens.size() < 2 || tokens[1].text != "(")) ||
                first == "from" || first == "dimport" ||
                (first == "@" && std::any_of(tokens.begin(), tokens.end(), [](const auto &t) {
                     return t.text == "func";
                 }));
            if (!declaration && std::any_of(tokens.begin(), tokens.end(), [](const auto &t) {
                    return t.kind == TokenKind::identifier && t.text == "return";
                }))
                throw std::runtime_error(
                    "return belongs inside a declared function in --code mode");
            const auto next_definitions = definitions + (declaration ? pending : "");
            const auto next_body =
                body + "\n__axiom_repl_boundary();\n" + (declaration ? "" : pending);
            source = next_definitions + "\nfunc main:int(){\n" + next_body + "\nreturn 0;}\n";
            // Keep session declarations live even before a later input first reads them.
            // Ordinary compilation correctly removes unused local declarations.
            auto parsed = Parser(Lexer(source).scan()).parse();
            std::string keep;
            for (const auto &function : parsed.functions)
                if (function.name == "main")
                    for (const auto &statement : function.body)
                        if (const auto *variable =
                                dynamic_cast<const VariableStmt *>(statement.get()))
                            keep += "\n__axiom_repl_keep(" + variable->name + ");";
            source =
                next_definitions + "\nfunc main:int(){\n" + next_body + keep + "\nreturn 0;}\n";
            std::vector<SourceWarning> warnings;
            auto program =
                compile_source_at(source, std::filesystem::current_path() / "__axiom_repl__.ax",
                                  libraries, &warnings);
            for (const auto &warning : warnings)
                std::cerr << "warning: " << warning.message << '\n';
            std::uint32_t main_index = 0, boundary_index = 0;
            std::vector<std::string> symbols;
            for (std::uint32_t n = 0; n < program.functions.size(); ++n) {
                symbols.push_back(program.functions[n].symbol);
                if (program.functions[n].name == "main")
                    main_index = n;
                if (program.functions[n].name == "__axiom_repl_boundary")
                    boundary_index = n;
            }
            // Function indices can move when newly entered classes/imports add methods.
            std::unordered_set<const void *> visited;
            std::function<void(Value &)> relocate = [&](Value &value) {
                if (auto *function = std::get_if<FunctionValue>(&value)) {
                    const auto &symbol = saved_symbols.at(function->index);
                    const auto found = std::find(symbols.begin(), symbols.end(), symbol);
                    if (found == symbols.end())
                        throw std::runtime_error("REPL lost a retained function: " + symbol);
                    function->index = static_cast<std::uint32_t>(found - symbols.begin());
                } else if (auto *array = std::get_if<std::shared_ptr<ArrayValue>>(&value)) {
                    if (*array && visited.insert(array->get()).second)
                        for (auto &element : (*array)->elements)
                            relocate(element);
                } else if (auto *object = std::get_if<std::shared_ptr<ObjectValue>>(&value)) {
                    if (*object && visited.insert(object->get()).second)
                        for (auto &member : (*object)->members)
                            relocate(member);
                }
            };
            for (auto &value : saved)
                relocate(value);
            saved_symbols = std::move(symbols);
            const auto &main = program.functions.at(main_index);
            auto start = main.code_offset;
            for (auto pc = main.code_offset; pc < main.code_offset + main.code_count; ++pc)
                if (program.code[pc].opcode == bytecode::OpCode::call &&
                    program.code[pc].a == boundary_index)
                    start = pc;
            auto snapshot = saved;
            bool entered = false;
            VirtualMachine machine(program, std::filesystem::current_path());
            VirtualMachine::ExecutionHooks hooks;
            hooks.region = [&](std::uint32_t fi, std::uint32_t &pc, std::vector<Value> &locals,
                               std::vector<Value> &) {
                if (fi != main_index)
                    return;
                if (!entered) {
                    std::copy_n(saved.begin(), std::min(saved.size(), locals.size()),
                                locals.begin());
                    pc = start;
                    entered = true;
                }
                snapshot = locals;
            };
            machine.set_execution_hooks(std::move(hooks));
            definitions = next_definitions;
            body = next_body;
            try {
                (void)machine.call("main");
            } catch (...) {
                saved = std::move(snapshot);
                throw;
            }
            saved = std::move(snapshot);
        } catch (const SourceError &error) {
            std::cerr << format_source_diagnostic(source, error, "<repl>") << '\n';
        } catch (const std::exception &error) {
            std::cerr << "REPL error: " << error.what() << '\n';
        }
        pending.clear();
    }
    if (!pending.empty()) {
        std::cerr << "REPL error: incomplete input at end of stream\n";
        return 1;
    }
    return 0;
}
} // namespace

int main(int argc, char **argv) {
    try {
        bool jit_only = false, vm_only = false, literal = false, code = false, silent = false;
        std::filesystem::path path;
        std::vector<std::string> arguments;
        for (int n = 1; n < argc; ++n) {
            const std::string arg = argv[n];
            if (!path.empty()) {
                arguments.push_back(arg);
                continue;
            }
            if (!literal && arg == "--version")
                return axiom::cli::print_version("axiom");
            if (!literal && arg == "--silent") {
                silent = true;
                continue;
            }
            if (!literal && arg == "--code") {
                code = true;
                continue;
            }
            if (!literal && arg == "--") {
                literal = true;
                continue;
            }
            if (!literal && (arg == "--jit-only" || arg == "--just-jit")) {
                jit_only = true;
                continue;
            }
            if (!literal && arg == "--vm") {
                vm_only = true;
                continue;
            }
            if (!literal && arg.starts_with("--"))
                throw std::runtime_error("unknown runtime option: " + arg +
                                         "; runtime options must precede the input file");
            path = arg;
        }
        if (jit_only && vm_only)
            throw std::runtime_error("--vm and --jit-only are mutually exclusive");
        if (code) {
            if (!path.empty() || jit_only)
                throw std::runtime_error(
                    "--code cannot be combined with an input file or --jit-only");
            return repl(silent);
        }
        if (path.empty()) {
            std::cerr
                << "usage: axiom [--silent] [--version] [--vm|--jit-only|--just-jit] input.axbin [arguments...]\n       axiom [--silent] --code\n";
            return 2;
        }
        if (path.extension() != ".axbin")
            throw std::runtime_error("Axiom requires an .axbin input file");
        auto program = axiom::bytecode::read_file(path);
        const auto directory = std::filesystem::absolute(path).parent_path();
        auto value =
            vm_only ? axiom::VirtualMachine(std::move(program), directory, std::move(arguments))
                          .call("main")
                    : axiom::ExecutionEngine(std::move(program), directory, std::move(arguments),
                                             jit_only)
                          .call("main");
        if (std::holds_alternative<std::monostate>(value))
            return 0;
        if (auto *code = std::get_if<std::int64_t>(&value)) {
            if (*code < std::numeric_limits<int>::min() || *code > std::numeric_limits<int>::max())
                throw std::runtime_error("main exit value is outside the process exit-code range");
            return static_cast<int>(*code);
        }
        throw std::runtime_error("main must return int, byte, or void");
    } catch (const std::exception &error) {
        std::cerr << "runtime error: " << error.what() << '\n';
        return 1;
    }
}
