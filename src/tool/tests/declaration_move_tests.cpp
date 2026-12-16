#include "axiom/language.hpp"
#include "axiom/assembler.hpp"
#include "axiom/jit.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

void run(const std::string &source, std::int64_t expected = 42) {
    auto program = axiom::compile_source(source);
    program = axiom::bytecode::parse_assembly(axiom::bytecode::format_assembly(program));
    program = axiom::bytecode::decode(axiom::bytecode::encode(program));
    axiom::VirtualMachine vm(program);
    require(std::get<std::int64_t>(vm.call("main")) == expected,
            "VM move result mismatch: " + source);
    axiom::ExecutionEngine engine(program, std::filesystem::current_path());
    require(std::get<std::int64_t>(engine.call("main")) == expected, "mixed move result mismatch");
    for (const auto &function : program.functions)
        require(function.name != "implementation", "source declaration was retained");
}

void rejects(const std::string &source, const std::string &text) {
    try {
        (void)axiom::compile_source(source);
    } catch (const axiom::SourceError &error) {
        require(error.message().find(text) != std::string::npos,
                "unexpected move error: " + error.message());
        return;
    }
    throw std::runtime_error("invalid data move accepted: " + source);
}

void write(const std::filesystem::path &path, const std::string &text) {
    std::ofstream(path) << text;
}
} // namespace

int main() {
    const auto directory =
        std::filesystem::temp_directory_path() /
        ("axiom-move-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        run(R"ax(@database func answer:int(a:int){}
            @datamove(::answer) func implementation:int(value:int){return value+1;}
            func main:int(){return answer(41);})ax");
        run(R"ax(@database func answer:int(n:int){return 0;}
            @datamove(::answer) func implementation:int(n:int){if n==0;{return 40;}return implementation(n-1)+1;}
            func main:int(){return answer(2);})ax");
        run(R"ax(namespace N{@database func answer:int(n:int){}
            @datamove(::N::answer) func implementation:int(n:int){if n==0;{return 40;}return implementation(n-1)+1;}}
            func main:int(){return N::answer(2);})ax");
        run(R"ax(@database class Box{}
            @datamove(::Box) class Code{value item:int=0;func init:void(n:int){self.item=n;}
                func copy:Code(){return Code(self.item);}func get:int(){return self.item;}}
            func main:int(){value box:Box=Box(42);return box.copy().get();})ax");
        run(R"ax(@database static class Tools{}
            @datamove(::Tools) static class Code{func get:int(){return 42;}}
            func main:int(){return Tools::get();})ax");
        run(R"ax(class Box{func init:void(){} @database func get:int(n:int){}
            @datamove(::Box::get) func implementation:int(n:int){return n+1;}}
            func main:int(){value b:Box=Box();return b.get(41);})ax");
        run(R"ax(static class Tools{@database func get:static int(n:int){}
            @datamove(::Tools::get) func implementation:static int(n:int){if n==0;{return 40;}return Tools::implementation(n-1)+1;}}
            func main:int(){return Tools::get(2);})ax");
        run(R"ax(@database func answer<T>:T(n:T){}
            @datamove(::answer) func implementation<T>:T(n:T){return n;}
            func main:int(){return answer<int>(42);})ax");
        run(R"ax(@database model<T> class Box{}
            @datamove(::Box) model<T> class Code{value item:T;func init:void(n:T){self.item=n;}func get:T(){return self.item;}}
            func main:int(){value b:Box<int>=Box<int>(42);return b.get();})ax");
        rejects("@datamove(answer) func x:int(){return 0;}func main:int(){return 0;}", "absolute");
        rejects(
            "@database func answer:int(a:int){} @datamove(::answer) func x:str(a:int){return \"x\";}func main:int(){return 0;}",
            "identical signature");
        rejects(
            "@database func answer:public int(){} @datamove(::answer) func x:static int(){return 0;}func main:int(){return 0;}",
            "identical signature");
        rejects(
            "@database class Box{} @datamove(::Box) func x:int(){return 0;}func main:int(){return 0;}",
            "@database function");
        rejects(
            "@database class Box{} @datamove(::Box) static class Code{}func main:int(){return 0;}",
            "attributes");
        rejects("@database @datamove(::x) func x:int(){return 0;}func main:int(){return 0;}",
                "both");
        rejects(
            "@database func a:int(){} @datamove(::a) func b:int(){return 1;} @datamove(::a) func c:int(){return 2;}func main:int(){return 0;}",
            "duplicate");
        rejects(
            "func a:int(){return 1;} @datamove(::a) func b:int(){return 2;}func main:int(){return 0;}",
            "@database");
        rejects("func main:int(){@database value a:int=0;return a;}", "declaration");
        rejects(
            "@database func a:int(){} @datamove(::a) func implementation:int(){return 2;}func main:int(){return implementation();}",
            "undefined function");
        std::filesystem::create_directories(directory);
        write(directory / "leaf.ax", "export;func leaf:public int(){return 40;}");
        write(
            directory / "dependency.ax",
            "export;from local import leaf;func dependency:public int(){return leaf()+1;}func unused:public int(){return 99;}func null:operator int(){return 41;}func shadow:public int(){return 99;}");
        write(
            directory / "api.ax",
            "export;from local import dependency;func own:public int(){return dependency()+helper();}func helper:private int(){return 1;}func null_wrapper:public int(){value x:int=null;return x+1;}func shadow:public int(){return 42;}");
        write(directory / "app.ax", "from local import api;func main:int(){return own();}");
        auto program = axiom::compile_file(directory / "app.ax");
        require(std::get<std::int64_t>(axiom::VirtualMachine(program, directory).call("main")) ==
                    42,
                "transitive implementation was lost");
        for (const auto &function : program.functions)
            require(function.name != "unused", "unused dependency function leaked into program");
        for (const auto &expression : {"dependency()", "lib_dependency$dependency()", "helper()"}) {
            write(directory / "bad.ax",
                  std::string("from local import api;func main:int(){return ") + expression + ";}");
            bool rejected = false;
            try {
                (void)axiom::compile_file(directory / "bad.ax");
            } catch (const axiom::SourceError &) {
                rejected = true;
            }
            require(rejected, "transitive or private function became public");
        }
        write(
            directory / "direct.ax",
            "from local import api;from local import dependency;func main:int(){return dependency()+1;}");
        require(std::get<std::int64_t>(
                    axiom::VirtualMachine(axiom::compile_file(directory / "direct.ax"), directory)
                        .call("main")) == 42,
                "direct import was blocked");
        write(directory / "null_user.ax",
              "from local import api;func main:int(){return null_wrapper();}");
        require(
            std::get<std::int64_t>(
                axiom::VirtualMachine(axiom::compile_file(directory / "null_user.ax"), directory)
                    .call("main")) == 42,
            "null generator dependency was pruned");
        write(
            directory / "address_user.ax",
            "from local import api;func main:int(){value fn:fhandle<int>=::dependency;return fn.call();}");
        bool address_rejected = false;
        try {
            (void)axiom::compile_file(directory / "address_user.ax");
        } catch (const axiom::SourceError &) {
            address_rejected = true;
        }
        require(address_rejected, "transitive function address became public");
        write(directory / "shadow_user.ax",
              "from local import api;func main:int(){return shadow();}");
        const auto shadow = axiom::compile_file(directory / "shadow_user.ax");
        std::size_t shadows = 0;
        for (const auto &function : shadow.functions)
            if (function.name == "shadow")
                ++shadows;
        require(shadows == 1, "same-signature foreign function was retained");
        require(std::get<std::int64_t>(axiom::VirtualMachine(shadow, directory).call("main")) == 42,
                "wrong library function selected");
        const auto api = axiom::compile_library_file(directory / "api.ax");
        require(api.symbols.find("own|function|") != std::string::npos &&
                    api.symbols.find("dependency|function|") == std::string::npos &&
                    api.symbols.find("leaf|function|") == std::string::npos,
                "dependency was re-exported");
        axiom::bytecode::write_file(api.program, directory / "api.axbin");
        write(directory / "api.symbol", api.symbols);
        std::filesystem::remove(directory / "api.ax");
        require(std::get<std::int64_t>(
                    axiom::VirtualMachine(axiom::compile_file(directory / "app.ax"), directory)
                        .call("main")) == 42,
                "binary interface lost its internal dependency");
        write(
            directory / "moved.ax",
            "export;@database func answer:public int(){} @datamove(::answer) func implementation:public int(){return 42;}");
        const auto moved = axiom::compile_library_file(directory / "moved.ax");
        require(moved.symbols.find("answer|function|") != std::string::npos &&
                    moved.symbols.find("implementation|function|") == std::string::npos,
                "move did not update exported interface");
        std::filesystem::remove_all(directory);
        std::cout << "Declaration moves and import ownership passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        std::filesystem::remove_all(directory);
        return 1;
    }
}
