#include "axiom/aot.hpp"
#include "axiom/debug.hpp"
#include "axiom/jit.hpp"
#include "axiom/language.hpp"
#include "axiom/lto.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

bool contains(const axiom::bytecode::Program &program, const std::string &name) {
    return std::any_of(program.functions.begin(), program.functions.end(),
                       [&](const auto &function) {
                           return function.name == name;
                       });
}

void result(const axiom::bytecode::Program &program, const std::string &entry = "main",
            const std::filesystem::path &directory = std::filesystem::current_path()) {
    require(std::get<std::int64_t>(axiom::VirtualMachine(program, directory).call(entry)) == 42,
            "LTO VM result mismatch");
    auto decoded = axiom::bytecode::decode(axiom::bytecode::encode(program));
    require(std::get<std::int64_t>(axiom::ExecutionEngine(decoded, directory).call(entry)) == 42,
            "LTO mixed JIT/serialized result mismatch");
}

void source_cases() {
    for (
        const auto *source :
        {"func dead:int(){return 12345;}func next:int(x:int){return x+1;}"
         "func main:int(){value n:int=0;while n<40;{n=next(n);}return n+2;}",
         "func dead:int(){return 12345;}func target:int(x:int){return x+1;}"
         "func main:int(){value f:fhandle<int,int>=::target;return f.call(41);}",
         "func dead:int(){return 12345;}func recurse:int(n:int){if n==0;{return 42;}return recurse(n-1);}"
         "func main:int(){return recurse(5);}",
         "func dead:int(){return 12345;}func main:int(){value a:int?=None;"
         "try{value b:int=a+1;}catch(NullReferenceException){return 42;}return 1;}",
         "@debug func dead:int(){return 12345;}@hot @debug func main:int(){value n:int=40;return n+2;}"}) {
        const auto normal = axiom::compile_source(source);
        const auto optimized = axiom::link_time_optimize(normal, std::filesystem::current_path());
        const auto repeated = axiom::link_time_optimize(normal, std::filesystem::current_path());
        require(axiom::bytecode::encode(optimized) == axiom::bytecode::encode(repeated),
                "LTO output is not deterministic");
        require(!contains(optimized, "dead"), "unreferenced function survived LTO");
        require(optimized.functions.size() < normal.functions.size(),
                "LTO did not shrink functions");
        require(optimized.code.size() < normal.code.size(), "LTO did not shrink code");
        result(optimized);
        for (const auto &record : optimized.debug_records)
            require(record.begin <= record.end && record.end <= optimized.code.size(),
                    "invalid LTO debug range");
    }
    auto dynamic = axiom::compile_source(
        "dimport missing {func ghost:int(x:int);}func dead:int(){return 1;}func main:int(){return 42;}");
    const auto declarations = dynamic.dependencies;
    dynamic = axiom::link_time_optimize(std::move(dynamic), std::filesystem::current_path());
    require(dynamic.dependencies == declarations && contains(dynamic, "ghost"),
            "LTO altered dimport declarations");
    result(dynamic);
    auto stripped = axiom::compile_source("func main:int(){return 42;}");
    axiom::bytecode::strip_function_symbols(stripped);
    bool rejected{};
    try {
        (void)axiom::link_time_optimize(stripped, std::filesystem::current_path());
    } catch (const axiom::SourceError &) {
        rejected = true;
    }
    require(rejected, "LTO accepted stripped input symbols");
}

void write(const std::filesystem::path &path, const std::string &text) {
    std::ofstream stream(path, std::ios::binary);
    stream << text;
    require(static_cast<bool>(stream), "cannot write LTO fixture");
}

void library(const std::filesystem::path &directory, const std::string &name,
             const std::string &text) {
    const auto source = directory / (name + ".ax");
    write(source, text);
    auto artifacts = axiom::compile_library_file(source, {directory});
    axiom::bytecode::write_file(artifacts.program, directory / (name + ".axbin"));
    write(directory / (name + ".symbol"), artifacts.symbols);
    axiom::write_debug_file(artifacts.program, directory / (name + ".axbin"));
}

void libraries(const std::filesystem::path &directory) {
    library(directory, "provider",
            "export;@debug func used:int(x:int){return x+2;}"
            "func unused_public:int(){return 123;}func hidden:private int(){return 456;}");
    const auto app = directory / "app.ax";
    write(app, "import provider;func main:int(){return lib_provider$used(40);}");
    const auto linked =
        axiom::compile_file(app, {directory}, nullptr, axiom::ImportPriority::symbol, true);
    require(linked.dependencies.empty(), "static AXBIN dependency was not merged");
    require(contains(linked, "used") && !contains(linked, "unused_public") &&
                !contains(linked, "hidden"),
            "binary library reachability mismatch");
    require(!linked.debug_records.empty(), "LTO lost readable library debug mappings");
    std::filesystem::rename(directory / "provider.axbin", directory / "provider.saved");
    result(linked);
    std::filesystem::rename(directory / "provider.saved", directory / "provider.axbin");
    require(!axiom::generate_aot(linked).assembly.empty(), "LTO failed native AOT generation");
    const auto wrapper = directory / "wrapper.ax";
    write(wrapper, "export;import provider;func api:public int(){return lib_provider$used(40);}"
                   "func private_dead:private int(){return 1;}");
    const auto before = axiom::compile_library_file(wrapper, {directory});
    const auto optimized = axiom::compile_library_file(wrapper, {directory}, nullptr,
                                                       axiom::ImportPriority::symbol, true);
    require(before.symbols == optimized.symbols, "LTO changed the library export contract");
    require(contains(optimized.program, "api") && !contains(optimized.program, "unused_public") &&
                !contains(optimized.program, "private_dead"),
            "LTO library retained a foreign unused export or lost its own public API");
    require(!optimized.program.dependencies.empty(),
            "library LTO internalized its shared dependency");
    result(optimized.program, "api", directory);
    library(directory, "beta", "export;func calc:int(x:int){return x+1;}");
    library(directory, "alpha",
            "export;import beta;func top:int(x:int){return lib_beta$calc(x)+1;}");
    auto alpha = axiom::bytecode::read_file(directory / "alpha.axbin");
    alpha.dependencies.push_back("not_present.axbin");
    alpha.functions.push_back(
        {"unreferenced_external", "_Funreferenced_externali", 0, 0, 0, 0, 0, 0,
         0x40000000u | static_cast<std::uint32_t>(alpha.dependencies.size() - 1)});
    axiom::bytecode::write_file(alpha, directory / "alpha.axbin");
    write(app, "import alpha;func main:int(){return lib_alpha$top(40);}");
    auto transitive =
        axiom::compile_file(app, {directory}, nullptr, axiom::ImportPriority::symbol, true);
    require(transitive.dependencies.empty(), "transitive AXBIN dependencies survived LTO");
    result(transitive);
    const auto source_linked =
        axiom::compile_file(app, {directory}, nullptr, axiom::ImportPriority::source, true);
    result(source_linked);
    library(
        directory, "first",
        "export;class A{value n:static int;func set:static void(x:int){A::n=x;}func get:static int(){return A::n;}}");
    library(
        directory, "second",
        "export;class B{value n:static int;func set:static void(x:int){B::n=x;}func get:static int(){return B::n;}}");
    write(
        app,
        "import first;import second;func main:int(){A::set(12);B::set(30);return A::get()+B::get();}");
    const auto statics =
        axiom::compile_file(app, {directory}, nullptr, axiom::ImportPriority::symbol, true);
    result(statics);
    library(directory, "sharing", "export;import first;func via:public void(x:int){A::set(x);}");
    const auto sharing = axiom::compile_library_file(directory / "sharing.ax", {directory}, nullptr,
                                                     axiom::ImportPriority::symbol, true);
    axiom::bytecode::write_file(sharing.program, directory / "sharing.axbin");
    write(directory / "sharing.symbol", sharing.symbols);
    write(app, "import first;import sharing;func main:int(){A::set(12);via(42);return A::get();}");
    result(axiom::compile_file(app, {directory}), "main", directory);
    result(axiom::compile_file(app, {directory}, nullptr, axiom::ImportPriority::symbol, true));
    library(directory, "pointer",
            "export;func target:private int(x:int){return x+1;}"
            "func selected:fhandle<int,int>(){return ::target;}func unused:int(){return 7;}");
    write(app,
          "import pointer;func main:int(){value f:fhandle<int,int>=selected();return f.call(41);}");
    const auto indirect =
        axiom::compile_file(app, {directory}, nullptr, axiom::ImportPriority::symbol, true);
    require(contains(indirect, "target") && !contains(indirect, "unused"),
            "cross-library fhandle target lost");
    result(indirect);
    require(!axiom::generate_aot(indirect).assembly.empty(), "LTO fhandle failed AOT lowering");
    library(directory, "objects",
            "export;class Box{value n:private int;func init:public void(x:int){self.n=x;}"
            "func get:public int(){return self.n;}func discarded:private int(){return 100;}}");
    write(app, "import objects;func main:int(){value b:Box=Box(42);return b.get();}");
    const auto objects =
        axiom::compile_file(app, {directory}, nullptr, axiom::ImportPriority::symbol, true);
    require(!contains(objects, "discarded"), "unused class method survived LTO");
    result(objects);
    require(!axiom::generate_aot(objects).assembly.empty(),
            "LTO class/self failed native lowering");
    library(
        directory, "arrays",
        "export;import cpp;func values:List<int>(){value a:List<int>=List<int>();a.new(41);a.new(42);return a;}");
    write(app, "import cpp;import arrays;func main:int(){value a:List<int>=values();return a[1];}");
    result(axiom::compile_file(app, {directory}, nullptr, axiom::ImportPriority::symbol, true));
    library(directory, "errors", "export;func risky:int(){value a:int?=None;return a+1;}");
    write(
        app,
        "import errors;func main:int(){try{return risky();}catch(NullReferenceException){return 42;}}");
    result(axiom::compile_file(app, {directory}, nullptr, axiom::ImportPriority::symbol, true));
    library(directory, "empty", "export;func removed:private int(){return 9;}");
    const auto empty = axiom::compile_library_file(directory / "empty.ax", {directory}, nullptr,
                                                   axiom::ImportPriority::default_order, true);
    require(!contains(empty.program, "removed"), "private-only library was not trimmed");
    axiom::bytecode::verify(empty.program);
    require(!axiom::generate_aot(empty.program, true).assembly.empty(),
            "empty LTO library failed AOT lowering");
}
} // namespace

int main() {
    const auto directory =
        std::filesystem::temp_directory_path() /
        ("axiom-lto-test-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        std::filesystem::create_directories(directory);
        source_cases();
        libraries(directory);
        std::filesystem::remove_all(directory);
        std::cout << "language LTO reachability, binary linking and preservation checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        std::filesystem::remove_all(directory);
        return 1;
    }
}
