/*
 * Module: Implements native runtime ABI services, including dynamically
 * allocated values and the managed heap.
 */

#include "axiom/native_abi.h"
#include "axiom/dynamic_import.hpp"
#include "AxiomStd.hpp"
#include "axiom/math_intrinsics.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>
#include <unordered_map>

namespace {
/*
 * Tracks managed native allocations and their reachability information for
 * collection.
 */
struct ManagedHeap {
    struct Block {
        std::unique_ptr<std::uint64_t[]> words;
        std::size_t count;
        bool marked{};
    };

    std::uintptr_t stack_end{};
    const std::uint64_t *statics{};
    std::size_t static_count{}, bytes{}, threshold{65536};
    std::unordered_map<std::uintptr_t, Block> blocks;

    void collect(std::uintptr_t stack_start) {
        std::vector<Block *> work;
        auto mark = [&](std::uint64_t word) {
            const auto found = blocks.find(word);
            if (found != blocks.end() && !found->second.marked) {
                found->second.marked = true;
                work.push_back(&found->second);
            }
        };
        for (auto address = stack_start; address < stack_end; address += sizeof(std::uint64_t)) {
            std::uint64_t word{};
            std::memcpy(&word, reinterpret_cast<const void *>(address), sizeof(word));
            mark(word);
        }
        for (std::size_t index = 0; index < static_count; ++index)
            mark(statics[index]);
        while (!work.empty()) {
            const auto *block = work.back();
            work.pop_back();
            for (std::size_t index = 0; index < block->count; ++index)
                mark(block->words[index]);
        }
        std::erase_if(blocks, [&](auto &entry) {
            if (entry.second.marked)
                return false;
            bytes -= entry.second.count * sizeof(std::uint64_t);
            return true;
        });
        for (auto &[address, block] : blocks) {
            (void)address;
            block.marked = false;
        }
        threshold = std::max<std::size_t>(65536, bytes > SIZE_MAX / 2 ? SIZE_MAX : bytes * 2);
    }
};

thread_local std::unique_ptr<ManagedHeap> managed_heap;
} // namespace
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#define AXIOM_NATIVE_EXPORT extern "C" __declspec(dllexport)
#elif defined(__APPLE__)
#include <crt_externs.h>
#include <mach-o/dyld.h>
#include <dlfcn.h>
#define AXIOM_NATIVE_EXPORT extern "C" __attribute__((visibility("default")))
#else
#include <dlfcn.h>
#define AXIOM_NATIVE_EXPORT extern "C" __attribute__((visibility("default")))
#endif

#include "axiom/os_command.hpp"
#include "axiom/os_radom.hpp"
#include "axiom/os_sleep.hpp"
#include "axiom/crc32.hpp"
#include "axiom/binary_bytes.hpp"
#include "axiom/shifts.hpp"

// This entity library contains ordinary native operations, never AXBIN/VM code.
namespace {
using Argument = axiom_native_argument;
std::mutex allocation_mutex;
std::vector<std::unique_ptr<unsigned char[]>> allocations;
constexpr std::size_t allocation_limit = 64 * 1024 * 1024;
std::size_t allocated_bytes{};

void require(bool condition, const char *message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

/*
 * Allocate native storage through the runtime allocation boundary.
 */
void *allocate(std::size_t bytes) {
    require(bytes <= allocation_limit, "native allocation is too large");
    std::lock_guard lock(allocation_mutex);
    require(bytes <= allocation_limit - allocated_bytes, "native entity allocation limit exceeded");
    auto storage = std::make_unique<unsigned char[]>(bytes);
    auto *result = storage.get();
    allocations.push_back(std::move(storage));
    allocated_bytes += bytes;
    return result;
}

template <class Operation> std::uint64_t guarded(Operation operation) noexcept {
    try {
        return operation();
    } catch (const std::exception &error) {
        std::fprintf(stderr, "AOT runtime error: %s\n", error.what());
    } catch (...) {
        std::fputs("AOT runtime error: unknown native failure\n", stderr);
    }
    std::fflush(stderr);
    std::exit(1); // Exceptions must not unwind through generated assembly frames.
}

std::uint64_t pointer(const void *value) {
    return static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(value));
}

std::int64_t integer(const Argument &argument) {
    require(argument.tag == AXIOM_NATIVE_INT, "native integer argument required");
    return std::bit_cast<std::int64_t>(argument.value);
}

std::uint64_t integer_result(std::int64_t value) {
    return std::bit_cast<std::uint64_t>(value);
}

double number(const Argument &argument) {
    if (argument.tag == AXIOM_NATIVE_FLOAT) {
        return std::bit_cast<double>(argument.value);
    }
    return static_cast<double>(integer(argument));
}

std::string raw_text(const axiom_native_str *value, bool = true) {
    require(value != nullptr, "native str is null");
    require(value->size <= allocation_limit, "native string length is invalid");
    return {reinterpret_cast<const char *>(value + 1), static_cast<std::size_t>(value->size)};
}

std::string str(const Argument &argument) {
    require(argument.tag == AXIOM_NATIVE_STR, "native str argument required");
    return raw_text(reinterpret_cast<const axiom_native_str *>(argument.value));
}

axiom_native_object *object(const Argument &argument) {
    require(argument.tag == AXIOM_NATIVE_OBJECT && argument.value != 0,
            "native object argument required");
    return reinterpret_cast<axiom_native_object *>(argument.value);
}

axiom_native_member *members(axiom_native_object *value) {
    return reinterpret_cast<axiom_native_member *>(value + 1);
}

std::string text(const Argument &argument) {
    if (argument.tag == AXIOM_NATIVE_STR)
        return str(argument);
    auto *value = object(argument);
    require(value->member_count >= 1 && members(value)[0].tag == AXIOM_NATIVE_STR,
            "native string/file object is uninitialized");
    return raw_text(reinterpret_cast<const axiom_native_str *>(members(value)[0].value), false);
}

/*
 * Construct the ABI string representation with owned storage for its bytes.
 */
axiom_native_str *make_str(const std::string &value, bool = true) {
    require(value.size() <= allocation_limit - sizeof(axiom_native_str),
            "native string is too large");
    auto *result =
        static_cast<axiom_native_str *>(allocate(sizeof(axiom_native_str) + value.size()));
    result->size = value.size();
    std::memcpy(result + 1, value.data(), value.size());
    return result;
}

std::uint64_t make_string(const std::string &value) {
    auto *result = static_cast<axiom_native_string *>(allocate(sizeof(axiom_native_string)));
    result->header.member_count = 1;
    result->text = {pointer(make_str(value, false)), AXIOM_NATIVE_STR};
    return pointer(result);
}

axiom_native_list *list(const Argument &argument) {
    require(argument.tag == AXIOM_NATIVE_LIST && argument.value != 0,
            "native List argument required");
    auto *result = reinterpret_cast<axiom_native_list *>(argument.value);
    require(result->size <= result->capacity && result->capacity <= 65536,
            "invalid native List size/capacity");
    require(result->capacity == 0 || result->data != nullptr, "native List storage is null");
    return result;
}

/*
 * Build a native list representation from its ordered element values.
 */
axiom_native_list *make_list(const std::vector<std::uint64_t> &values) {
    require(values.size() <= 65536, "native List capacity exceeded");
    auto *result = static_cast<axiom_native_list *>(allocate(sizeof(axiom_native_list)));
    result->size = values.size();
    result->capacity = values.size();
    if (!values.empty()) {
        result->data =
            static_cast<std::uint64_t *>(allocate(values.size() * sizeof(std::uint64_t)));
        std::copy(values.begin(), values.end(), result->data);
    }
    return result;
}

std::filesystem::path file_path(const Argument &argument) {
    const auto value = text(argument);
    require(!value.empty() && value.find('\0') == std::string::npos,
            "file path is empty or contains NUL");
    return std::filesystem::path(std::u8string(value.begin(), value.end()));
}

std::string read_file(const Argument &argument) {
    std::ifstream stream(file_path(argument), std::ios::binary);
    require(static_cast<bool>(stream), "cannot read file");
    std::string result;
    char buffer[4096];
    while (stream.read(buffer, sizeof(buffer)) || stream.gcount()) {
        require(result.size() + static_cast<std::size_t>(stream.gcount()) <= allocation_limit,
                "file exceeds native allocation limit");
        result.append(buffer, static_cast<std::size_t>(stream.gcount()));
    }
    require(stream.eof(), "file read failed");
    return result;
}

std::uint64_t write_file(const Argument *args, bool append, bool binary) {
    std::string value;
    if (binary) {
        auto *bytes = list(args[1]);
        value.reserve(static_cast<std::size_t>(bytes->size));
        for (std::uint64_t index = 0; index < bytes->size; ++index) {
            require(bytes->data[index] <= 255, "byte value out of range");
            value.push_back(static_cast<char>(bytes->data[index]));
        }
    } else {
        value = text(args[1]);
    }
    std::ofstream stream(file_path(args[0]),
                         std::ios::binary | (append ? std::ios::app : std::ios::trunc));
    require(static_cast<bool>(stream), "cannot write file");
    stream.write(value.data(), static_cast<std::streamsize>(value.size()));
    stream.flush();
    require(static_cast<bool>(stream), "file write failed");
    return integer_result(static_cast<std::int64_t>(value.size()));
}

bool one_utf8_character(const std::string &value) {
    if (value.empty()) {
        return false;
    }
    const auto first = static_cast<unsigned char>(value[0]);
    const std::size_t size = first < 0x80                     ? 1
                             : first >= 0xc2 && first <= 0xdf ? 2
                             : first >= 0xe0 && first <= 0xef ? 3
                             : first >= 0xf0 && first <= 0xf4 ? 4
                                                              : 0;
    if (size != value.size() || size == 0) {
        return false;
    }
    for (std::size_t index = 1; index < size; ++index) {
        if ((static_cast<unsigned char>(value[index]) & 0xc0) != 0x80) {
            return false;
        }
    }
    const auto second = size > 1 ? static_cast<unsigned char>(value[1]) : 0;
    return !(first == 0xe0 && second < 0xa0) && !(first == 0xed && second >= 0xa0) &&
           !(first == 0xf0 && second < 0x90) && !(first == 0xf4 && second >= 0x90);
}

std::string value_text(const Argument &value) {
    switch (value.tag) {
    case AXIOM_NATIVE_INT:
        return std::to_string(integer(value));
    case AXIOM_NATIVE_FLOAT:
        return std::to_string(number(value));
    case AXIOM_NATIVE_BOOL:
        return value.value ? "true" : "false";
    case AXIOM_NATIVE_STR:
        return str(value);
    case AXIOM_NATIVE_OBJECT:
        return text(value);
    default:
        throw std::runtime_error("unsupported native conversion source");
    }
}

template <unsigned Target, bool Byte = false> std::uint64_t convert(const Argument *args) {
    const auto value = value_text(args[0]);
    if constexpr (Target == AXIOM_NATIVE_STR) {
        return pointer(make_str(value));
    } else if constexpr (Target == AXIOM_NATIVE_OBJECT) {
        return make_string(value);
    } else if constexpr (Target == AXIOM_NATIVE_BOOL) {
        return value == "true";
    } else if constexpr (Target == AXIOM_NATIVE_FLOAT) {
        return std::bit_cast<std::uint64_t>(std::stod(value));
    } else {
        const auto result = std::stoll(value);
        require(!Byte || (result >= 0 && result <= 255), "byte value out of range");
        return integer_result(result);
    }
}

std::vector<std::string> process_arguments() {
    std::vector<std::string> result;
#ifdef _WIN32
    int count{};
    auto **arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    require(arguments != nullptr, "cannot read process arguments");

    struct Cleanup {
        wchar_t **arguments;

        ~Cleanup() {
            LocalFree(arguments);
        }
    } cleanup{arguments};

    for (int index = 1; index < count; ++index) {
        const auto size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, arguments[index], -1,
                                              nullptr, 0, nullptr, nullptr);
        require(size > 0, "invalid UTF-16 process argument");
        std::string value(static_cast<std::size_t>(size), '\0');
        require(WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, arguments[index], -1,
                                    value.data(), size, nullptr, nullptr) != 0,
                "cannot convert process argument");
        value.pop_back();
        result.push_back(std::move(value));
    }
#elif defined(__APPLE__)
    const auto count = *_NSGetArgc();
    auto **arguments = *_NSGetArgv();
    for (int index = 1; index < count; ++index) {
        result.emplace_back(arguments[index]);
    }
#else
    std::ifstream stream("/proc/self/cmdline", std::ios::binary);
    require(static_cast<bool>(stream), "cannot read process arguments from /proc/self/cmdline");
    std::string value;
    bool executable = true;
    while (std::getline(stream, value, '\0')) {
        if (!executable) {
            result.push_back(value);
        }
        executable = false;
    }
#endif
    return result;
}

struct DynamicLibrary {
    std::filesystem::path path;
    void *handle{};

    ~DynamicLibrary() {
        if (handle) {
#ifdef _WIN32
            FreeLibrary(static_cast<HMODULE>(handle));
#else
            dlclose(handle);
#endif
        }
    }
};

void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

thread_local std::unordered_map<std::string, std::unique_ptr<DynamicLibrary>> dynamic_libraries;

DynamicLibrary &load_dynamic_library(const std::string &name, std::string alias,
                                     bool explicit_load) {
    require(!name.empty() && name.find('\0') == name.npos,
            "import() requires a non-empty library path without NUL bytes");
    std::filesystem::path path(name);
    // An AOT program already links AxiomStd. Locate that exact binary for
    // its extended C ABI, including SDKs found through the system loader.
    const bool standard_library = !explicit_load && alias == "__axiom_stdlib" &&
        (name == "AxiomStd.dll" || name == "libAxiomStd.so" || name == "libAxiomStd.dylib");
    if (standard_library) {
#ifdef _WIN32
        HMODULE module{};
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                  GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              reinterpret_cast<LPCWSTR>(&allocation_mutex), &module)) {
            std::vector<wchar_t> buffer(32768);
            const auto size = GetModuleFileNameW(module, buffer.data(), static_cast<DWORD>(buffer.size()));
            if (size && size < buffer.size())
                path = std::wstring(buffer.data(), size);
        }
#else
        Dl_info info{};
        if (dladdr(&allocation_mutex, &info) && info.dli_fname)
            path = info.dli_fname;
#endif
    }
    if (alias.empty()) {
        alias = path.stem().string();
        if ((path.extension() == ".so" || path.extension() == ".dylib") && alias.starts_with("lib"))
            alias.erase(0, 3);
    }
    require(axiom::detail::valid_dynamic_alias(alias), "import() alias must be an identifier");
    if (!explicit_load && !standard_library && dynamic_libraries.contains(alias))
        return *dynamic_libraries.at(alias);
    if (!path.is_absolute() && !std::filesystem::is_regular_file(path)) {
        std::filesystem::path executable;
#ifdef _WIN32
        std::vector<wchar_t> buffer(32768);
        const auto size =
            GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (size && size < buffer.size())
            executable = std::wstring(buffer.data(), size);
#elif defined(__APPLE__)
        std::uint32_t size{};
        _NSGetExecutablePath(nullptr, &size);
        std::vector<char> buffer(size);
        if (_NSGetExecutablePath(buffer.data(), &size) == 0)
            executable = buffer.data();
#else
        std::error_code error;
        executable = std::filesystem::read_symlink("/proc/self/exe", error);
#endif
        if (!executable.empty()) {
            for (const auto &directory :
                 {executable.parent_path(), executable.parent_path() / "std"}) {
                if (std::filesystem::is_regular_file(directory / path)) {
                    path = directory / path;
                    break;
                }
            }
        }
    }
    path = std::filesystem::weakly_canonical(std::filesystem::absolute(path));
    if (const auto found = dynamic_libraries.find(alias); found != dynamic_libraries.end()) {
        require(found->second->path == path,
                "dynamic import alias is already bound to another library: " + alias);
        return *found->second;
    }
    require(
        path.extension() == ".dll" || path.extension() == ".so" || path.extension() == ".dylib",
        "native AOT import() requires a native DLL/so/dylib; compile AXBIN libraries with AOT first");
    require(std::filesystem::is_regular_file(path), "dynamic library not found: " + path.string());
    auto library = std::make_unique<DynamicLibrary>();
    library->path = path;
#ifdef _WIN32
    library->handle = LoadLibraryW(path.c_str());
#else
    library->handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
    require(library->handle != nullptr, "cannot load dynamic library: " + path.string());
    auto &result = *library;
    dynamic_libraries.emplace(alias, std::move(library));
    return result;
}

template <class T> T dynamic_argument(const Argument &argument, const std::string &text_value) {
    if constexpr (std::is_same_v<T, const char *>)
        return text_value.c_str();
    else if constexpr (std::is_same_v<T, double>)
        return number(argument);
    else if constexpr (std::is_same_v<T, bool>) {
        require(argument.tag == AXIOM_NATIVE_BOOL, "dynamic bool argument required");
        return argument.value != 0;
    } else
        return static_cast<T>(integer(argument));
}

template <class R, class... Args, std::size_t... Indices>
std::uint64_t invoke_dynamic(void *function, const Argument *arguments,
                             const std::array<std::string, 4> &strings,
                             std::index_sequence<Indices...>) {
    const auto pointer_value = reinterpret_cast<R (*)(Args...)>(function);
    if constexpr (std::is_void_v<R>) {
        pointer_value(dynamic_argument<Args>(arguments[Indices], strings[Indices])...);
        return 0;
    } else {
        const auto value =
            pointer_value(dynamic_argument<Args>(arguments[Indices], strings[Indices])...);
        if constexpr (std::is_same_v<R, const char *>) {
            require(value != nullptr, "dynamic function returned a null str pointer");
            std::size_t size{};
            while (size <= allocation_limit && value[size] != '\0')
                ++size;
            require(size <= allocation_limit, "dynamic str result exceeds allocation limit");
            return pointer(make_str(std::string(value, size)));
        } else if constexpr (std::is_same_v<R, double>)
            return std::bit_cast<std::uint64_t>(value);
        else if constexpr (std::is_same_v<R, std::int64_t>)
            return integer_result(value);
        else
            return value;
    }
}

template <class R, class... Args>
std::uint64_t select_dynamic(void *function, const Argument *arguments, std::string_view codes,
                             const std::array<std::string, 4> &strings) {
    if (sizeof...(Args) == codes.size())
        return invoke_dynamic<R, Args...>(function, arguments, strings,
                                          std::index_sequence_for<Args...>{});
    if constexpr (sizeof...(Args) < 4) {
        switch (codes[sizeof...(Args)]) {
        case 'i':
            return select_dynamic<R, Args..., std::int64_t>(function, arguments, codes, strings);
        case 'y':
            return select_dynamic<R, Args..., std::uint8_t>(function, arguments, codes, strings);
        case 'f':
            return select_dynamic<R, Args..., double>(function, arguments, codes, strings);
        case 'b':
            return select_dynamic<R, Args..., bool>(function, arguments, codes, strings);
        case 's':
            return select_dynamic<R, Args..., const char *>(function, arguments, codes, strings);
        }
    }
    throw std::runtime_error("invalid dynamic native signature");
}
} // namespace

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_101(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        (void)load_dynamic_library(str(args[0]), {}, true);
        return 0;
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_102(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        (void)load_dynamic_library(str(args[0]), str(args[1]), true);
        return 0;
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_dynamic_call(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        auto &library = load_dynamic_library(str(args[0]), str(args[1]), false);
        const auto symbol = str(args[2]);
        auto codes = str(args[3]);
        require(!codes.empty() && codes.size() <= 5, "invalid dynamic native signature");
        const auto result = codes.back();
        codes.pop_back();
        void *function{};
#ifdef _WIN32
        function = reinterpret_cast<void *>(
            GetProcAddress(static_cast<HMODULE>(library.handle), symbol.c_str()));
#else
        function = dlsym(library.handle, symbol.c_str());
#endif
        require(function != nullptr, "dynamic shorthand symbol is not exported: " + symbol);
        std::array<std::string, 4> strings;
        for (std::size_t index = 0; index < codes.size(); ++index)
            if (codes[index] == 's')
                strings[index] = str(args[index + 4]);
        switch (result) {
        case 'i':
            return select_dynamic<std::int64_t>(function, args + 4, codes, strings);
        case 'y':
            return select_dynamic<std::uint8_t>(function, args + 4, codes, strings);
        case 'f':
            return select_dynamic<double>(function, args + 4, codes, strings);
        case 'b':
            return select_dynamic<bool>(function, args + 4, codes, strings);
        case 's':
            return select_dynamic<const char *>(function, args + 4, codes, strings);
        case 'v':
            return select_dynamic<void>(function, args + 4, codes, strings);
        }
        throw std::runtime_error("invalid dynamic native result signature");
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_2(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        const auto value = text(args[0]);
        const auto index = integer(args[1]);
        require(index >= 0 && static_cast<std::size_t>(index) < value.size(),
                "string index out of bounds");
        return pointer(make_str(value.substr(static_cast<std::size_t>(index), 1)));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_3(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return make_string(text(args[0]) + text(args[1]));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_6(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return make_string(std::to_string(integer(args[0])));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_7(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        auto *self = object(args[0]);
        require(self->member_count >= 1, "file object has no path storage");
        members(self)[0] = {pointer(make_str(str(args[1]))), AXIOM_NATIVE_STR};
        std::ofstream stream(file_path(args[0]), std::ios::app);
        require(static_cast<bool>(stream), "cannot initialize file");
        return std::uint64_t{0};
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_8(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return make_string(read_file(args[0]));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_9(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return write_file(args, true, false);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_10(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return write_file(args, false, false);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_11(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return integer_result(
            static_cast<std::int64_t>(std::filesystem::file_size(file_path(args[0]))));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_12(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return static_cast<std::uint64_t>(read_file(args[0]).find('\0') != std::string::npos);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_13(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        const auto value = read_file(args[0]);
        std::vector<std::uint64_t> bytes;
        bytes.reserve(value.size());
        for (const unsigned char item : value) {
            bytes.push_back(item);
        }
        return pointer(make_list(bytes));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_14(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return write_file(args, true, true);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_15(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return write_file(args, false, true);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_16(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        const auto value = text(args[0]);
        std::cout.write(value.data(), static_cast<std::streamsize>(value.size()));
        std::cout.flush();
        require(static_cast<bool>(std::cout), "output failed");
        return integer_result(static_cast<std::int64_t>(value.size()));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_17(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        std::cout << text(args[0]);
        std::cout.flush();
        std::string value;
        std::getline(std::cin, value);
        require(!std::cin.bad(), "input failed");
        return make_string(value);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_18(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        const auto value = integer(args[0]);
        require(value != INT64_MIN, "int value out of range");
        return integer_result(value < 0 ? -value : value);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_19(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return std::bit_cast<std::uint64_t>(std::sqrt(number(args[0])));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_20(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return std::bit_cast<std::uint64_t>(std::pow(number(args[0]), number(args[1])));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_21(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return integer_result(std::min(integer(args[0]), integer(args[1])));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_22(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return integer_result(std::max(integer(args[0]), integer(args[1])));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_23(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return pointer(make_str(std::to_string(integer(args[0]))));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_24(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return integer_result(std::stoll(str(args[0])));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_25(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return std::bit_cast<std::uint64_t>(std::stod(str(args[0])));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_26(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_FLOAT>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_27(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_STR>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_28(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_BOOL>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_29(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        const auto value = integer(args[0]);
        require(value >= 0 && value <= 255, "byte value out of range");
        return integer_result(value);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_30(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_OBJECT>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_31(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_INT>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_32(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_STR>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_33(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_BOOL>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_34(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_INT, true>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_35(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_OBJECT>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_36(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_INT>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_37(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_FLOAT>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_38(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_BOOL>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_39(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_INT, true>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_40(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_OBJECT>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_41(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_INT>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_42(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_FLOAT>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_43(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_STR>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_44(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_INT, true>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_45(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_OBJECT>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_46(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return integer_result(integer(args[0]));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_47(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_FLOAT>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_48(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_STR>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_49(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_BOOL>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_50(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_OBJECT>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_51(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_INT>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_52(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_FLOAT>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_53(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_STR>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_54(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_BOOL>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_55(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return convert<AXIOM_NATIVE_INT, true>(args);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_56(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return std::bit_cast<std::uint64_t>(std::sin(number(args[0])));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_57(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return std::bit_cast<std::uint64_t>(std::cos(number(args[0])));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_59(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        auto value = text(args[0]);
        for (char &item : value) {
            item = static_cast<char>(std::toupper(static_cast<unsigned char>(item)));
        }
        return make_string(value);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_60(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        auto value = text(args[0]);
        for (char &item : value) {
            item = static_cast<char>(std::tolower(static_cast<unsigned char>(item)));
        }
        return make_string(value);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_61(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        const auto value = text(args[0]);
        const auto separator = text(args[1]);
        require(one_utf8_character(separator),
                "string.cut separator must contain exactly one character");
        std::vector<std::uint64_t> pieces;
        std::size_t begin{};
        for (;;) {
            const auto end = value.find(separator, begin);
            pieces.push_back(
                make_string(value.substr(begin, end == std::string::npos ? end : end - begin)));
            if (end == std::string::npos) {
                break;
            }
            begin = end + separator.size();
        }
        return pointer(make_list(pieces));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_62(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        (void)args;
        std::vector<std::uint64_t> values;
        for (const auto &argument : process_arguments()) {
            values.push_back(pointer(make_str(argument)));
        }
        return pointer(make_list(values));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_63(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        (void)args;
#ifdef _WIN32
        return pointer(make_str("windows"));
#elif defined(__APPLE__)
        return pointer(make_str("macos"));
#elif defined(__linux__)
        return pointer(make_str("linux"));
#else
        return pointer(make_str("unknown"));
#endif
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_64(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return integer_result(axiom::detail::os_command(str(args[0])));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_65(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return integer_result(axiom::detail::os_radom(integer(args[0])));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_66(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        axiom::detail::os_sleep(integer(args[0]));
        return 0;
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_67(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        const auto *bytes = list(args[0]);
        const auto result = axiom::detail::crc32_ieee(static_cast<std::size_t>(bytes->size),
                                                      [&](std::size_t index) {
                                                          return bytes->data[index];
                                                      });
        return integer_result(static_cast<std::int64_t>(result));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_68(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        const auto value = text(args[0]);
        require(value.size() <= 65536, "string.bytes exceeds List<byte> capacity of 65536");
        std::vector<std::uint64_t> bytes;
        bytes.reserve(value.size());
        for (const unsigned char byte : value)
            bytes.push_back(byte);
        return pointer(make_list(bytes));
    });
}

namespace {
template <unsigned Id> std::uint64_t binary_conversion(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        using namespace axiom::detail;
        if constexpr (Id >= 69 && Id <= 73) {
            BinaryBytes bytes;
            if constexpr (Id == 69)
                bytes = encode_int(integer(args[0]));
            if constexpr (Id == 70) {
                require(args[0].tag == AXIOM_NATIVE_FLOAT, "binary float argument required");
                bytes = encode_float(std::bit_cast<double>(args[0].value));
            }
            if constexpr (Id == 71) {
                require(args[0].tag == AXIOM_NATIVE_BOOL && args[0].value <= 1,
                        "binary bool must be 0 or 1");
                bytes = {args[0].value};
            }
            if constexpr (Id == 72) {
                const auto value = integer(args[0]);
                require(value >= 0 && value <= 255, "byte value outside 0..255");
                bytes = {static_cast<std::uint64_t>(value)};
            }
            if constexpr (Id == 73)
                bytes = encode_text(str(args[0]));
            return pointer(make_list(bytes));
        } else {
            const auto *input = list(args[0]);
            BinaryBytes bytes;
            bytes.reserve(static_cast<std::size_t>(input->size));
            for (std::uint64_t index = 0; index < input->size; ++index)
                bytes.push_back(input->data[index]);
            if constexpr (Id == 74)
                return integer_result(decode_int(bytes));
            if constexpr (Id == 75)
                return std::bit_cast<std::uint64_t>(decode_float(bytes));
            if constexpr (Id == 76)
                return decode_single(bytes, true);
            if constexpr (Id == 77)
                return integer_result(static_cast<std::int64_t>(decode_single(bytes)));
            if constexpr (Id == 78)
                return pointer(make_str(decode_text(bytes)));
            if constexpr (Id == 79)
                return make_string(decode_text(bytes));
        }
    });
}
} // namespace

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_69(const Argument *args) noexcept {
    return binary_conversion<69>(args);
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_70(const Argument *args) noexcept {
    return binary_conversion<70>(args);
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_71(const Argument *args) noexcept {
    return binary_conversion<71>(args);
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_72(const Argument *args) noexcept {
    return binary_conversion<72>(args);
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_73(const Argument *args) noexcept {
    return binary_conversion<73>(args);
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_74(const Argument *args) noexcept {
    return binary_conversion<74>(args);
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_75(const Argument *args) noexcept {
    return binary_conversion<75>(args);
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_76(const Argument *args) noexcept {
    return binary_conversion<76>(args);
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_77(const Argument *args) noexcept {
    return binary_conversion<77>(args);
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_78(const Argument *args) noexcept {
    return binary_conversion<78>(args);
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_79(const Argument *args) noexcept {
    return binary_conversion<79>(args);
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_81(const Argument *args) noexcept {
    return guarded([&] {
        return integer_result(
            message_box(str(args[0]).c_str(), str(args[1]).c_str(), integer(args[2])));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_82(const Argument *) noexcept {
    return guarded([&] {
        return pointer(make_str(system_error()));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_83(const Argument *args) noexcept {
    return guarded([&] {
        return pointer(make_str(config_get(str(args[0]).c_str(), str(args[1]).c_str(),
                                           str(args[2]).c_str(), str(args[3]).c_str())));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_84(const Argument *args) noexcept {
    return guarded([&] {
        return integer_result(config_int(str(args[0]).c_str(), str(args[1]).c_str(),
                                         str(args[2]).c_str(), integer(args[3])));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_85(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        require(args[3].tag == AXIOM_NATIVE_BOOL, "bool argument required");
        return config_bool(str(args[0]).c_str(), str(args[1]).c_str(), str(args[2]).c_str(),
                           args[3].value != 0);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_86(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return config_set(str(args[0]).c_str(), str(args[1]).c_str(), str(args[2]).c_str(),
                          str(args[3]).c_str());
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_87(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return config_set_int(str(args[0]).c_str(), str(args[1]).c_str(), str(args[2]).c_str(),
                              integer(args[3]));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_88(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        require(args[3].tag == AXIOM_NATIVE_BOOL, "bool argument required");
        return config_set_bool(str(args[0]).c_str(), str(args[1]).c_str(), str(args[2]).c_str(),
                               args[3].value != 0);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_89(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return config_has(str(args[0]).c_str(), str(args[1]).c_str(), str(args[2]).c_str());
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_90(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return config_erase(str(args[0]).c_str(), str(args[1]).c_str(), str(args[2]).c_str());
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_str_concat(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return pointer(make_str(str(args[0]) + str(args[1])));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_91(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return path_exists(str(args[0]).c_str());
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_92(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return path_is_file(str(args[0]).c_str());
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_93(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return path_is_dir(str(args[0]).c_str());
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_94(const Argument *args) noexcept {
    return guarded([&] {
        return pointer(make_str(path_filename(str(args[0]).c_str())));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_95(const Argument *args) noexcept {
    return guarded([&] {
        return pointer(make_str(path_parent(str(args[0]).c_str())));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_96(const Argument *args) noexcept {
    return guarded([&] {
        return pointer(make_str(path_join(str(args[0]).c_str(), str(args[1]).c_str())));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_97(const Argument *args) noexcept {
    return guarded([&] {
        return pointer(make_str(path_extension(str(args[0]).c_str())));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_98(const Argument *args) noexcept {
    return guarded([&] {
        return pointer(make_str(path_stem(str(args[0]).c_str())));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_99(const Argument *args) noexcept {
    return guarded([&] {
        return pointer(make_str(path_absolute(str(args[0]).c_str())));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_100(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return path_is_absolute(str(args[0]).c_str());
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_str_compare(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        const auto left = str(args[0]);
        const auto right = str(args[1]);
        return std::bit_cast<std::uint64_t>(static_cast<std::int64_t>(left.compare(right)));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_null_reference(const Argument *) noexcept {
    std::fputs("NullReferenceException: cannot use None as a value\n", stderr);
    std::exit(EXIT_FAILURE);
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_gc_begin(const Argument *args) noexcept {
    try {
        if (managed_heap)
            return 0;
        auto heap = std::make_unique<ManagedHeap>();
        heap->stack_end = args[0].value;
        heap->statics = reinterpret_cast<const std::uint64_t *>(args[1].value);
        heap->static_count = args[2].value;
        managed_heap = std::move(heap);
        return 1;
    } catch (...) {
        return 0;
    }
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_gc_allocate(const Argument *args) noexcept {
    try {
        if (!managed_heap)
            return 0;
        auto &heap = *managed_heap;
        const auto size = args[0].value;
        if (size == 0 || size > 1048576)
            return 0;
        if (heap.bytes >= heap.threshold)
            heap.collect(args[1].value);
        const auto count = static_cast<std::size_t>((size + 7) / 8);
        auto words = std::make_unique<std::uint64_t[]>(count);
        const auto address = reinterpret_cast<std::uintptr_t>(words.get());
        heap.blocks.emplace(address, ManagedHeap::Block{std::move(words), count});
        heap.bytes += count * sizeof(std::uint64_t);
        return address;
    } catch (...) {
        return 0;
    }
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_gc_end(const Argument *) noexcept {
    managed_heap.reset();
    return 0;
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_string_at(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        const auto value = text(args[0]);
        const auto index = integer(args[1]);
        require(index >= 0 && static_cast<std::size_t>(index) < value.size(),
                "string index out of bounds");
        return make_string(value.substr(static_cast<std::size_t>(index), 1));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_80(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        auto *self = object(args[0]);
        require(self->member_count >= 1, "native string object has no text member");
        const auto value = integer(args[1]);
        (void)integer_result(value);
        members(self)[0] = {pointer(make_str(std::to_string(value))), AXIOM_NATIVE_STR};
        return 0;
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_str_shl(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return pointer(make_str(axiom::detail::shifted_str(str(args[0]), integer(args[1]), true)));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_str_shr(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return pointer(make_str(axiom::detail::shifted_str(str(args[0]), integer(args[1]), false)));
    });
}

// Canonical scalar text API. IDs are appended; legacy object-string IDs are unchanged.
AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_103(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        auto value = str(args[0]);
        for (auto &item : value)
            item = static_cast<char>(std::toupper(static_cast<unsigned char>(item)));
        return pointer(make_str(value));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_104(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        auto value = str(args[0]);
        for (auto &item : value)
            item = static_cast<char>(std::tolower(static_cast<unsigned char>(item)));
        return pointer(make_str(value));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_105(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        const auto value = str(args[0]);
        const auto separator = str(args[1]);
        require(one_utf8_character(separator),
                "str.cut separator must contain exactly one character");
        std::vector<std::uint64_t> pieces;
        std::size_t begin{};
        for (;;) {
            const auto end = value.find(separator, begin);
            pieces.push_back(pointer(
                make_str(value.substr(begin, end == std::string::npos ? end : end - begin))));
            if (end == std::string::npos)
                break;
            begin = end + separator.size();
        }
        return pointer(make_list(pieces));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_106(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        const auto value = str(args[0]);
        std::vector<std::uint64_t> bytes(value.begin(), value.end());
        for (auto &item : bytes)
            item &= 255;
        return pointer(make_list(bytes));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_107(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return integer_result(static_cast<std::int64_t>(str(args[0]).size()));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_108(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        const auto value = str(args[0]);
        const auto index = integer(args[1]);
        require(index >= 0 && static_cast<std::size_t>(index) < value.size(),
                "str index out of bounds");
        return pointer(make_str(value.substr(static_cast<std::size_t>(index), 1)));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_109(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return pointer(make_str(std::to_string(integer(args[0]))));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_110(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return pointer(make_str(str(args[0]) + str(args[1])));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_111(const Argument *args) noexcept {
    return axiom_native_builtin_16(args);
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_112(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        std::cout << str(args[0]) << std::flush;
        std::string value;
        std::getline(std::cin, value);
        return pointer(make_str(value));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_113(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return pointer(make_str(read_file(args[0])));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_114(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return write_file(args, true, false);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_115(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return write_file(args, false, false);
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_116(const Argument *args) noexcept {
    return guarded([&]() -> std::uint64_t {
        return pointer(make_str(str(args[0])));
    });
}

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_117(const Argument *) noexcept {
    return guarded([&]() -> std::uint64_t {
        return pointer(make_str(""));
    });
}

// Libm primitives are native bytecode operations. Keep their existing C
// exports available to external callers and use the same kernels for AOT.
#define DEFINE_MATH_UNARY(name, function, id, runtime_id) \
AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_##runtime_id(const Argument *args) noexcept { \
    return guarded([&]() -> std::uint64_t { \
        return std::bit_cast<std::uint64_t>(axmath_##name(number(args[0]))); \
    }); \
}
AXIOM_MATH_UNARY_INTRINSICS(DEFINE_MATH_UNARY)
#undef DEFINE_MATH_UNARY

#define DEFINE_MATH_BINARY(name, function, id, runtime_id) \
AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_##runtime_id(const Argument *args) noexcept { \
    return guarded([&]() -> std::uint64_t { \
        return std::bit_cast<std::uint64_t>(axmath_##name(number(args[0]), number(args[1]))); \
    }); \
}
AXIOM_MATH_BINARY_INTRINSICS(DEFINE_MATH_BINARY)
#undef DEFINE_MATH_BINARY

AXIOM_NATIVE_EXPORT std::uint64_t axiom_native_builtin_143(const Argument *) noexcept {
    return guarded([]() -> std::uint64_t {
        return integer_result(axdatetime_time());
    });
}
