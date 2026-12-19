#include "axiom/debug.hpp"
#include "axiom/jit.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

void require(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}

int main() {
    const auto dir = std::filesystem::temp_directory_path() /
                     ("axiom_annotation_jit_" +
                      std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        std::filesystem::create_directories(dir);
        const auto source = dir / "main.ax", binary = dir / "main.axbin";
        std::ofstream(source)
            << "@debug\n@hot\nfunc main:int() {\n value a:int = 40;\n @unlike\n if a < 0; { return 0; } else { return a + 2; }\n}\n";
        auto p = axiom::compile_file(source);
        axiom::bytecode::write_file(p, binary);
        axiom::write_debug_file(p, binary);
        require(!p.debug_records.empty(), "debug annotations disappeared");
        auto records = axiom::read_debug_file(p, binary);
        bool branch = false;
        for (const auto &r : records) {
            require(r.end <= p.code.size(), "invalid instruction map");
            if (r.annotations.find("@unlike") != std::string::npos) {
                branch = true;
                require(r.line == 6, "wrong branch source line");
            }
        }
        require(branch, "branch annotation was lost");
        auto decoded = axiom::bytecode::decode(axiom::bytecode::encode(p));
        axiom::ExecutionEngine engine(decoded, dir);
        require(std::get<std::int64_t>(engine.call("main")) == 42, "JIT result mismatch");
#if defined(_M_X64) || defined(__x86_64__)
        require(engine.last_call_native(), "supported annotated function did not use native JIT");
#endif
        auto cold = axiom::compile_source("@unhot func main:int(){return 42;}");
        axiom::ExecutionEngine fallback(cold, dir);
        require(std::get<std::int64_t>(fallback.call("main")) == 42 && !fallback.last_call_native(),
                "cold function did not fall back");
        auto external =
            axiom::compile_source("import std; func main:int(){return string(42).size();}");
        axiom::ExecutionEngine objects(external, dir);
        require(std::get<std::int64_t>(objects.call("main")) == 2 && !objects.last_call_native(),
                "object fallback failed");
        bool strict_rejected = false;
        try {
            axiom::ExecutionEngine strict(external, dir, {}, true);
            (void)strict.call("main");
        } catch (const axiom::SourceError &) {
            strict_rejected = true;
        }
        require(strict_rejected, "JIT-only mode silently used VM");
        {
            using O = axiom::bytecode::OpCode;
            axiom::bytecode::Program copy;
            copy.constants = {std::int64_t{41}, std::int64_t{1}};
            copy.functions.push_back({"main", "_Fmaini", 0, 0, 1, 2, 0, 10, 0});
            copy.code = {{O::constant, 0, 0, 0}, {O::SLCL, 0, 0, 0},     {O::LLCL, 0, 0, 0},
                         {O::SLCL, 0, 0, 0},     {O::jump, 0, 0, 5},     {O::nop},
                         {O::LLCL, 0, 0, 0},     {O::constant, 0, 0, 1}, {O::ADD},
                         {O::RET, 0, 0, 1}};
            axiom::bytecode::verify(copy);
            axiom::ExecutionEngine optimized(copy, dir, {}, true);
            require(std::get<std::int64_t>(optimized.call("main")) == 42 &&
                        optimized.last_call_native(),
                    "native peephole optimizations changed semantics");
        }
        auto loop = axiom::compile_source(
            "func main:int(){value a:int=0;value n:int=100;while a<n;{a+=1;}return a;}");
        axiom::ExecutionEngine loops(loop, dir, {}, false, [] {
            return std::chrono::steady_clock::time_point{};
        });
        require(std::get<std::int64_t>(loops.call("main")) == 100, "JIT loop failed");
#if defined(_M_X64) || defined(__x86_64__)
        require(loops.last_call_native(), "supported loop did not use native machine jumps");
#endif
        for (const auto &hint : {"like", "unlike"})
            for (int condition = 0; condition < 2; ++condition) {
                auto test = axiom::compile_source(
                    "@debug func main:int(){value x:int=" + std::to_string(condition) + ";@" +
                    hint + " if x==1;{return 42;}else{return 7;}}");
                axiom::ExecutionEngine branches(test, dir);
                require(std::get<std::int64_t>(branches.call("main")) == (condition ? 42 : 7),
                        "branch hint changed behavior");
            }
        auto overflow =
            axiom::compile_source("@debug func main:int(){value x:int=9223372036854775807;return x+1;}");
        bool overflow_rejected = false;
        try {
            axiom::ExecutionEngine bounds(overflow, dir);
            (void)bounds.call("main");
        } catch (const axiom::SourceError &) {
            overflow_rejected = true;
        }
        require(overflow_rejected, "native integer bounds were not preserved");
        auto block =
            axiom::compile_source("func main:int(){@debug {value x:int=42;return x;}return 0;}");
        require(block.debug_records.size() > 1, "debug block lost child source mappings");
        auto constant = axiom::compile_source(
            "@debug func answer:const int(){return 42;}func main:int(){return answer();}");
        require(!constant.debug_records.empty(), "compile-time function debug annotation was lost");
        std::ofstream(dir / "constant.ax") << "export; @debug func answer:const int(){return 42;}";
        require(!axiom::compile_library_file(dir / "constant.ax").program.debug_records.empty(),
                "constant-only library lost debug annotations");
        for (const auto &bad :
             {"@wat func main:int(){return 0;}", "@like func main:int(){return 0;}",
              "@hot @unhot func main:int(){return 0;}",
              "func main:int(){@debug value x:int=1;return x;}"}) {
            bool rejected = false;
            try {
                (void)axiom::compile_source(bad);
            } catch (const axiom::SourceError &e) {
                rejected = e.has_location();
            }
            require(rejected, "invalid annotation accepted");
        }
        auto changed = p;
        changed.constants.emplace_back(std::int64_t{12});
        bool stale = false;
        try {
            (void)axiom::read_debug_file(changed, binary);
        } catch (const std::exception &) {
            stale = true;
        }
        require(stale, "stale debug file accepted");
        std::filesystem::remove_all(dir);
        std::cout << "annotation, debug mapping and native JIT tests passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << "; artifacts: " << dir.string() << '\n';
        return 1;
    }
}
