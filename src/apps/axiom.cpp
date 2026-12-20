#include "axiom/cli.hpp"
#include "axiom/language.hpp"
#include "axiom/jit.hpp"
#include "axiom/jit_profile.hpp"
#include "axiom/library_paths.hpp"
#include "axiom/value_display.hpp"
#include <iostream>
#include <limits>
#include <unordered_set>
#include <algorithm>
#include <iomanip>
#include <sstream>
#include <set>
#include <map>
#include <tuple>

namespace {
std::string show_value(const axiom::bytecode::Program &program, const axiom::Value &value) {
    axiom::display::Options options;
    options.empty_text = "None";
    options.max_depth = 6;
    return axiom::display::to_string(program, value, options);
}

std::string describe_type(const axiom::Type &type, const axiom::ModuleAst &module) {
    using namespace axiom;
    std::set<std::string> members;
    if (type == Type::string)
        members = {"init(str|int)", "size()",  "upper()",    "lower()",
                   "cut(str)",      "bytes()", "index(int)", "[]"};
    else if (type.is_handle())
        members = {"* (dereference)", "free() (owner only)", "point(value) (owner only)"};
    else if (type.is_array())
        members = type.is_list()
                      ? std::set<std::string>{"size()", "new(value)", "delete(int)", "[]"}
                      : std::set<std::string>{"size()", "[]"};
    else if (type.is_nullable())
        members = {"has_value", "value"};
    else if (type.is_fhandle())
        members = {"call(arguments...)"};
    else if (type.is_container())
        members = {"type"};
    std::set<std::string> seen;
    auto name = type.name;
    while (!name.empty() && seen.insert(name).second) {
        const auto found =
            std::find_if(module.spaces.begin(), module.spaces.end(), [&](const auto &space) {
                return space.name == name;
            });
        if (found == module.spaces.end())
            break;
        for (const auto &member : found->members)
            if (member.visibility == Visibility::public_access)
                members.insert(member.name + ": " + member.type.display());
        for (const auto &method : found->methods) {
            if (method.visibility != Visibility::public_access &&
                method.visibility != Visibility::override_access)
                continue;
            std::string signature = method.name + '(';
            for (std::size_t n = 0; n < method.parameters.size(); ++n) {
                if (n)
                    signature += ", ";
                signature += method.parameters[n].type.display();
            }
            members.insert(signature + ") -> " + method.result.display());
        }
        name = found->base_name;
    }
    std::string output = "type: " + type.display() + "\nmembers:";
    if (members.empty())
        output += " (none)";
    for (const auto &member : members)
        output += "\n  " + member;
    return output;
}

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

int repl(bool silent, bool vm_only) {
    using namespace axiom;
    const auto executable = detail::executable_path();
    const std::vector<std::filesystem::path> libraries = {executable.parent_path() / "std",
                                                          executable.parent_path(),
                                                          std::filesystem::current_path()};
    const std::string prelude = "import std;\nfunc __axiom_repl_boundary:int(){return 0;}\n"
                                "func __axiom_repl_keep:void(a:auto){return;}\n"
                                "func __axiom_repl_dir:void(){return;}\n"
                                "func __axiom_repl_dir:void(a:auto){return;}\n";
    std::string definitions = prelude;
    std::string body, pending, line;
    std::vector<Value> saved;
    std::vector<std::string> saved_symbols;
    const auto virtual_source = std::filesystem::current_path() / "__axiom_repl__.ax";
    // Definition lines remain stable. The synthetic main body moves whenever
    // a declaration is appended, so use body-relative positions for its warnings.
    std::set<std::tuple<std::string, bool, std::uint32_t, std::uint32_t, std::string>>
        reported_warnings;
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
            reported_warnings.clear();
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
            if (first == "dir" && tokens.size() > 1 && tokens[1].text == "(") {
                std::size_t offset = 0;
                for (std::uint32_t n = 1; n < tokens[0].line; ++n)
                    offset = pending.find('\n', offset) + 1;
                offset += tokens[0].column - 1;
                pending.replace(offset, 3, "__axiom_repl_dir");
            }
            const bool declaration =
                first == "using" || first == "func" || first == "class" || first == "model" || first == "namespace" ||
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
            const auto prefix = next_definitions + "\n@debug func main:int(){\n";
            const auto previous = prefix + body + "\n__axiom_repl_boundary();\n";
            const auto first_line =
                static_cast<std::uint32_t>(std::count(previous.begin(), previous.end(), '\n') + 1);
            source = prefix + next_body + "\nreturn 0;}\n";
            // Keep session declarations live even before a later input first reads them.
            // Ordinary compilation correctly removes unused local declarations.
            auto parsed = Parser(Lexer(source).scan()).parse();
            std::string keep;
            std::set<std::pair<std::uint32_t, std::uint32_t>> expressions;
            for (const auto &function : parsed.functions)
                if (function.name == "main")
                    for (const auto &statement : function.body)
                        if (const auto *variable =
                                dynamic_cast<const VariableStmt *>(statement.get()))
                            keep += "\n__axiom_repl_keep(" + variable->name + ");";
                        else if (dynamic_cast<const ExprStmt *>(statement.get()) &&
                                 statement->line >= first_line)
                            expressions.emplace(statement->line, statement->column);
            source = prefix + next_body + keep + "\nreturn 0;}\n";
            std::vector<SourceWarning> warnings;
            std::string directory;
            std::map<std::string, std::string> type_information;
            auto inspect = [&](const ModuleAst &module) {
                std::set<std::string> entries;
                for (const auto &function : module.functions) {
                    if (function.name == "main") {
                        for (const auto &statement : function.body) {
                            if (const auto *variable =
                                    dynamic_cast<const VariableStmt *>(statement.get()))
                                entries.insert(variable->name + ": " + variable->type.display());
                            if (const auto *expression =
                                    dynamic_cast<const ExprStmt *>(statement.get()))
                                if (const auto *call =
                                        dynamic_cast<const CallExpr *>(expression->value.get());
                                    call && call->name == "__axiom_repl_dir" &&
                                    call->arguments.size() == 1)
                                    type_information[call->resolved_symbol] =
                                        describe_type(call->arguments[0]->inferred, module);
                        }
                    } else if (function.origin == "__root" &&
                               !function.name.starts_with("__axiom_repl_") &&
                               !function.generic_binding) {
                        std::string signature = "func " + function.name + '(';
                        for (std::size_t n = 0; n < function.parameters.size(); ++n) {
                            if (n)
                                signature += ", ";
                            signature += function.parameters[n].name + ": " +
                                         function.parameters[n].type.display();
                        }
                        entries.insert(signature + ") -> " + function.result.display());
                    }
                }
                for (const auto &space : parsed.spaces)
                    entries.insert(std::string(space.enumeration ? "enum " : "class ") +
                                   space.name);
                for (const auto &model : parsed.models)
                    entries.insert("model class " + model.name);
                for (const auto &alias : parsed.aliases)
                    entries.insert("type " + alias.name);
                for (const auto &item : parsed.imports)
                    entries.insert("import " + item.name);
                for (const auto &entry : entries)
                    directory += entry + '\n';
            };
            auto program =
                compile_source_at(source, virtual_source, libraries, &warnings, inspect);
            const auto prefix_lines =
                static_cast<std::uint32_t>(std::count(prefix.begin(), prefix.end(), '\n'));
            for (const auto &warning : warnings) {
                const bool local = warning.path.empty() ||
                    std::filesystem::path(warning.path).lexically_normal() ==
                        virtual_source.lexically_normal();
                const bool in_body = local && warning.line > prefix_lines;
                const auto line_number = in_body ? warning.line - prefix_lines : warning.line;
                if (reported_warnings.emplace(warning.path, in_body, line_number,
                                              warning.column, warning.message).second)
                    std::cerr << "warning: " << warning.message << '\n';
            }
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
            std::set<std::uint32_t> echoes;
            for (const auto &record : program.debug_records)
                if (record.symbol == main.symbol &&
                    expressions.contains({record.line, record.column}) &&
                    record.end > record.begin &&
                    program.code[record.end - 1].opcode == bytecode::OpCode::pop)
                    echoes.insert(record.end - 1);
            auto start = main.code_offset;
            for (auto pc = main.code_offset; pc < main.code_offset + main.code_count; ++pc)
                if (program.code[pc].opcode == bytecode::OpCode::call &&
                    program.code[pc].a == boundary_index)
                    start = pc;
            auto snapshot = saved;
            bool entered = false;
            VirtualMachine machine(program, std::filesystem::current_path());
            // The program is rebuilt for each input, so native regions must share
            // the lifetime of this specific program and its function indices.
            std::unique_ptr<AdaptiveJit> adaptive;
            VirtualMachine::ExecutionHooks jit_hooks;
            if (!vm_only) {
                adaptive = std::make_unique<AdaptiveJit>(program);
                jit_hooks = adaptive->hooks();
            }
            VirtualMachine::ExecutionHooks hooks;
            const auto eligible = [&](std::uint32_t fi) {
                return fi != main_index || echoes.empty();
            };
            hooks.frame = [&](std::uint32_t fi, bool enter) {
                if (jit_hooks.frame && eligible(fi))
                    jit_hooks.frame(fi, enter);
            };
            hooks.branch = [&](std::uint32_t fi, std::uint32_t pc, bool taken) {
                if (jit_hooks.branch && eligible(fi))
                    jit_hooks.branch(fi, pc, taken);
            };
            hooks.region = [&](std::uint32_t fi, std::uint32_t &pc, std::vector<Value> &locals,
                               std::vector<Value> &stack) {
                if (program.functions[fi].name == "__axiom_repl_dir" &&
                    pc == program.functions[fi].code_offset) {
                    if (program.functions[fi].parameter_count == 0)
                        std::cout << directory;
                    else
                        std::cout << type_information.at(program.functions[fi].symbol)
                                  << "\nvalue: " << show_value(program, locals.at(0)) << '\n';
                }
                if (fi != main_index) {
                    if (jit_hooks.region && eligible(fi))
                        jit_hooks.region(fi, pc, locals, stack);
                    return;
                }
                if (!entered) {
                    std::copy_n(saved.begin(), std::min(saved.size(), locals.size()),
                                locals.begin());
                    pc = start;
                    entered = true;
                }
                if (jit_hooks.region && eligible(fi))
                    jit_hooks.region(fi, pc, locals, stack);
                snapshot = locals;
            };
            hooks.instruction =
                [&](const bytecode::Program &, std::uint32_t fi, std::uint32_t pc,
                    std::vector<Value> &,
                    std::vector<Value> &stack) -> std::optional<bytecode::Instruction> {
                if (fi == main_index && echoes.contains(pc) && !stack.empty() &&
                    !std::holds_alternative<std::monostate>(stack.back()))
                    std::cout << show_value(program, stack.back()) << '\n';
                return std::nullopt;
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
            return repl(silent, vm_only);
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
