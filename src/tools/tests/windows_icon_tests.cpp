#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

static std::uint32_t read(const unsigned char *data, unsigned count) {
    std::uint32_t value = 0;
    for (unsigned i = 0; i < count; ++i) {
        value |= static_cast<std::uint32_t>(data[i]) << (i * 8);
    }
    return value;
}

int wmain(int argc, wchar_t **argv) {
    if (argc != 3) {
        return 2;
    }
    std::ifstream input(std::filesystem::path(argv[2]), std::ios::binary);
    const std::vector<unsigned char> icon{std::istreambuf_iterator<char>(input), {}};
    if (icon.size() < 6 || read(icon.data(), 4) != 65536) {
        return 3;
    }
    const auto count = read(icon.data() + 4, 2);
    if (!count || icon.size() < 6 + count * 16) {
        return 4;
    }
    const auto module = LoadLibraryExW(argv[1], nullptr, LOAD_LIBRARY_AS_DATAFILE);
    if (!module) {
        return 5;
    }
    const auto group = FindResourceW(module, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(14));
    const auto *data =
        group ? static_cast<const unsigned char *>(LockResource(LoadResource(module, group)))
              : nullptr;
    bool valid = data && SizeofResource(module, group) == 6 + count * 14 &&
                 read(data, 4) == 65536 && read(data + 4, 2) == count;
    for (std::uint32_t i = 0; valid && i < count; ++i) {
        const auto *entry = icon.data() + 6 + i * 16;
        const auto *compiled = data + 6 + i * 14;
        const auto size = read(entry + 8, 4);
        const auto offset = read(entry + 12, 4);
        const auto id = static_cast<WORD>(read(compiled + 12, 2));
        const auto image = FindResourceW(module, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(3));
        const auto *bytes =
            image ? static_cast<const unsigned char *>(LockResource(LoadResource(module, image)))
                  : nullptr;
        valid = offset <= icon.size() && size <= icon.size() - offset && bytes &&
                SizeofResource(module, image) == size && std::equal(entry, entry + 12, compiled) &&
                std::equal(icon.begin() + offset, icon.begin() + offset + size, bytes);
    }
    FreeLibrary(module);
    if (!valid) {
        std::cerr << "Executable icon does not match source ICO\n";
    }
    return valid ? 0 : 1;
}
