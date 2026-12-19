#include "axiom/runtime_primitives.hpp"
#include "axiom/crc32.hpp"
#include "axiom/language.hpp"
#include "axiom/aot.hpp"
#include <algorithm>
#include <limits>
#include <iostream>
#include <stdexcept>
#include <string_view>

int main() {
    using namespace axiom::detail;
#if defined(AXIOM_RUNTIME_REWRITE) && defined(AXIOM_RUNTIME_EXPERIMENTAL_KERNELS)
    if (!runtime_uses_axiom())
        throw std::runtime_error("Release did not select Axiom runtime");
#else
    if (runtime_uses_axiom())
        throw std::runtime_error("C++ build unexpectedly selected Axiom runtime");
#endif
    for (std::uint32_t seed : {0u, 1u, 0x80000000u, 0xffffffffu, 0x12345678u})
        for (unsigned byte = 0; byte < 256; ++byte) {
            auto expected = seed ^ byte;
            for (unsigned bit = 0; bit < 8; ++bit)
                expected = (expected >> 1) ^ ((expected & 1u) ? 0xedb88320u : 0u);
            if (runtime_crc32_step(seed, static_cast<std::uint8_t>(byte)) != expected)
                throw std::runtime_error("CRC32 scalar ABI or unsigned bits mismatch");
        }
    const std::string_view input = "123456789";
    if (crc32_ieee(input.size(), [&](std::size_t index) {
            return input[index];
        }) != 0xcbf43926u)
        throw std::runtime_error("CRC32 reference vector mismatch");
    if (crc32_ieee(0, [](std::size_t) {
            return 0;
        }) != 0)
        throw std::runtime_error("Empty CRC32 mismatch");
    for (auto a : {-9223372036854775807LL - 1LL, -4294967296LL, -255LL, -1LL, 0LL, 1LL, 255LL, 4294967296LL, 9223372036854775807LL})
        for (auto b : {-9223372036854775807LL - 1LL, -4294967296LL, -255LL, -1LL, 0LL, 1LL, 255LL, 4294967296LL, 9223372036854775807LL})
            if (runtime_min(a, b) != std::min(a, b) || runtime_max(a, b) != std::max(a, b))
                throw std::runtime_error("min/max signed boundary or equality mismatch");
    for (unsigned byte = 0; byte < 256; ++byte) {
        if (runtime_byte_not(static_cast<std::uint8_t>(byte)) != (byte ^ 255u))
            throw std::runtime_error("Byte complement mismatch");
        for (std::uint64_t count :
             {0ULL, 1ULL, 2ULL, 3ULL, 4ULL, 5ULL, 6ULL, 7ULL, 8ULL, 9ULL, 64ULL, 4294967296ULL,
              std::numeric_limits<unsigned long long>::max()}) {
            const auto left = count >= 8 ? 0u : (byte << count) & 255u;
            const auto right = count >= 8 ? 0u : byte >> count;
            if (runtime_byte_shift(static_cast<std::uint8_t>(byte), count, true) != left ||
                runtime_byte_shift(static_cast<std::uint8_t>(byte), count, false) != right)
                throw std::runtime_error("Byte shift/truncation ABI mismatch");
        }
    }
    auto program = axiom::compile_source(R"(
import cpp;
import std;
func main:int(){
    value a:int=cpp::min(-4294967296,4294967296);
    value b:int=cpp::max(-4294967296,4294967296);
    value octet:byte=oiput::int_byte(128);
    value zero:int=0;
    value one:int=1;
    value eight:int=8;
    value inverted:byte=!octet;
    value shifted:byte=octet << one;
    value retained:byte=octet >> zero;
    value cleared:byte=octet >> eight;
    if a==-4294967296 and b==4294967296 and oiput::byte_int(inverted)==127
       and oiput::byte_int(shifted)==0 and oiput::byte_int(retained)==128
       and oiput::byte_int(cleared)==0; { return 42; }
    return 0;
}
func byte_not:int(input:byte){return oiput::byte_int(!input);}
func byte_shift:int(input:byte,count:int){return oiput::byte_int(input << count);}
)");
    axiom::VirtualMachine vm(program);
    if (std::get<std::int64_t>(vm.call("main")) != 42)
        throw std::runtime_error("VM did not preserve rewritten numeric operations");
    for (auto invalid : {-1LL, 256LL})
        for (const auto *function : {"byte_not", "byte_shift"}) {
            bool rejected{};
            try {
                if (std::string_view(function) == "byte_not")
                    (void)vm.call(function, {static_cast<std::int64_t>(invalid)});
                else
                    (void)vm.call(function, {static_cast<std::int64_t>(invalid), std::int64_t{1}});
            } catch (const axiom::SourceError &error) {
                rejected = error.message().find("0..255") != std::string::npos;
            }
            if (!rejected)
                throw std::runtime_error("Byte validation no longer rejects invalid host input");
        }
    bool rejected_count{};
    try {
        (void)vm.call("byte_shift", {std::int64_t{1}, std::int64_t{-1}});
    } catch (const axiom::SourceError &error) {
        rejected_count = error.message().find("negative") != std::string::npos;
    }
    if (!rejected_count)
        throw std::runtime_error("Negative byte shift count was accepted");
    const auto exports_program =
        axiom::compile_source("func axiom_vm_low:int(a:int,b:int){if b<a;{return b;}return a;}"
                              "func axiom_vm_high:int(a:int,b:int){if a<b;{return b;}return a;}"
                              "func ordinary:int(a:int){return a;}"
                              "func main:int(){return 0;}");
    for (const auto &exports :
         {std::vector<std::string>{"_Faxiom_vm_lowiii", "_Faxiom_vm_highiii", "_Fordinaryii"},
          std::vector<std::string>{"_Fordinaryii", "_Faxiom_vm_highiii", "_Faxiom_vm_lowiii"}}) {
        const auto assembly = axiom::generate_aot(exports_program, true, exports).assembly;
        for (const auto &symbol : exports)
            if (symbol.starts_with("_Faxiom_vm_") &&
                assembly.find("axiom_cabi" + symbol) == std::string::npos)
                throw std::runtime_error("Named scalar ABI depends on export order");
        if (assembly.find("axiom_cabi_Fordinaryii") != std::string::npos)
            throw std::runtime_error("Internal named ABI leaked to ordinary exports");
    }
    std::cout << "Runtime backend=" << (runtime_uses_axiom() ? "Axiom AOT" : "C++") << '\n';
}
