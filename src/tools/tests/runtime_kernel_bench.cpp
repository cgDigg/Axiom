#include "axiom/crc32.hpp"
#include "axiom/runtime_primitives.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <string>
#include <vector>
#include <stdexcept>

#ifdef AXIOM_RUNTIME_REWRITE
extern "C" std::int64_t axiom_cabi_Faxiom_vm_miniii(std::int64_t, std::int64_t);
extern "C" std::int64_t axiom_cabi_Faxiom_vm_byte_notii(std::int64_t);
extern "C" std::int64_t axiom_cabi_Faxiom_vm_crc32_stepiii(std::int64_t, std::int64_t);
extern "C" std::int64_t axiom_cabi_Faxiom_vm_compare_bytesiiii(std::int64_t, std::int64_t,
                                                               std::int64_t);
extern "C" std::int64_t axiom_cabi_Faxiom_vm_find_characteriiiiii(std::int64_t, std::int64_t,
                                                                  std::int64_t, std::int64_t,
                                                                  std::int64_t);
extern "C" std::int64_t axiom_cabi_Faxiom_vm_hex_digitii(std::int64_t);
extern "C" std::int64_t axiom_cabi_Faxiom_vm_utf8_widthii(std::int64_t);

namespace {
using Fn = std::int64_t (*)(std::int64_t);
volatile std::int64_t sink;

std::int64_t cpp_min(std::int64_t i) {
    return std::min(i, -i);
}

std::int64_t ax_min(std::int64_t i) {
    return axiom_cabi_Faxiom_vm_miniii(i, -i);
}

std::int64_t cpp_not(std::int64_t i) {
    return (i & 255) ^ 255;
}

std::int64_t ax_not(std::int64_t i) {
    return axiom_cabi_Faxiom_vm_byte_notii(i & 255);
}

std::int64_t cpp_hex(std::int64_t i) {
    i &= 255;
    return i >= 48 && i <= 57    ? i - 48
           : i >= 65 && i <= 70  ? i - 55
           : i >= 97 && i <= 102 ? i - 87
                                 : -1;
}

std::int64_t ax_hex(std::int64_t i) {
    return axiom_cabi_Faxiom_vm_hex_digitii(i & 255);
}

std::int64_t cpp_width(std::int64_t i) {
    i &= 255;
    return i < 128                ? 1
           : i >= 194 && i <= 223 ? 2
           : i >= 224 && i <= 239 ? 3
           : i >= 240 && i <= 244 ? 4
                                  : 0;
}

std::int64_t ax_width(std::int64_t i) {
    return axiom_cabi_Faxiom_vm_utf8_widthii(i & 255);
}

std::int64_t cpp_crc(std::int64_t i) {
    const auto seed = static_cast<std::uint32_t>(static_cast<std::uint64_t>(i) * 2654435761u);
    return axiom::detail::crc32_table[(seed ^ static_cast<unsigned>(i)) & 255] ^ (seed >> 8);
}

std::int64_t ax_crc(std::int64_t i) {
    const auto seed = static_cast<std::uint32_t>(static_cast<std::uint64_t>(i) * 2654435761u);
    return axiom_cabi_Faxiom_vm_crc32_stepiii(seed, i & 255);
}

std::int64_t ax_compare(std::int64_t i) {
    // Equal leading bytes, differing unsigned last byte.
    return axiom_cabi_Faxiom_vm_compare_bytesiiii((i & 255) << 24, 128LL << 24, 4);
}

std::int64_t cpp_compare_word(std::int64_t i) {
    return (i & 255) < 128 ? -1 : (i & 255) > 128 ? 1 : 0;
}

const std::string scan_text(512, 'x');

std::int64_t cpp_scan(std::int64_t i) {
    return scan_text.find(static_cast<char>((i & 1) ? 'y' : 'x')) == std::string::npos ? -1 : 0;
}

std::int64_t ax_scan(std::int64_t i) {
    const int pattern = (i & 1) ? 'y' : 'x';
    for (int index = 0; index < 512; index += 4) {
        const auto found = axiom_cabi_Faxiom_vm_find_characteriiiiii(0x78787878, 0, 4, pattern, 1);
        if (found >= 0)
            return index + (found & 3);
    }
    return -1;
}

void sample(const char *name, Fn cpp, Fn ax, bool check_only) {
    for (std::int64_t i = 0; i < 65536; ++i)
        if (cpp(i) != ax(i))
            throw std::runtime_error(std::string("kernel mismatch: ") + name);
    if (check_only)
        return;
    constexpr int count = 100000;
    std::vector<double> timings[2];
    std::int64_t checksum[2]{};
    // Alternate order to reduce temperature/order bias; median of seven samples.
    for (int round = 0; round < 7; ++round)
        for (int side = 0; side < 2; ++side) {
            const int which = (side + round) % 2;
            Fn function = which ? ax : cpp;
            const auto start = std::chrono::steady_clock::now();
            std::int64_t sum = 0;
            for (int i = 0; i < count; ++i)
                sum += function(i);
            sink = sum;
            checksum[which] = sum;
            timings[which].push_back(
                std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start)
                    .count() /
                count);
        }
    for (auto &values : timings)
        std::sort(values.begin(), values.end());
    if (checksum[0] != checksum[1])
        throw std::runtime_error("benchmark checksum mismatch");
    std::cout << name << ',' << timings[0][3] << ',' << timings[1][3] << ','
              << timings[1][3] / timings[0][3] << ',' << checksum[0] << '\n';
}
} // namespace
#endif
int main(int argc, char **) {
#ifdef AXIOM_RUNTIME_REWRITE
    try {
        const bool check = argc > 1;
        if (!check)
            std::cout << "kernel,cpp_ns,axiom_aot_ns,ratio,checksum\n";
        sample("min", cpp_min, ax_min, check);
        sample("byte_not", cpp_not, ax_not, check);
        sample("hex_digit", cpp_hex, ax_hex, check);
        sample("utf8_lead_width", cpp_width, ax_width, check);
        sample("crc32_step", cpp_crc, ax_crc, check);
        sample("compare_word", cpp_compare_word, ax_compare, check);
        sample("scan_512", cpp_scan, ax_scan, check);
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
#else
    (void)argc;
    std::cout << "Axiom kernels require a rewritten Release build\n";
#endif
    return 0;
}
