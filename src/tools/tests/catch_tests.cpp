#include "axiom/language.hpp"
#include "axiom/aot.hpp"

#include <algorithm>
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

const std::string errors = R"(
class Aerror {
    extends Error;
    func init:public void(str text) {
        self.message = text;
        return;
    }
}
class Berror {
    extends Error;
    func init:public void(str text) {
        self.message = text;
        return;
    }
}
class ChildError {
    extends Aerror;
    func init:public void(str text) {
        self.message = text;
        return;
    }
}
)";

axiom::Value run(const std::string &source) {
    auto program = axiom::compile_source(source);
    auto decoded = axiom::bytecode::decode(axiom::bytecode::encode(program));
    return axiom::VirtualMachine(std::move(decoded)).call("main");
}

void expect_message(const std::string &body, const std::string &expected) {
    require(std::get<std::string>(run(errors + body)) == expected,
            "incorrect message: " + expected);
}

void expect_diagnostic(const std::string &source, const std::string &expected) {
    try {
        (void)axiom::compile_source(errors + source);
    } catch (const axiom::SourceError &error) {
        require(error.has_location(), "catch diagnostic needs a source location");
        require(error.message().find(expected) != std::string::npos, error.message());
        return;
    }
    throw std::runtime_error("expected diagnostic: " + expected);
}

void test_dispatch() {
    expect_message(R"(
func main:str() {
    try {
        throw Aerror("a message");
    } catch(Berror) {
        return "wrong";
    } catch(Aerror) {
        return Error.message;
    }
    return "no error";
})",
                   "a message");
    expect_message(R"(
func main:str() {
    try {
        throw ChildError("child");
    } catch(Berror) {
        return "wrong";
    } catch(Aerror) {
        return Error.message;
    } catch(Error) {
        return "wrong base";
    }
    return "no error";
})",
                   "child");
    expect_message(R"(
func main:str() {
    try {
        throw ChildError("child");
    } catch(Error) {
        return "first:" + Error.message;
    } catch(ChildError) {
        return "wrong";
    }
    return "no error";
})",
                   "first:child");
    for (const auto &clause : {std::string("catch"), std::string("catch()")}) {
        expect_message(
            "func main:str() { try { throw Aerror(\"fallback\"); } catch(Berror) { return \"wrong\"; } " +
                clause + " { return Error.message; } return \"no error\"; }",
            "fallback");
    }
    expect_message(R"(
func main:str() {
    try {
        value text:str = "unused";
    } catch(Error) {
        return "wrong";
    }
    return "normal";
})",
                   "normal");
    expect_message(R"(
func fail:void() {
    throw Aerror("callee");
}
func main:str() {
    try {
        fail();
    } catch(Berror) {
        return "wrong";
    } catch(Aerror) {
        return Error.message;
    }
    return "no error";
})",
                   "callee");
    expect_message(R"(
func main:str() {
    try {
        try {
            throw Aerror("outer handler");
        } catch(Berror) {
            return "wrong";
        }
    } catch(Aerror) {
        return Error.message;
    }
    return "no error";
})",
                   "outer handler");
    expect_message(R"(
func main:str() {
    try {
        try {
            throw Aerror("original");
        } catch(Aerror) {
            throw Berror(Error.message + " forwarded");
        } catch(Berror) {
            return "sibling must not catch";
        }
    } catch(Berror) {
        return Error.message;
    }
    return "no error";
})",
                   "original forwarded");
    expect_message(R"(
func main:str() {
    try {
        throw Aerror("outer");
    } catch(Aerror) {
        value result:str = Error.message;
        try {
            throw Berror("inner");
        } catch(Berror) {
            result = result + ":" + Error.message;
        }
        return result + ":" + Error.message;
    }
    return "no error";
})",
                   "outer:inner:outer");
    expect_message(R"(
func divide:float(int numerator, int denominator) {
    return numerator / denominator;
}
func main:str() {
    try {
        divide(1, 0);
    } catch(Aerror) {
        return "wrong runtime type";
    } catch(Error) {
        return Error.message;
    }
    return "no error";
})",
                   "division by zero");
}

void test_scopes_and_generics() {
    expect_message(R"(
func inspect:str(auto value) {
    try {
        throw Aerror("generic");
    } catch(Berror) {
        return "wrong";
    } catch(Aerror) {
        return Error.message;
    }
    return "no error";
}
func main:str() {
    return inspect(1) + ":" + inspect(true);
})",
                   "generic:generic");
    expect_message(R"(
func main:str() {
    value result:str = "before";
    try {
        throw Aerror(result);
    } catch(Aerror) {
        value local:str = Error.message;
        result = local + " after";
    } catch(Berror) {
        value local:str = Error.message;
        result = local;
    }
    return result;
})",
                   "before after");
    expect_message(R"(
func main:str() {
    try {
        loop {
            try {
                break;
            } catch(Aerror) {
                return "stale break handler";
            }
        }
        throw Aerror("break escaped");
    } catch(Aerror) {
        return Error.message;
    }
    return "no error";
})",
                   "break escaped");
    expect_message(R"(
func main:str() {
    value count:int = 0;
    loop {
        try {
            count++;
            if count < 10; {
                continue;
            }
            break;
        } catch(Aerror) {
            return "stale continue handler";
        }
    }
    try {
        throw Aerror("continue escaped");
    } catch(Aerror) {
        return Error.message;
    }
    return "no error";
})",
                   "continue escaped");
    expect_message(R"(
namespace app {
    class Issue {
        extends Error;
        func init:public void(str text) {
            self.message = text;
            return;
        }
    }
    func fail:str() {
        try {
            throw app::Issue("namespace");
        } catch(Issue) {
            return Error.message;
        }
        return "no error";
    }
}
func main:str() {
    return app::fail();
})",
                   "namespace");
    expect_diagnostic("func main:int() { try { return 1; } catch(int) { return 0; } }",
                      "catch type must be Error");
    expect_diagnostic("func main:int() { try { return 1; } catch(MissingError) { return 0; } }",
                      "unknown catch error type");
    expect_diagnostic("func main:str() { return Error.message; }", "only available inside catch");
    expect_diagnostic(
        "func main:str() { try { throw Aerror(\"x\"); } catch(Aerror) { Error.message = \"changed\"; return Error.message; } return \"\"; }",
        "read-only");
    expect_diagnostic(
        "func main:str() { try { throw Aerror(\"x\"); } catch(Aerror) { return Aerror.message; } return \"\"; }",
        "space access requires");
    expect_diagnostic(R"(
func main:int() {
    value result:int;
    try {
        result = 1;
    } catch(Aerror) {
        result = 2;
    } catch(Berror) {
        return 0;
    }
    return result;
})",
                      "uninitialized variable");
    try {
        (void)run(errors + R"(
func fail:void() {
    throw Aerror("unhandled");
}
func main:str() {
    try {
        fail();
    } catch(Berror) {
        return "wrong";
    }
    return "no error";
})");
        throw std::runtime_error("unmatched error was swallowed");
    } catch (const axiom::SourceError &error) {
        require(error.object() && error.object()->type_name == "Aerror",
                "lost error type across calls");
        require(error.message().starts_with("unhandled\n"), "lost unhandled message");
        require(error.message().find("at fail") != std::string::npos, "missing fail stack frame");
        require(error.message().find("at main") != std::string::npos, "missing main stack frame");
    }
}

void test_bytecode() {
    auto legacy = axiom::compile_source(
        "func main:int() { try { throw Error(\"old\"); } catch { return 42; } return 0; }");
    for (auto &instruction : legacy.code) {
        if (instruction.opcode == axiom::bytecode::OpCode::try_begin) {
            instruction.flags = 0;
            instruction.b = 0;
            instruction.c = 0;
        }
    }
    require(std::get<std::int64_t>(axiom::VirtualMachine(std::move(legacy)).call("main")) == 42,
            "legacy zero-flag handler stopped working");
    auto program = axiom::compile_source(errors + R"(
func main:str() {
    try {
        throw ChildError("test");
    } catch(Aerror) {
        return Error.message;
    }
    return "no error";
})");
    const auto handler =
        std::find_if(program.code.begin(), program.code.end(), [](const auto &instruction) {
            return instruction.opcode == axiom::bytecode::OpCode::try_begin;
        });
    require(axiom::bytecode::instruction_annotation(program, *handler).find("catch(Aerror)") !=
                std::string::npos,
            "dump did not resolve catch type");
    const auto index = static_cast<std::size_t>(handler - program.code.begin());
    auto invalid = program;
    invalid.code[index].b = static_cast<std::uint32_t>(program.strings.size());
    try {
        (void)axiom::bytecode::encode(invalid);
        throw std::runtime_error("invalid catch filter accepted");
    } catch (const axiom::bytecode::FormatError &) {
    }
    invalid = program;
    invalid.code[index].c = UINT32_MAX;
    try {
        (void)axiom::bytecode::encode(invalid);
        throw std::runtime_error("invalid message slot accepted");
    } catch (const axiom::bytecode::FormatError &) {
    }
    const auto object =
        std::find_if(program.code.begin(), program.code.end(), [](const auto &instruction) {
            return instruction.opcode == axiom::bytecode::OpCode::new_object &&
                   instruction.flags != 0;
        });
    invalid = program;
    invalid.code[static_cast<std::size_t>(object - program.code.begin())].c = UINT32_MAX;
    try {
        (void)axiom::bytecode::encode(invalid);
        throw std::runtime_error("invalid ancestry accepted");
    } catch (const axiom::bytecode::FormatError &) {
    }
}

void test_linked_handlers() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto directory =
        std::filesystem::temp_directory_path() / ("axiom_typed_catch_" + std::to_string(stamp));
    std::filesystem::create_directory(directory);

    struct Cleanup {
        std::filesystem::path directory;

        ~Cleanup() {
            std::filesystem::remove_all(directory);
        }
    } cleanup{directory};

    const auto source = directory / "errors.ax";
    {
        std::ofstream output(source);
        output << "export;\n"
               << errors << R"(
func fail:void() {
    throw ChildError("library");
}
func handled:str() {
    try {
        fail();
    } catch(Berror) {
        return "wrong";
    } catch(Aerror) {
        return Error.message;
    }
    return "no error";
})";
    }
    auto library = axiom::compile_library_file(source);
    axiom::bytecode::write_file(library.program, directory / "errors.axbin");
    {
        std::ofstream output(directory / "errors.symbol");
        output << library.symbols;
    }
    std::filesystem::remove(source);
    const auto entry = directory / "main.ax";
    {
        std::ofstream output(entry);
        output << R"(
from local import errors;
func main:str() {
    value result:str = handled();
    try {
        fail();
    } catch(Berror) {
        return "wrong";
    } catch(Aerror) {
        return result + ":" + Error.message;
    }
    return "no error";
})";
    }
    auto program = axiom::compile_file(entry);
    require(
        std::get<std::string>(axiom::VirtualMachine(std::move(program), directory).call("main")) ==
            "library:library",
        "linked catch filters or ancestry were not relocated");
}
} // namespace

int main() {
    try {
        test_dispatch();
        test_scopes_and_generics();
        test_bytecode();
        test_linked_handlers();
        std::cout << "typed catch tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
