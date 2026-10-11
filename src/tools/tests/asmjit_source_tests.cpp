#include <asmjit/x86.h>
#include <iostream>
#include <stdexcept>

int main() {
#if defined(_M_X64) || defined(__x86_64__) || defined(_M_IX86) || defined(__i386__)
    try {
        asmjit::JitRuntime runtime;
        asmjit::CodeHolder code;
        if (code.init(runtime.environment(), runtime.cpu_features()) != asmjit::Error::kOk)
            throw std::runtime_error("cannot initialize AsmJit code holder");
        asmjit::x86::Assembler assembler(&code);
        if (assembler.mov(asmjit::x86::eax, 40) != asmjit::Error::kOk ||
            assembler.add(asmjit::x86::eax, 2) != asmjit::Error::kOk ||
            assembler.ret() != asmjit::Error::kOk)
            throw std::runtime_error("cannot emit native arithmetic");
        using Function = int (*)();
        Function function = nullptr;
        if (runtime.add(&function, &code) != asmjit::Error::kOk)
            throw std::runtime_error("cannot allocate executable JIT memory");
        const int result = function();
        if (runtime.release(function) != asmjit::Error::kOk || result != 42)
            throw std::runtime_error("native JIT execution or release failed");
        std::cout << "Vendored AsmJit machine-code execution passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
#else
    std::cout << "x86 machine-code smoke test is unavailable on this host\n";
    return 77;
#endif
}
