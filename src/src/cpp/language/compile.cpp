/*
 * Module: Provides the source-string compiler entry point and coordinates the
 * front-end stages.
 */

#include "language_internal.hpp"

namespace axiom {
using namespace language_detail;

/*
 * Compile an in-memory source unit through the same front-end stages as file
 * compilation.
 */
bytecode::Program compile_source(std::string_view source, std::vector<SourceWarning> *warnings) {
    Parser p(Lexer(source).scan());
    auto ast = p.parse();
    for (const auto &item : ast.imports) {
        if (!item.dynamic_path.empty())
            continue;
        const auto &name = item.name;
        if (item.source == ImportSource::file || item.source == ImportSource::local)
            throw SourceError("file and local imports require compile_file");
        if (name == "std")
            install_std(ast);
        else if (name == "cpp")
            install_cpp(ast);
        else if (name == "os")
            install_os(ast);
        else
            throw SourceError("external imports require compile_file");
    }
    install_core(ast);
    TypeChecker{}.check(ast);
    if (warnings)
        *warnings = ast.warnings;
    Optimizer{}.optimize(ast);
    return Compiler{}.compile(ast);
}

} // namespace axiom
