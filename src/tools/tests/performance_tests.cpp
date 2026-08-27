#include "axiom/bytecode.hpp"
#include "axiom/language.hpp"

#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>

namespace {
using Clock = std::chrono::steady_clock;

double milliseconds(Clock::duration duration) {
    return std::chrono::duration<double, std::milli>(duration).count();
}
}

int main() {
    constexpr std::string_view source = R"(
        func calculate:int(int limit) {
            value index:int = 0;
            value total:int = 0;
            while index < limit; {
                total = total + index % 7;
                index = index + 1;
            }
            return total;
        }
        func main:int() { return calculate(20000); }
    )";

    constexpr std::size_t compile_iterations = 100;
    const auto compile_begin = Clock::now();
    axiom::bytecode::Program program;
    for (std::size_t iteration = 0; iteration < compile_iterations; ++iteration)
        program = axiom::compile_source(source);
    const auto compile_end = Clock::now();

    constexpr std::size_t codec_iterations = 1000;
    const auto codec_begin = Clock::now();
    std::vector<std::uint8_t> bytes;
    for (std::size_t iteration = 0; iteration < codec_iterations; ++iteration) {
        bytes = axiom::bytecode::encode(program);
        program = axiom::bytecode::decode(bytes);
    }
    const auto codec_end = Clock::now();

    constexpr std::size_t vm_iterations = 100;
    axiom::VirtualMachine vm(std::move(program));
    const auto vm_begin = Clock::now();
    std::int64_t result{};
    for (std::size_t iteration = 0; iteration < vm_iterations; ++iteration)
        result = std::get<std::int64_t>(vm.call("main"));
    const auto vm_end = Clock::now();
    if (result != 59997) return 1;

    const auto compile_ms = milliseconds(compile_end - compile_begin);
    const auto codec_ms = milliseconds(codec_end - codec_begin);
    const auto vm_ms = milliseconds(vm_end - vm_begin);
    std::cout << std::fixed << std::setprecision(3)
              << "compile_total_ms=" << compile_ms
              << " compile_per_operation_ms=" << compile_ms / compile_iterations << '\n'
              << "codec_total_ms=" << codec_ms
              << " codec_per_roundtrip_ms=" << codec_ms / codec_iterations
              << " axbin_bytes=" << bytes.size() << '\n'
              << "vm_total_ms=" << vm_ms
              << " vm_per_call_ms=" << vm_ms / vm_iterations
              << " vm_instructions_per_call_estimate=" << 20000 * 13 << '\n';
}
