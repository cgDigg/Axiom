#include "axiom/aot.hpp"
#include "axiom/crc32.hpp"
#include "axiom/language.hpp"
#include "axiom/native_abi.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {
void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

std::uint32_t reference_crc(const std::vector<std::uint64_t> &input) {
    std::uint32_t crc = UINT32_MAX;
    for (auto byte : input) {
        crc ^= static_cast<std::uint32_t>(byte);
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1u) ? UINT32_C(0xedb88320) : 0u);
    }
    return crc ^ UINT32_MAX;
}

std::shared_ptr<axiom::ArrayValue> vm_bytes(const std::vector<std::uint64_t> &input) {
    auto result = std::make_shared<axiom::ArrayValue>();
    for (auto byte : input)
        result->elements.emplace_back(static_cast<std::int64_t>(byte));
    return result;
}

std::shared_ptr<axiom::ObjectValue> vm_string(const std::string &text) {
    auto result = std::make_shared<axiom::ObjectValue>();
    result->type_name = "string";
    result->native_state = text;
    return result;
}

void byte_result(const std::shared_ptr<axiom::ArrayValue> &actual, const std::string &expected) {
    require(actual && actual->elements.size() == expected.size(), "string byte length mismatch");
    for (std::size_t index = 0; index < expected.size(); ++index)
        require(std::get<std::int64_t>(actual->elements[index]) ==
                    static_cast<unsigned char>(expected[index]),
                "string bytes were truncated, signed or re-encoded");
}

struct NativeString {
    std::vector<unsigned char> storage;
    axiom_native_string object{};

    explicit NativeString(const std::string &input)
        : storage(sizeof(axiom_native_str) + input.size()) {
        auto *text = reinterpret_cast<axiom_native_str *>(storage.data());
        text->size = input.size();
        std::memcpy(text + 1, input.data(), input.size());
        object.header.member_count = 1;
        object.text = {static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(text)),
                       AXIOM_NATIVE_STR};
    }
};

class Library {
  public:
    explicit Library(const std::filesystem::path &path) {
#ifdef _WIN32
        handle_ = LoadLibraryW(path.c_str());
#else
        handle_ = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
        require(handle_ != nullptr, "cannot load CRC32 AOT library");
    }

    ~Library() {
#ifdef _WIN32
        FreeLibrary(handle_);
#else
        dlclose(handle_);
#endif
    }

    std::int64_t checksum(const axiom_native_list &input) {
        return reinterpret_cast<std::int64_t (*)(const axiom_native_list *)>(
            symbol("_Fchecksumyli"))(&input);
    }

    axiom_native_list *bytes(const axiom_native_string &input, bool converter = false) {
        return reinterpret_cast<axiom_native_list *(*)(const axiom_native_string *)>(
            symbol(converter ? "_Fconvertstringyl" : "_Fbytesstringyl"))(&input);
    }

  private:
    void *symbol(const char *name) {
#ifdef _WIN32
        auto pointer = reinterpret_cast<void *>(GetProcAddress(handle_, name));
#else
        auto pointer = dlsym(handle_, name);
#endif
        require(pointer != nullptr, std::string("CRC32 test export missing: ") + name);
        return pointer;
    }
#ifdef _WIN32
    HMODULE handle_{};
#else
    void *handle_{};
#endif
};

int run(const std::filesystem::path &executable, const std::vector<std::string> &arguments = {}) {
#ifdef _WIN32
    auto command = L"\"" + executable.wstring() + L"\"";
    for (const auto &argument : arguments) {
        const auto path = std::filesystem::path(std::u8string(argument.begin(), argument.end()));
        command += L" \"" + path.wstring() + L"\"";
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    require(CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE,
                           CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process) != FALSE,
            "cannot start CRC32 AOT test");
    const auto waited = WaitForSingleObject(process.hProcess, 10000);
    if (waited != WAIT_OBJECT_0)
        TerminateProcess(process.hProcess, 1);
    DWORD status{};
    const auto queried = GetExitCodeProcess(process.hProcess, &status);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    require(waited == WAIT_OBJECT_0 && queried != FALSE, "CRC32 AOT test timed out");
    return static_cast<int>(status);
#else
    const auto child = fork();
    require(child >= 0, "cannot fork CRC32 AOT test");
    if (child == 0) {
        std::vector<std::string> values{executable.string()};
        values.insert(values.end(), arguments.begin(), arguments.end());
        std::vector<char *> pointers;
        for (auto &value : values)
            pointers.push_back(value.data());
        pointers.push_back(nullptr);
        execv(executable.c_str(), pointers.data());
        _exit(127);
    }
    int status{};
    require(waitpid(child, &status, 0) == child, "cannot wait for CRC32 AOT test");
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

void reject(const std::string &source) {
    try {
        (void)axiom::compile_source(source);
    } catch (const axiom::SourceError &) {
        return;
    }
    throw std::runtime_error("invalid CRC32/bytes source was accepted: " + source);
}
} // namespace

int main(int argc, char **argv) {
    namespace fs = std::filesystem;
    // Invalid entity ABI values are isolated: the guarded native runtime exits.
    if (argc >= 4 && std::string(argv[1]) == "--invalid-native") {
        Library library(argv[2]);
        if (std::string(argv[3]) == "string") {
            NativeString input(std::string(65537, 'x'));
            (void)library.bytes(input.object);
        } else {
            std::uint64_t value = 256;
            axiom_native_list input{1, 1, &value};
            (void)library.checksum(input);
        }
        return 0;
    }
    const auto directory =
        fs::temp_directory_path() /
        ("axiom_crc32_" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        fs::create_directories(directory);
        std::vector<std::vector<std::uint64_t>> vectors{
            {}, {49, 50, 51, 52, 53, 54, 55, 56, 57}, {65, 0, 66}, {128, 255, 0}};
        std::vector<std::uint64_t> all(256), full(65536);
        for (std::size_t index = 0; index < full.size(); ++index)
            full[index] = index & 255;
        std::copy_n(full.begin(), all.size(), all.begin());
        vectors.push_back(all);
        vectors.push_back(full);
        const std::uint32_t expected[]{0,           3421780262u, 382410329u,
                                       2370846688u, 688229491u,  2971526817u};
        for (std::size_t index = 0; index < vectors.size(); ++index) {
            auto &bytes = vectors[index];
            require(reference_crc(bytes) == expected[index], "CRC32 reference vector mismatch");
            require(axiom::detail::crc32_ieee(bytes.size(),
                                              [&](std::size_t i) {
                                                  return bytes[i];
                                              }) == expected[index],
                    "table-based CRC32 disagrees with reference");
        }
        const auto fixture = fs::path(AXIOM_TEST_SOURCE_DIR) / "tools/tests/crc32.ax";
        const auto artifacts = axiom::compile_library_file(fixture);
        auto program =
            axiom::bytecode::decode(axiom::bytecode::encode(axiom::compile_file(fixture)));
        for (const auto &[symbol, id] : {std::pair{"_Cstring_____Finitsi", 0u},
                                         {"_Cstring_____Fsizei", 1u},
                                         {"_NI_Ccpp_____Fcrc32yli", 67u},
                                         {"_Cstring_____Fbytesyl", 68u},
                                         {"_NI_Cobject_____Fstring_bytesstringyl", 68u}}) {
            auto function = std::find_if(program.functions.begin(), program.functions.end(),
                                         [&](const auto &item) {
                                             return item.symbol == symbol;
                                         });
            require(function != program.functions.end() && function->flags == (0x80000000u | id),
                    std::string("builtin ID/signature changed: ") + symbol);
        }
        axiom::VirtualMachine vm(program);
        require(std::get<std::int64_t>(vm.call("main")) == 42, "CRC32 language fixture failed");
        for (std::size_t index = 0; index < vectors.size(); ++index) {
            auto input = vm_bytes(vectors[index]);
            const auto before = input->elements;
            require(std::get<std::int64_t>(vm.call("checksum", {input})) == expected[index],
                    "VM CRC32 mismatch");
            require(input->elements == before, "CRC32 modified its input");
        }
        for (const auto &text : {std::string{}, std::string("A\0B", 3), std::string("\xe6\xb1\x89"),
                                 std::string(65536, 'x')}) {
            auto input = vm_string(text);
            auto a = std::get<std::shared_ptr<axiom::ArrayValue>>(vm.call("bytes", {input}));
            auto b = std::get<std::shared_ptr<axiom::ArrayValue>>(vm.call("convert", {input}));
            byte_result(a, text);
            byte_result(b, text);
            require(a != b, "string conversion must return a fresh list");
            if (!text.empty())
                a->elements[0] = std::int64_t{1};
            byte_result(b, text);
            require(input->native_state == text, "byte list aliased source string");
        }
        for (const auto &bad : {axiom::Value{std::int64_t{-1}}, axiom::Value{std::int64_t{256}},
                                axiom::Value{true}, axiom::Value{std::string("x")}}) {
            auto input = std::make_shared<axiom::ArrayValue>();
            input->elements.push_back(bad);
            bool rejected{};
            try {
                (void)vm.call("checksum", {input});
            } catch (const axiom::SourceError &) {
                rejected = true;
            }
            require(rejected, "VM accepted a non-byte list element");
        }
        bool too_long{};
        try {
            (void)vm.call("bytes", {vm_string(std::string(65537, 'x'))});
        } catch (const axiom::SourceError &) {
            too_long = true;
        }
        require(too_long, "string byte conversion exceeded List capacity");
        auto oversized = std::make_shared<axiom::ArrayValue>();
        oversized->elements.assign(65537, std::int64_t{0});
        bool crc_too_long{};
        try {
            (void)vm.call("checksum", {oversized});
        } catch (const axiom::SourceError &) {
            crc_too_long = true;
        }
        require(crc_too_long, "CRC32 accepted an oversized host list");
        for (const auto *body :
             {"return cpp::crc32();", "return cpp::crc32(1);", "return cpp::crc32(\"x\");",
              "value x:List<int>; return cpp::crc32(x);",
              "value x:List<byte>; return cpp::crc32(x, x);", "return string::bytes();",
              "return object::string_bytes(\"x\");",
              "value x:byte[1]; x[0] = 0; return cpp::crc32(x);"})
            reject(std::string("import cpp; import std; func main:int() { ") + body + " }");
        reject(
            "import cpp; func f:const int(x:List<byte>) { return cpp::crc32(x); } func main:int() { return 0; }");
        const auto assembly_text = axiom::generate_aot(program).assembly;
        require(assembly_text.find("axiom_native_builtin_67") != std::string::npos &&
                    assembly_text.find("axiom_native_builtin_68") != std::string::npos,
                "new native builtin calls missing");
        require(assembly_text.find("axiom_aot_execute") == std::string::npos,
                "CRC32 must not use VM AOT");
        if (argc >= 3) {
            const auto binary = directory / "crc32.axbin";
            auto assembly = directory / "crc32";
            assembly.replace_extension(
                axiom::assembly_file_extension(axiom::configured_assembly_syntax()));
            auto object = directory / "crc32";
            object.replace_extension(axiom::object_file_extension());
#ifdef _WIN32
            const auto executable = directory / "crc32.exe";
            const auto library_path = directory / "crc32.dll";
#elif defined(__APPLE__)
            const auto executable = directory / "app";
            const auto library_path = directory / "crc32.dylib";
#else
            const auto executable = directory / "app";
            const auto library_path = directory / "crc32.so";
#endif
            const axiom::AotToolchain tools{argv[1], argv[2], axiom::AotToolchainFlavor::system};
            axiom::bytecode::write_file(program, binary);
            axiom::build_aot(binary, assembly, object, executable, tools);
            require(run(executable) == 42, "native CRC32 fixture failed");
            axiom::bytecode::write_file(artifacts.program, binary);
            std::ofstream(directory / "crc32.symbol") << artifacts.symbols;
            axiom::build_aot(binary, assembly, object, library_path, tools, true);
            {
                Library library(library_path);
                for (std::size_t index = 0; index < vectors.size(); ++index) {
                    auto input = vectors[index];
                    axiom_native_list list{input.size(), input.size(),
                                           input.empty() ? nullptr : input.data()};
                    require(library.checksum(list) == expected[index], "native CRC32 mismatch");
                    require(input == vectors[index], "native CRC32 modified input");
                }
                for (const auto &text : {std::string{}, std::string("A\0B", 3),
                                         std::string("\xe6\xb1\x89"), std::string(65536, 'x')}) {
                    NativeString input(text);
                    auto *a = library.bytes(input.object);
                    auto *b = library.bytes(input.object, true);
                    require(a && b && a != b && a->size == text.size() && b->size == text.size(),
                            "native byte list shape incorrect");
                    for (std::size_t index = 0; index < text.size(); ++index)
                        require(a->data[index] == static_cast<unsigned char>(text[index]) &&
                                    a->data[index] == b->data[index],
                                "native UTF-8/NUL byte conversion failed");
                    if (!text.empty())
                        a->data[0] = 1;
                    if (!text.empty())
                        require(b->data[0] == static_cast<unsigned char>(text[0]),
                                "native lists share storage");
                }
            }
            const auto test_executable = fs::absolute(argv[0]);
            for (const auto *mode : {"list", "string"})
                require(run(test_executable, {"--invalid-native", library_path.string(), mode}) ==
                            1,
                        "native input guard failed");
        }
        fs::remove_all(directory);
        std::cout << "CRC32 and string.bytes regression passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\nArtifacts kept in " << directory << '\n';
        return 1;
    }
}
