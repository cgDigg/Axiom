#include "axiom/jit.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <stdexcept>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#endif
template <class Operation> void measure(const char *name, Operation operation) {
    for (int i = 0; i < 3; ++i)
        if (operation() != 0)
            throw std::runtime_error("warmup checksum failed");
    std::vector<double> samples;
    for (int i = 0; i < 101; ++i) {
        auto start = std::chrono::steady_clock::now();
        auto result = operation();
        auto end = std::chrono::steady_clock::now();
        if (result != 0)
            throw std::runtime_error("benchmark checksum failed");
        samples.push_back(std::chrono::duration<double, std::milli>(end - start).count());
    }
    std::sort(samples.begin(), samples.end());
    std::cout << name << " median_ms=" << samples[50] << " min_ms=" << samples.front()
              << " max_ms=" << samples.back() << " runs=101\n";
}

int main(int argc, char **argv) {
    try {
        if (argc != 3)
            throw std::runtime_error("usage: jit_warm_bench program.axbin aot-library");
        auto program = axiom::bytecode::read_file(argv[1]);
        axiom::VirtualMachine vm(program, std::filesystem::absolute(argv[1]).parent_path());
        axiom::ExecutionEngine jit(program, std::filesystem::absolute(argv[1]).parent_path(), {},
                                   true);
        axiom::ExecutionEngine adaptive(program, std::filesystem::absolute(argv[1]).parent_path());
        using Native = std::int64_t (*)();
#ifdef _WIN32
        auto library = LoadLibraryW(std::filesystem::path(argv[2]).c_str());
        if (!library)
            throw std::runtime_error("cannot load native AOT benchmark library");
        auto native = reinterpret_cast<Native>(
            GetProcAddress(library, program.functions[program.entry_function].symbol.c_str()));
#else
        auto library = dlopen(argv[2], RTLD_NOW | RTLD_LOCAL);
        if (!library)
            throw std::runtime_error(dlerror());
        auto native = reinterpret_cast<Native>(
            dlsym(library, program.functions[program.entry_function].symbol.c_str()));
#endif
        if (!native)
            throw std::runtime_error("native AOT entry symbol is missing");
        measure("VM", [&]() {
            return std::get<std::int64_t>(vm.call("main"));
        });
        measure("JIT", [&]() {
            auto result = std::get<std::int64_t>(jit.call("main"));
            if (!jit.last_call_native())
                throw std::runtime_error("JIT fallback in benchmark");
            return result;
        });
        measure("AdaptiveJIT", [&]() {
            auto result = std::get<std::int64_t>(adaptive.call("main"));
            if (!adaptive.last_call_native())
                throw std::runtime_error("hot region did not execute native code");
            return result;
        });
        measure("AOT", native);
#ifdef _WIN32
        FreeLibrary(library);
#else
        dlclose(library);
#endif
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
