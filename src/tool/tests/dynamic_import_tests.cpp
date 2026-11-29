#include "axiom/language.hpp"
#include "axiom/assembler.hpp"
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

template <class Operation> void rejects(Operation operation, const std::string &message) {
    try {
        operation();
    } catch (const std::exception &error) {
        require(std::string(error.what()).find(message) != std::string::npos,
                "unexpected diagnostic: " + std::string(error.what()));
        return;
    }
    throw std::runtime_error("expected failure: " + message);
}
} // namespace

int main(int argc, char **argv) {
    const auto directory =
        std::filesystem::temp_directory_path() /
        ("axiom-dimport-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        std::filesystem::create_directories(directory);
        const std::string interface =
            "dimport plugin {func add:int(a:int,b:int);func echo:str(a:str);};";
        const auto run = [&](const std::string &source, std::vector<std::string> args = {}) {
            auto program = axiom::compile_source(source);
            program = axiom::bytecode::decode(axiom::bytecode::encode(program));
            program = axiom::bytecode::parse_assembly(axiom::bytecode::format_assembly(program));
            axiom::VirtualMachine machine(std::move(program), directory, std::move(args));
            return machine.call("main");
        };
        // Compilation and VM creation must succeed even before the library exists.
        require(std::get<std::int64_t>(run(interface + "func main:int(){return 42;}")) == 42,
                "unused missing dynamic dependency was loaded");
        rejects(
            [&] {
                (void)run(interface + "func main:int(){return plugin::add(20,22);}");
            },
            "dynamic library not found");
        const auto source = directory / "plugin.ax";
        std::ofstream(source) << "export;func add:int(a:int,b:int){return a+b;}"
                                 "func echo:str(a:str){return a;}"
                                 "func hidden:private int(){return 9;}";
        const auto artifacts = axiom::compile_library_file(source);
        axiom::bytecode::write_file(artifacts.program, directory / "plugin.axbin");
        std::ofstream(directory / "plugin.symbol") << artifacts.symbols;
        require(
            std::get<std::int64_t>(run(
                interface +
                "func main:int(){"
                "if plugin::echo(\"hello\")!=\"hello\";{return 1;}return plugin::add(20,22);}")) ==
                42,
            "lazy AXBIN call failed");
        require(std::get<std::int64_t>(
                    run("import os;" + interface +
                            "func main:int(){"
                            "value args:List<str>=os::argv();import(args[0],\"plugin\");"
                            "import(args[0],\"plugin\");return plugin::add(20,22);}",
                        {(directory / "plugin.axbin").string()})) == 42,
                "runtime path and idempotent import failed");
        require(std::get<std::int64_t>(
                    run(interface + "func main:int(){"
                                    "import(\"plugin.axbin\");return plugin::add(20,22);}")) == 42,
                "inferred alias import failed");
        require(std::get<std::int64_t>(run(
                    interface +
                    "func preload:inline void(path:str){import(path,\"plugin\");}"
                    "func main:int(){preload(\"plugin.axbin\");return plugin::add(20,22);}")) == 42,
                "inline runtime import failed");
        std::filesystem::copy_file(directory / "plugin.axbin", directory / "another.axbin");
        rejects(
            [&] {
                (void)run("func main:int(){import(\"plugin.axbin\",\"same\");"
                          "import(\"another.axbin\",\"same\");return 0;}");
            },
            "already bound");
        rejects(
            [&] {
                (void)run("func forbidden:const int(){import(\"plugin.axbin\");return 1;}"
                          "func main:int(){return forbidden();}");
            },
            "const");
        // A normal library may internally call a deferred dependency.
        std::ofstream(directory / "wrapper.ax")
            << "export;" << interface << "func answer:public int(){return plugin::add(20,22);}";
        const auto wrapper = axiom::compile_library_file(directory / "wrapper.ax");
        require(wrapper.symbols.find("plugin") == std::string::npos,
                "dynamic interface leaked into public exports");
        axiom::bytecode::write_file(wrapper.program, directory / "wrapper.axbin");
        std::ofstream(directory / "wrapper.symbol") << wrapper.symbols;
        std::ofstream(directory / "main.ax")
            << "from local import wrapper;func main:int(){return answer();}";
        axiom::VirtualMachine linked(axiom::compile_file(directory / "main.ax"), directory);
        require(std::get<std::int64_t>(linked.call("main")) == 42,
                "deferred dependency inside ordinary library failed");
        std::ofstream(directory / "recursive.ax")
            << "export;dimport recursive {func dive:int();}"
               "func dive:public int(){return recursive::dive();}";
        const auto recursive = axiom::compile_library_file(directory / "recursive.ax");
        axiom::bytecode::write_file(recursive.program, directory / "recursive.axbin");
        std::ofstream(directory / "recursive.symbol") << recursive.symbols;
        rejects(
            [&] {
                (void)run("dimport recursive {func dive:int();}"
                          "func main:int(){return recursive::dive();}");
            },
            "maximum function call depth");
        rejects(
            [&] {
                (void)run("dimport plugin {func add:float(a:int,b:int);}"
                          "func main:int(){plugin::add(1,2);return 0;}");
            },
            "signature");
        rejects(
            [&] {
                (void)run("dimport plugin {func hidden:int();}"
                          "func main:int(){return plugin::hidden();}");
            },
            "exported signature");
        rejects(
            [&] {
                (void)axiom::compile_source(interface +
                                            "func main:int(){return plugin::add(\"bad\",1);}");
            },
            "no matching method");
        rejects(
            [&] {
                (void)axiom::compile_source("dimport a=unknown;func main:int(){return 0;}");
            },
            "compile-time string literal");
        rejects(
            [&] {
                (void)axiom::compile_source(
                    "dimport a {func x:auto(v:auto);}func main:int(){return 0;}");
            },
            "concrete");
        rejects(
            [&] {
                (void)run("func main:int(){import(\"\");return 0;}");
            },
            "non-empty");
        rejects(
            [&] {
                (void)run("func main:int(){import(\"plugin.axbin\",\"bad-alias\");return 0;}");
            },
            "identifier");
        if (argc > 1) {
            std::filesystem::copy_file(argv[1],
                                       directory / std::filesystem::path(argv[1]).filename());
            const auto file = std::filesystem::path(argv[1]).filename().string();
            const auto native =
                "dimport native=\"" + file +
                "\" {"
                "func add:int(a:int,b:int);func half:float(a:int);func label:str(a:int);func observe:void(a:int);}";
            require(
                std::get<std::int64_t>(run(
                    native +
                    "func main:int(){native::observe(1);"
                    "if native::half(4)!=2.0;{return 1;}"
                    "if native::label(42)!=\"value=42\";{return 2;}return native::add(20,22);}")) ==
                    42,
                "native dynamic calls failed");
            rejects(
                [&] {
                    (void)run("dimport native=\"" + file +
                              "\" {func missing:int();}func main:int(){return native::missing();}");
                },
                "not exported");
        }
        std::filesystem::remove_all(directory);
        std::cout << "Dynamic import compilation, loading, signatures and ABI checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        std::filesystem::remove_all(directory);
        return 1;
    }
}
