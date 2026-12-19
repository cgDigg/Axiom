#include "axiom/aot.hpp"
#include "axiom/language.hpp"
#include "axiom/native_abi.h"

#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <csignal>
#include <dlfcn.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {

void require(bool condition, const std::string &message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

class Library {
  public:
    explicit Library(const std::filesystem::path &path) {
#ifdef _WIN32
        handle = LoadLibraryW(path.c_str());
#else
        handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
        require(handle != nullptr, "cannot load native object library");
    }

    ~Library() {
#ifdef _WIN32
        FreeLibrary(handle);
#else
        dlclose(handle);
#endif
    }

    template <class Result, class... Arguments>
    Result call(const std::string &name, Arguments... arguments) {
#ifdef _WIN32
        auto pointer = GetProcAddress(handle, name.c_str());
#else
        auto pointer = dlsym(handle, name.c_str());
#endif
        require(pointer != nullptr, "missing native object export " + name);
        return reinterpret_cast<Result (*)(Arguments...)>(pointer)(arguments...);
    }

  private:
#ifdef _WIN32
    HMODULE handle{};
#else
    void *handle{};
#endif
};

std::string text(const axiom_native_str *value) {
    require(value != nullptr && value->size <= 512, "invalid native string");
    return {reinterpret_cast<const char *>(value + 1), static_cast<std::size_t>(value->size)};
}

const char *error_source = R"(
    export
    import std;
    namespace std {
        public class FileNotFoundError {
            extends Error;
            func get:public str() {
                return self.message;
            }
            func init:public void(message:str) {
                self.message = argv$message;
            }
        }
    }
    func create:public std::FileNotFoundError(message:str) {
        return std::FileNotFoundError(message);
    }
    func literal:public str() {
        value error:std::FileNotFoundError = std::FileNotFoundError("literal");
        return error.get();
    }
)";

struct StringBuffer {
    axiom_native_str header{};
    unsigned char bytes[512]{};
};

struct ErrorObject {
    axiom_native_object header{1};
    axiom_native_member members[1]{};
};

int invoke_fault(const std::filesystem::path &path, const std::string &fault) {
#ifdef _WIN32
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#endif
    Library library(path);
    StringBuffer message;
    message.header.size = fault == "oversize" ? UINT64_C(1073741825) : 512;
    ErrorObject error;
    if (fault == "bounds") {
        error.header.member_count = 0;
    }
    if (fault == "uninitialized" || fault == "wrong-tag") {
        error.members[0].tag = fault == "wrong-tag" ? AXIOM_NATIVE_INT : AXIOM_NATIVE_UNINITIALIZED;
        (void)library.call<const axiom_native_str *>("_Cnsp_std_FileNotFoundError_____Fgets",
                                                     &error.header);
    } else {
        const auto count = fault == "arena" ? 3000 : 1;
        for (int index = 0; index < count; ++index) {
            library.call<void>(
                "_Cnsp_std_FileNotFoundError_____Finitsv",
                fault == "null-self" ? static_cast<axiom_native_object *>(nullptr) : &error.header,
                fault == "null-str" ? static_cast<axiom_native_str *>(nullptr) : &message.header);
        }
    }
    return 0;
}

bool trapped(const std::filesystem::path &self, const std::filesystem::path &library,
             const std::string &fault) {
#ifdef _WIN32
    auto command = L"\"" + self.wstring() + L"\" --fault \"" + library.wstring() + L"\" " +
                   std::wstring(fault.begin(), fault.end());
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    require(CreateProcessW(self.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                           nullptr, nullptr, &startup, &process) != FALSE,
            "cannot launch native fault test");
    const auto wait = WaitForSingleObject(process.hProcess, 10000);
    if (wait != WAIT_OBJECT_0) {
        TerminateProcess(process.hProcess, 1);
    }
    DWORD result{};
    const auto query = GetExitCodeProcess(process.hProcess, &result);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    require(wait == WAIT_OBJECT_0 && query != FALSE, "native fault test timed out");
    // Windows may fail fast while dispatching UD2 through generated frames.
    return result == 0xc000001du || result == 0xc0000409u;
#else
    const auto child = fork();
    require(child >= 0, "fork failed");
    if (child == 0) {
        execl(self.c_str(), self.c_str(), "--fault", library.c_str(), fault.c_str(),
              static_cast<char *>(nullptr));
        _exit(127);
    }
    int status{};
    require(waitpid(child, &status, 0) == child, "waitpid failed");
    return WIFSIGNALED(status) && WTERMSIG(status) == SIGILL;
#endif
}

} // namespace

int main(int argc, char **argv) {
    namespace fs = std::filesystem;
    if (argc == 4 && std::string(argv[1]) == "--fault") {
        return invoke_fault(argv[2], argv[3]);
    }
    const auto directory =
        fs::temp_directory_path() /
        ("axiom_object_test_" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(directory);
    try {
        const auto source = directory / "error.ax";
        const auto binary = directory / "error.axbin";
        auto assembly = directory / "error";
        assembly.replace_extension(
            axiom::assembly_file_extension(axiom::configured_assembly_syntax()));
        auto object = directory / "error";
        object.replace_extension(axiom::object_file_extension());
#ifdef _WIN32
        const auto linked = directory / "error.dll";
#elif defined(__APPLE__)
        const auto linked = directory / "error.dylib";
#else
        const auto linked = directory / "error.so";
#endif
        {
            std::ofstream output(source);
            output << error_source;
        }
        const auto library = axiom::compile_library_file(source);
        axiom::bytecode::write_file(library.program, binary);
        {
            std::ofstream output(directory / "error.symbol");
            output << library.symbols;
        }
        axiom::generate_aot_file(binary, assembly, true);
        {
            std::ifstream input(assembly);
            const std::string code{std::istreambuf_iterator<char>(input), {}};
            require(code.find("axiom_aot_execute") == std::string::npos &&
                        code.find("call axiom_native_copy_str") != std::string::npos &&
                        code.find("_Cnsp_std_FileNotFoundError_____Finitsv") != std::string::npos,
                    "Error constructor must lower to native storage and string copy");
        }
        const auto box_program = axiom::compile_source(R"(
            class Box {
                value number:private int;
                func get:public int() {
                    return self.number;
                }
                func init:public void(number:int) {
                    self.number = argv$number;
                }
            }
            func main:int() {
                value box:Box = Box(42);
                return box.get();
            }
        )");
        require(std::get<std::int64_t>(axiom::VirtualMachine(box_program).call("main")) == 42,
                "object fixture must agree with VM");
        (void)axiom::generate_aot(box_program);
        if (argc >= 3) {
            const axiom::AotToolchain tools{argv[1], argv[2], axiom::AotToolchainFlavor::system};
            axiom::build_aot(binary, assembly, object, linked, tools, true);
            Library native(linked);
            StringBuffer message;
            ErrorObject error;
            message.header.size = 7;
            std::memcpy(message.bytes, "missing", 7);
            native.call<void>("_Cnsp_std_FileNotFoundError_____Finitsv", &error.header,
                              &message.header);
            require(error.members[0].tag == AXIOM_NATIVE_STR,
                    "constructor wrote incorrect member tag");
            const auto *copied = reinterpret_cast<const axiom_native_str *>(
                static_cast<std::uintptr_t>(error.members[0].value));
            require(copied != &message.header && text(copied) == "missing",
                    "str member must be copied");
            message.bytes[0] = 'X';
            require(text(native.call<const axiom_native_str *>(
                        "_Cnsp_std_FileNotFoundError_____Fgets", &error.header)) == "missing",
                    "member getter borrowed the caller's mutable string storage");
            // Real native allocation + constructor CALL + object return + member getter.
            auto *created = native.call<axiom_native_object *>("_Fcreatesnsp_std_FileNotFoundError",
                                                               &message.header);
            require(created != nullptr && created->member_count == 1, "native new_object failed");
            require(text(native.call<const axiom_native_str *>(
                        "_Cnsp_std_FileNotFoundError_____Fgets", created)) == "Xissing",
                    "native object construction failed");
            // Preserve embedded NUL bytes; str is length-delimited, not a C string.
            message.header.size = 3;
            message.bytes[0] = 'a';
            message.bytes[1] = 0;
            message.bytes[2] = 'b';
            native.call<void>("_Cnsp_std_FileNotFoundError_____Finitsv", &error.header,
                              &message.header);
            require(text(native.call<const axiom_native_str *>(
                        "_Cnsp_std_FileNotFoundError_____Fgets", &error.header)) ==
                        std::string("a\0b", 3),
                    "native str lost embedded NUL bytes");
            message.header.size = 512;
            std::memset(message.bytes, 'z', 512);
            native.call<void>("_Cnsp_std_FileNotFoundError_____Finitsv", &error.header,
                              &message.header);
            require(
                text(native.call<const axiom_native_str *>("_Cnsp_std_FileNotFoundError_____Fgets",
                                                           &error.header)) == std::string(512, 'z'),
                "native str failed at maximum length");
            message.header.size = 0;
            native.call<void>("_Cnsp_std_FileNotFoundError_____Finitsv", &error.header,
                              &message.header);
            require(text(native.call<const axiom_native_str *>(
                             "_Cnsp_std_FileNotFoundError_____Fgets", &error.header))
                        .empty(),
                    "native empty str failed");
            require(text(native.call<const axiom_native_str *>("_Fliterals")) == "literal",
                    "native str constant construction failed");
            for (const auto *fault : {"bounds", "uninitialized", "wrong-tag", "null-self",
                                      "null-str", "oversize", "arena"}) {
                require(trapped(fs::absolute(argv[0]), linked, fault),
                        "native object protection did not execute ud2: " + std::string(fault));
            }
            auto box_assembly = directory / "box";
            box_assembly.replace_extension(
                axiom::assembly_file_extension(axiom::configured_assembly_syntax()));
            auto box_object = directory / "box";
            box_object.replace_extension(axiom::object_file_extension());
            auto box_linked = directory / "box";
            box_linked.replace_extension(linked.extension());
            {
                std::ofstream output(box_assembly);
                output << axiom::generate_aot(box_program, true, {"_Fmaini"}).assembly;
            }
            axiom::run_aot_toolchain(box_assembly, box_object, box_linked, tools, true);
            Library box(box_linked);
            require(box.call<std::int64_t>("_Fmaini") == 42,
                    "native object member calculation disagrees with VM");
        }
        fs::remove_all(directory);
        std::cout << "native Error/object/str regression passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\nArtifacts kept in " << directory.string() << '\n';
        return 1;
    }
}
