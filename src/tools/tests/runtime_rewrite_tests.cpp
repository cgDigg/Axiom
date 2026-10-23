#include "axiom/runtime_primitives.hpp"
#include "axiom/crc32.hpp"
#include <iostream>
#include <stdexcept>
#include <string_view>

int main() {
    using namespace axiom::detail;
#ifdef AXIOM_RUNTIME_REWRITE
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
    std::cout << "CRC32 backend=" << (runtime_uses_axiom() ? "Axiom AOT" : "C++") << '\n';
}
