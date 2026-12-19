#include "axiom/aot.hpp"
#include "axiom/binary_bytes.hpp"
#include "axiom/language.hpp"
#include <algorithm>
#include <bit>
#include <chrono>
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
using Bytes = axiom::detail::BinaryBytes;

void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

std::shared_ptr<axiom::ArrayValue> array(const Bytes &data) {
    auto result = std::make_shared<axiom::ArrayValue>();
    for (auto byte : data)
        result->elements.emplace_back(static_cast<std::int64_t>(byte));
    return result;
}

Bytes data(const axiom::Value &value) {
    Bytes result;
    for (const auto &item : std::get<std::shared_ptr<axiom::ArrayValue>>(value)->elements)
        result.push_back(static_cast<std::uint64_t>(std::get<std::int64_t>(item)));
    return result;
}

void invalid(axiom::VirtualMachine &vm, const char *function, const Bytes &bytes) {
    try {
        (void)vm.call(function, {array(bytes)});
    } catch (const axiom::SourceError &) {
        return;
    }
    throw std::runtime_error(std::string("invalid binary input accepted: ") + function);
}

class Library {
  public:
    explicit Library(const std::filesystem::path &path) {
#ifdef _WIN32
        handle = LoadLibraryW(path.c_str());
#else
        handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
        require(handle != nullptr, "cannot load binary conversion DLL");
    }

    ~Library() {
#ifdef _WIN32
        FreeLibrary(handle);
#else
        dlclose(handle);
#endif
    }

    double round(double value) {
#ifdef _WIN32
        auto pointer = GetProcAddress(handle, "_Ffloat_roundff");
#else
        auto pointer = dlsym(handle, "_Ffloat_roundff");
#endif
        require(pointer != nullptr, "float round export missing");
        return reinterpret_cast<double (*)(double)>(pointer)(value);
    }

  private:
#ifdef _WIN32
    HMODULE handle{};
#else
    void *handle{};
#endif
};

int run(const std::filesystem::path &path) {
#ifdef _WIN32
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    require(CreateProcessW(path.c_str(), nullptr, nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                           nullptr, nullptr, &startup, &process) != FALSE,
            "cannot start binary conversion EXE");
    const auto waited = WaitForSingleObject(process.hProcess, 10000);
    if (waited != WAIT_OBJECT_0)
        TerminateProcess(process.hProcess, 1);
    DWORD code{};
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    require(waited == WAIT_OBJECT_0, "binary conversion EXE timed out");
    return static_cast<int>(code);
#else
    const auto child = fork();
    require(child >= 0, "fork failed");
    if (child == 0) {
        execl(path.c_str(), path.c_str(), static_cast<char *>(nullptr));
        _exit(127);
    }
    int status{};
    require(waitpid(child, &status, 0) == child, "wait failed");
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}
} // namespace

int main(int argc, char **argv) {
    namespace fs = std::filesystem;
    const auto directory =
        fs::temp_directory_path() /
        ("axiom_binary_bytes_" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        fs::create_directories(directory);
        const auto fixture = fs::path(AXIOM_TEST_SOURCE_DIR) / "tool/tests/binary_bytes.ax";
        const auto artifacts = axiom::compile_library_file(fixture);
        auto program =
            axiom::bytecode::decode(axiom::bytecode::encode(axiom::compile_file(fixture)));
        axiom::VirtualMachine vm(program);
        require(std::get<std::int64_t>(vm.call("main")) == 42, "binary round-trip fixture failed");
        require(data(vm.call("encode_int", {std::int64_t{258}})) == Bytes{2, 1, 0, 0, 0, 0, 0, 0},
                "int is not little endian");
        require(data(vm.call("encode_int", {std::int64_t{-1}})) == Bytes(8, 255),
                "negative int is not two's complement");
        for (auto value : {-4294967296LL, -1LL, 0LL, 4294967296LL})
            require(std::get<std::int64_t>(
                        vm.call("decode_int", {array(axiom::detail::encode_int(value))})) == value,
                    "int boundary round-trip failed");
        const std::uint64_t patterns[]{0,
                                       UINT64_C(0x8000000000000000),
                                       UINT64_C(0x3ff0000000000000),
                                       UINT64_C(0x7ff0000000000000),
                                       UINT64_C(0x7ff8000000000123),
                                       UINT64_C(0xfff0000000000000)};
        for (auto bits : patterns) {
            const auto value = std::bit_cast<double>(bits);
            require(data(vm.call("encode_float", {value})) == axiom::detail::encode_word(bits),
                    "float bit encoding failed");
            require(std::bit_cast<std::uint64_t>(std::get<double>(vm.call(
                        "decode_float", {array(axiom::detail::encode_word(bits))}))) == bits,
                    "float bits, negative zero or NaN payload changed");
        }
        invalid(vm, "decode_int", {});
        invalid(vm, "decode_int", Bytes(9));
        require(std::get<std::int64_t>(vm.call("decode_int", {array(axiom::detail::encode_word(UINT64_C(4294967297)))})) == 4294967297LL,
                "wide binary integer decoding failed");
        require(std::get<std::int64_t>(vm.call("decode_int", {array(axiom::detail::encode_word(UINT64_C(0x8000000000000000)))})) == INT64_MIN,
                "minimum binary integer decoding failed");
        invalid(vm, "decode_float", Bytes(7));
        invalid(vm, "decode_bool", {2});
        invalid(vm, "decode_bool", {0, 1});
        invalid(vm, "decode_byte", {});
        invalid(vm, "decode_byte", {256});
        require(std::get<std::string>(vm.call("decode_str", {array(Bytes(1024, 120))})) ==
                    std::string(1024, 'x'),
                "dynamic str decode failed");
        invalid(vm, "decode_string", Bytes(65537));
        const auto text = std::string("A\0B\xe6\xb1\x89", 6);
        require(std::get<std::string>(
                    vm.call("decode_str", {array(axiom::detail::encode_text(text))})) == text,
                "NUL/UTF-8 string decode failed");
        const auto large =
            std::get<std::string>(vm.call("decode_string", {array(Bytes(65536, 120))}));
        require(large == std::string(65536, 'x'), "dynamic string maximum decode failed");
        for (
            const auto *source :
            {"import std; func main:int() { return object::bytes_int(1); }",
             "import std; func main:int() { value x:List<int>; return (int)(x); }",
             "import std; func f:const int() { return (int)((List<byte>)(1)); } func main:int() { return 0; }"}) {
            bool rejected{};
            try {
                (void)axiom::compile_source(source);
            } catch (const axiom::SourceError &) {
                rejected = true;
            }
            require(rejected, "invalid binary conversion type or const call accepted");
        }
        (void)axiom::generate_aot(program);
        if (argc >= 3) {
            const auto binary = directory / "binary.axbin";
            auto assembly = directory / "binary";
            assembly.replace_extension(
                axiom::assembly_file_extension(axiom::configured_assembly_syntax()));
            auto object = directory / "binary";
            object.replace_extension(axiom::object_file_extension());
#ifdef _WIN32
            const auto executable = directory / "binary.exe";
            const auto library = directory / "binary.dll";
#elif defined(__APPLE__)
            const auto executable = directory / "app";
            const auto library = directory / "binary.dylib";
#else
            const auto executable = directory / "app";
            const auto library = directory / "binary.so";
#endif
            const axiom::AotToolchain tools{argv[1], argv[2], axiom::AotToolchainFlavor::system};
            axiom::bytecode::write_file(program, binary);
            axiom::build_aot(binary, assembly, object, executable, tools);
            require(run(executable) == 42, "native binary round-trip fixture failed");
            axiom::bytecode::write_file(artifacts.program, binary);
            std::ofstream(directory / "binary.symbol") << artifacts.symbols;
            axiom::build_aot(binary, assembly, object, library, tools, true);
            Library native(library);
            for (auto bits : patterns)
                require(std::bit_cast<std::uint64_t>(native.round(std::bit_cast<double>(bits))) ==
                            bits,
                        "native float bit round-trip failed");
            fs::remove(directory / "binary.symbol");
            for (
                const auto *body :
                {"value b:List<byte>; value x:int = (int)(b);",
                 "value b:List<byte>; b.new(2); value x:bool = (bool)(b);",
                 "value b:List<byte>; value i:int = 0; while i < 7; { if i == 4; { b.new(2); } else { b.new(0); } i++; } value x:int = (int)(b);"}) {
                auto source = std::string("import std; func main:int() { ") + body + " return 0; }";
                axiom::bytecode::write_file(axiom::compile_source(source), binary);
                axiom::build_aot(binary, assembly, object, executable, tools);
                require(run(executable) == 1, "native invalid byte conversion guard failed");
            }
        }
        fs::remove_all(directory);
        std::cout << "binary byte conversion regression passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\nArtifacts kept in " << directory << '\n';
        return 1;
    }
}
