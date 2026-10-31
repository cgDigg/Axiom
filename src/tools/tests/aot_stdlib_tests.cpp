#include "axiom/aot.hpp"
#include "axiom/language.hpp"
#include "axiom/native_abi.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {
void require(bool condition, const std::string &message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

struct StringBuffer {
    axiom_native_str header{};
    unsigned char bytes[512]{};

    explicit StringBuffer(const std::string &value) {
        require(value.size() <= 512, "test str too long");
        header.size = value.size();
        std::memcpy(bytes, value.data(), value.size());
    }
};

std::string text(const axiom_native_str *value) {
    require(value && value->size <= 512, "invalid native str");
    return {reinterpret_cast<const char *>(value + 1), static_cast<std::size_t>(value->size)};
}

class Library {
  public:
    explicit Library(const std::filesystem::path &path) {
#ifdef _WIN32
        handle = LoadLibraryW(path.c_str());
#else
        handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
        require(handle != nullptr, "cannot load native stdlib fixture");
    }

    ~Library() {
#ifdef _WIN32
        FreeLibrary(handle);
#else
        dlclose(handle);
#endif
    }

    template <class Result, class... Args> Result call(const std::string &name, Args... args) {
#ifdef _WIN32
        auto pointer = GetProcAddress(handle, name.c_str());
#else
        auto pointer = dlsym(handle, name.c_str());
#endif
        require(pointer != nullptr, "missing export " + name);
        return reinterpret_cast<Result (*)(Args...)>(pointer)(args...);
    }

  private:
#ifdef _WIN32
    HMODULE handle{};
#else
    void *handle{};
#endif
};

int run(const std::filesystem::path &executable, const std::vector<std::string> &args,
        const std::filesystem::path &input = {}, const std::filesystem::path &output = {}) {
#ifdef _WIN32
    std::wstring command = L"\"" + executable.wstring() + L"\"";
    for (const auto &arg : args) {
        const auto converted =
            std::filesystem::path(std::u8string(arg.begin(), arg.end())).wstring();
        command += L" \"" + converted + L"\"";
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    HANDLE input_handle = INVALID_HANDLE_VALUE;
    HANDLE output_handle = INVALID_HANDLE_VALUE;
    if (!input.empty()) {
        SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
        input_handle = CreateFileW(input.c_str(), GENERIC_READ, FILE_SHARE_READ, &security,
                                   OPEN_EXISTING, 0, nullptr);
        output_handle = CreateFileW(output.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &security,
                                    CREATE_ALWAYS, 0, nullptr);
        require(input_handle != INVALID_HANDLE_VALUE && output_handle != INVALID_HANDLE_VALUE,
                "cannot open child streams");
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdInput = input_handle;
        startup.hStdOutput = output_handle;
        startup.hStdError = output_handle;
    }
    PROCESS_INFORMATION process{};
    require(CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, !input.empty(),
                           CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process) != FALSE,
            "cannot start native child");
    if (input_handle != INVALID_HANDLE_VALUE) {
        CloseHandle(input_handle);
        CloseHandle(output_handle);
    }
    const auto waited = WaitForSingleObject(process.hProcess, 10000);
    if (waited != WAIT_OBJECT_0) {
        TerminateProcess(process.hProcess, 1);
    }
    DWORD result{};
    GetExitCodeProcess(process.hProcess, &result);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    require(waited == WAIT_OBJECT_0, "native child timed out");
    return static_cast<int>(result);
#else
    const auto child = fork();
    require(child >= 0, "fork failed");
    if (child == 0) {
        if (!input.empty()) {
            const auto read_descriptor = open(input.c_str(), O_RDONLY);
            const auto write_descriptor = open(output.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
            if (read_descriptor < 0 || write_descriptor < 0 ||
                dup2(read_descriptor, STDIN_FILENO) < 0 ||
                dup2(write_descriptor, STDOUT_FILENO) < 0) {
                _exit(126);
            }
            close(read_descriptor);
            close(write_descriptor);
        }
        std::vector<std::string> values{executable.string()};
        values.insert(values.end(), args.begin(), args.end());
        std::vector<char *> pointers;
        for (auto &value : values) {
            pointers.push_back(value.data());
        }
        pointers.push_back(nullptr);
        execv(executable.c_str(), pointers.data());
        _exit(127);
    }
    int status{};
    require(waitpid(child, &status, 0) == child, "waitpid failed");
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

std::string conversion_source() {
    const std::string types[]{"int", "float", "str", "bool", "byte", "string"};
    const std::string values[]{"42", "42.", "\"42\"", "true", "42", "\"42\"S"};
    std::ostringstream source;
    unsigned index{};
    for (unsigned from = 0; from < 6; ++from) {
        for (unsigned to = 0; to < 6; ++to) {
            if (from == to) {
                continue;
            }
            source << "\nfunc conversion" << index++ << ":public " << types[to] << "() {\n"
                   << "    value input:" << types[from] << " = " << values[from] << ";\n"
                   << "    return object::" << types[from] << "_" << types[to] << "(input);\n}\n";
        }
    }
    return source.str();
}
} // namespace

int main(int argc, char **argv) {
    namespace fs = std::filesystem;
    if (argc == 4 && std::string(argv[1]) == "--fault") {
        Library library(argv[2]);
        StringBuffer missing((fs::path(argv[2]).parent_path() / "missing" / "file").string());
        (void)library.call<std::int64_t>("_Finvalidisi", std::int64_t{std::stoi(argv[3])},
                                         &missing.header);
        return 0;
    }
    if (argc == 3 && std::string(argv[1]) == "--io") {
        Library library(argv[2]);
        return static_cast<int>(library.call<std::int64_t>("_Fioi"));
    }
    const auto directory =
        fs::temp_directory_path() /
        ("axiom_stdlib_test_" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(directory);
    try {
        std::ifstream fixture(fs::path(AXIOM_TEST_SOURCE_DIR) / "tools/tests/aot_stdlib.ax");
        const std::string source{std::istreambuf_iterator<char>(fixture), {}};
        fixture.close();
        const auto input = directory / "native.ax";
        std::ofstream(input) << source << conversion_source();
        const auto compiled = axiom::compile_library_file(input);
        const auto round_trip = axiom::bytecode::decode(axiom::bytecode::encode(compiled.program));
        require(round_trip.code == compiled.program.code &&
                    round_trip.strings.size() >= compiled.program.strings.size() &&
                    std::equal(compiled.program.strings.begin(), compiled.program.strings.end(),
                               round_trip.strings.begin()),
                "typed List metadata must round trip");
        auto invalid_array = compiled.program;
        bool tested_array_metadata{};
        for (auto &instruction : invalid_array.code) {
            if (instruction.opcode == axiom::bytecode::OpCode::make_array &&
                (instruction.flags & axiom::bytecode::array_element_type_flag) != 0) {
                instruction.b = static_cast<std::uint32_t>(invalid_array.strings.size());
                tested_array_metadata = true;
                break;
            }
        }
        bool invalid_array_rejected{};
        try {
            (void)axiom::bytecode::encode(invalid_array);
        } catch (const axiom::bytecode::FormatError &) {
            invalid_array_rejected = true;
        }
        require(tested_array_metadata && invalid_array_rejected,
                "invalid typed array string index accepted");
        const auto binary = directory / "native.axbin";
        axiom::bytecode::write_file(compiled.program, binary);
        std::ofstream(directory / "native.symbol") << compiled.symbols;
        const auto path = (directory / "data.bin").string();
        axiom::VirtualMachine vm(compiled.program, std::vector<std::string>{"one", "two"});
        const auto baseline = std::get<std::int64_t>(vm.call("probe", {path}));
        require(baseline == 42, "VM fixture failed, checkpoint " + std::to_string(baseline));
        auto assembly = directory / "native";
        assembly.replace_extension(
            axiom::assembly_file_extension(axiom::configured_assembly_syntax()));
        auto object = directory / "native";
        object.replace_extension(axiom::object_file_extension());
#ifdef _WIN32
        const auto linked = directory / "native.dll";
        const auto executable = directory / "app.exe";
#elif defined(__APPLE__)
        const auto linked = directory / "native.dylib";
        const auto executable = directory / "app";
#else
        const auto linked = directory / "native.so";
        const auto executable = directory / "app";
#endif
        axiom::generate_aot_file(binary, assembly, true);
        std::ifstream generated(assembly);
        const std::string code{std::istreambuf_iterator<char>(generated), {}};
        generated.close();
        require(code.find("axiom-native-runtime: required") != std::string::npos &&
                    code.find("axiom_aot_execute") == std::string::npos,
                "stdlib must use native calls, not a VM");
        // Canonical builtin identity must not be spoofed by another owner/signature.
        auto spoofed = compiled.program;
        for (auto &function : spoofed.functions) {
            if (function.symbol == "_Cfile_____Finitsi") {
                function.symbol = "_Cstring_____Finitsi";
            }
        }
        bool rejected{};
        try {
            (void)axiom::generate_aot(spoofed, true, {"_Fprobesi"});
        } catch (const axiom::SourceError &) {
            rejected = true;
        }
        require(rejected, "wrong builtin owner must be rejected");
        if (argc >= 3) {
            const axiom::AotToolchain tools{argv[1], argv[2], axiom::AotToolchainFlavor::system};
            axiom::build_aot(binary, assembly, object, linked, tools, true);
            {
                Library library(linked);
                StringBuffer filename(path);
                const auto result = library.call<std::int64_t>("_Fprobesi", &filename.header);
                require(result == 42,
                        "native stdlib disagrees with VM, checkpoint " + std::to_string(result));
                require(library.call<std::int64_t>("_Flargesi", &filename.header) == 1025,
                        "string/file must support data larger than 512 bytes");
                const auto unicode_name = std::string("\xe6\xb5\x8b\xe8\xaf\x95.bin");
                StringBuffer unicode_filename((directory / unicode_name).string());
                require(library.call<std::int64_t>("_Fprobesi", &unicode_filename.header) == 42,
                        "native file path must support UTF-8");
                require(library.call<double>("_Ffloatingff", 4.) == 18., "floating ABI failed");
                const auto platform = text(library.call<axiom_native_str *>("_Fplatforms"));
                require(platform == std::get<std::string>(vm.call("platform")),
                        "platform disagrees with VM");
                auto *arguments = library.call<axiom_native_list *>("_Fargumentssl");
                require(arguments->size == static_cast<unsigned>(argc - 1),
                        "argv must exclude executable");
                for (int index = 1; index < argc; ++index) {
                    require(text(reinterpret_cast<axiom_native_str *>(
                                arguments->data[index - 1])) == argv[index],
                            "argv content changed");
                }
                const std::string types[]{"int", "float", "str", "bool", "byte", "string"};
                const std::string codes[]{"i", "f", "s", "b", "y", "string"};
                unsigned index{};
                for (unsigned from = 0; from < 6; ++from) {
                    for (unsigned to = 0; to < 6; ++to) {
                        if (from == to) {
                            continue;
                        }
                        const auto name = "conversion" + std::to_string(index++);
                        const auto symbol = "_F" + name + codes[to];
                        if (from == 3 && to != 2 && to != 5) {
                            continue; // VM also rejects parsing "true" as a number.
                        }
                        const auto expected = vm.call(name);
                        if (to == 0 || to == 4) {
                            require(library.call<std::int64_t>(symbol) ==
                                        std::get<std::int64_t>(expected),
                                    symbol);
                        } else if (to == 1) {
                            require(library.call<double>(symbol) == std::get<double>(expected),
                                    symbol);
                        } else if (to == 3) {
                            require(library.call<bool>(symbol) == std::get<bool>(expected), symbol);
                        } else if (to == 2) {
                            require(text(library.call<axiom_native_str *>(symbol)) ==
                                        std::get<std::string>(expected),
                                    symbol);
                        } else {
                            auto *converted_string = library.call<axiom_native_string *>(symbol);
                            require(text(reinterpret_cast<axiom_native_str *>(
                                        converted_string->text.value)) ==
                                        std::get<std::shared_ptr<axiom::ObjectValue>>(expected)
                                            ->native_state,
                                    symbol);
                        }
                    }
                }
            }
            for (const auto *fault : {"0", "1", "2", "3", "4", "5", "6"}) {
                require(run(fs::absolute(argv[0]), {"--fault", linked.string(), fault}) == 1,
                        std::string("native builtin error must terminate cleanly: ") + fault);
            }
            const auto io_input = directory / "stdin.txt";
            const auto io_output = directory / "stdout.txt";
            std::ofstream(io_input) << "hello world\n";
            require(run(fs::absolute(argv[0]), {"--io", linked.string()}, io_input, io_output) == 1,
                    "native input/printf result failed");
            std::ifstream captured(io_output, std::ios::binary);
            const std::string printed{std::istreambuf_iterator<char>(captured), {}};
            captured.close();
            require(printed == "prompt:hello world\n" || printed == "prompt:hello world\r\n",
                    "native input/printf output changed: " + printed);
            // Binary-only library import: no source available to inline.
            fs::remove(input);
            const auto app_source = directory / "app.ax";
            std::ofstream app_output(app_source);
            app_output << R"(
import native;
import std;
import cpp;
func main:int() {
    value args:List<str> = arguments();
    if args.size() != 3; {
        return 1;
    }
    if args[0] != "two words" or args[1] != "" or args[2] != "测试"; {
        return 2;
    }
    return probe(")" << (directory / "child-output.bin").generic_string()
                       << R"(");
}
)";
            app_output.close();
            const auto app = axiom::compile_file(app_source, {directory});
            require(std::get<std::int64_t>(
                        axiom::VirtualMachine(app, directory,
                                              {"two words", "", "\xe6\xb5\x8b\xe8\xaf\x95"})
                            .call("main")) == 42,
                    "binary library VM baseline failed");
            const auto app_binary = directory / "app.axbin";
            axiom::bytecode::write_file(app, app_binary);
            auto app_assembly = directory / "app";
            app_assembly.replace_extension(assembly.extension());
            auto app_object = directory / "app";
            app_object.replace_extension(object.extension());
            axiom::build_aot(app_binary, app_assembly, app_object, executable, tools);
            require(run(executable, {"two words", "", "\xe6\xb5\x8b\xe8\xaf\x95"}) == 42,
                    "binary dependency/UTF-8 argv executable failed");
            // A host-only List argument still requires native list guards,
            // even when no builtin or local List constructor is reachable.
            const auto host_source = directory / "host.ax";
            std::ofstream(host_source) << R"(
export
import cpp;
func count:public int(values:List<int>) {
    return values.size();
}
)";
            const auto host = axiom::compile_library_file(host_source);
            const auto host_binary = directory / "host.axbin";
            axiom::bytecode::write_file(host.program, host_binary);
            std::ofstream(directory / "host.symbol") << host.symbols;
            auto host_assembly = directory / "host";
            host_assembly.replace_extension(assembly.extension());
            auto host_object = directory / "host";
            host_object.replace_extension(object.extension());
            auto host_library = directory / "host";
            host_library.replace_extension(linked.extension());
            axiom::build_aot(host_binary, host_assembly, host_object, host_library, tools, true);
            {
                Library library(host_library);
                std::uint64_t values[]{0, 1, 2};
                axiom_native_list list{3, 3, values};
                require(library.call<std::int64_t>("_Fcountili", &list) == 3,
                        "host-only typed List ABI failed");
            }
        }
        fs::remove_all(directory);
        std::cout << "native stdlib regression passed\n";
        return 0;
    } catch (const axiom::SourceError &error) {
        std::cerr << error.message() << "\nArtifacts kept in " << directory.string() << '\n';
        return 1;
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\nArtifacts kept in " << directory.string() << '\n';
        return 1;
    }
}
