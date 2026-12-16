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
        run(R"ax(@datamove(::base) func first:int(input:int);
            @database func base:int(n:int){if n==0;{return 12;}return base(n-1)+1;}
            @datamove(::base) func second:int(value:int){}
            func main:int(){return base(1)+first(2)+second(3);})ax");
        run(R"ax(namespace N{
                @database func base:int(n:int){return n+1;}
                @datamove(::N::base) func answer:int(n:int);
            }
            func main:int(){return N::answer(41);})ax");
        run(R"ax(@database class Box{
                value item:int=0;func init:void(n:int){self.item=n;}
                func copy:Box(){return Box(self.item);}
                func get:int(){return self.item;}
            }
            @datamove(::Box) class Left;
            @datamove(::Box) class Right{}
            func main:int(){
                value x:Left=Left(15).copy();
                value y:Right=Right(14).copy();
                return x.get()+y.get()+Box(13).get();
            })ax");
        run(R"ax(@database static class Tools{func get:int(){return 42;}}
            @datamove(::Tools) static class Copy;
            func main:int(){return Copy::get();})ax");
        run(R"ax(class Box{func init:void(){}
            @database func base:int(n:int){return n+1;}
            @datamove(::Box::base) func get:int(a:int);}
            func main:int(){value b:Box=Box();return b.get(41);})ax");
        run(R"ax(static class Tools{
            @database func base:static int(n:int){if n==0;{return 40;}return Tools::base(n-1)+1;}
            @datamove(::Tools::base) func get:static int(n:int);}
            func main:int(){return Tools::get(2);})ax");
        run(R"ax(@database func base<T>:T(n:T){value out:T=n;return out;}
            @datamove(::base) func answer<T>:T(n:T);
            func main:int(){return answer<int>(42);})ax");
        run(R"ax(@database model<T> class Box{
                value item:T;func init:void(n:T){self.item=n;}func get:T(){return self.item;}
            }
            @datamove(::Box) model<T> class Copy;
            func main:int(){value b:Copy<int>=Copy<int>(42);return b.get();})ax");
        rejects("@datamove(answer) func x:int();func main:int(){return 0;}", "absolute");
        rejects(
            "@database func answer:int(a:int){return a;} @datamove(::answer) func x:str(a:int);func main:int(){return 0;}",
            "identical signature");
        rejects(
            "@database func answer:public int(){return 0;} @datamove(::answer) func x:static int();func main:int(){return 0;}",
            "identical signature");
        rejects(
            "@database class Box{} @datamove(::Box) func x:int();func main:int(){return 0;}",
            "@database function");
        rejects(
            "@database class Box{} @datamove(::Box) static class Copy;func main:int(){return 0;}",
            "attributes");
        rejects("@database @datamove(::x) func x:int();func main:int(){return 0;}", "both");
        rejects(
            "func a:int(){return 1;} @datamove(::a) func b:int();func main:int(){return 0;}",
            "@database");
        rejects("func main:int(){@database value a:int=0;return a;}", "declaration");
        rejects(
            "@database func a:int(){return 1;} @datamove(::a) func b:int(){return 2;}func main:int(){return 0;}",
            "no implementation");
        rejects(
            "@database class Box{} @datamove(::Box) class Copy{value item:int=0;}func main:int(){return 0;}",
            "no implementation");
        std::filesystem::create_directories(directory);
        write(directory / "base_impl.ax",
              "export;namespace N{@database func calculate:public int(n:int){return n+1;}}");
        write(directory / "copy_user.ax",
              "from local import base_impl;@datamove(::N::calculate) func get:int(n:int);"
              "func main:int(){return get(41);}");
        require(std::get<std::int64_t>(
                    axiom::VirtualMachine(axiom::compile_file(directory / "copy_user.ax"), directory)
                        .call("main")) == 42,
                "implementation from a direct source dependency was lost");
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
            "export;@database func answer:public int(){return 42;} @datamove(::answer) func first:public int(); @datamove(::answer) func second:public int();");
        const auto moved = axiom::compile_library_file(directory / "moved.ax");
        require(moved.symbols.find("answer|function|") != std::string::npos &&
                    moved.symbols.find("first|function|") != std::string::npos &&
                    moved.symbols.find("second|function|") != std::string::npos,
                "copied declarations did not keep their exported names");
        std::filesystem::remove_all(directory);
        std::cout << "Declaration moves and import ownership passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        std::filesystem::remove_all(directory);
        return 1;
    }
}
