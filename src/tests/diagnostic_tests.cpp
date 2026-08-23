#include "mclang/language.hpp"

#include <cassert>
#include <string>

namespace {

template<class Action>
void expect_error(Action action, std::uint32_t line, std::uint32_t column,
                  const std::string& reason) {
    try {
        action();
        assert(false && "expected SourceError");
    } catch (const mclang::SourceError& error) {
        assert(error.has_location());
        assert(error.line() == line);
        assert(error.column() == column);
        assert(std::string(error.what()).find(reason) != std::string::npos);
    }
}

} // namespace

int main() {
    expect_error([] {
        (void)mclang::compile_source("func main:int() {\n    value broken:flaot;\n    return 0;\n}");
    }, 2, 5, "unknown variable type: flaot");

    expect_error([] {
        (void)mclang::compile_source("func main:int() {\n    return 0\n}");
    }, 3, 1, "expected ';'");

    expect_error([] {
        (void)mclang::compile_source("func broken:Missing(){return 0;}\nfunc main:int(){return 0;}");
    }, 1, 1, "unknown function result type: Missing");

    expect_error([] {
        (void)mclang::compile_source("func helper:int(Missing value){return 0;}\nfunc main:int(){return 0;}");
    }, 1, 17, "unknown parameter type: Missing");
}
