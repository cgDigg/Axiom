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
    // Windows may fail fast while dispatching an illegal instruction through
    // generated frames without unwind metadata. Both outcomes terminate here.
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

const char *group_source = R"(
export
import std;
namespace Error {
    static class SizeIsNotEqual {
        extends Error;
        func init:void(message:str) {
            self.message = argv$message;
        }
    }
}
namespace std {
    public class Group {
        value key:private List<string>;
        value value:private List<string>;
        func init:void(key:List<string>, value:List<string>) {
            self.key = List<string>();
            self.value = List<string>();
            if key.size() != value.size() {
                throw Error::SizeIsNotEqual("key size is not equal value size");
            }
            value i:int = 0;
            while i < key.size() {
                self.key.new(key[i]);
                self.value.new(value[i]);
                i = i + 1;
            }
        }
        func getkey:List<string>() {
            return self.key;
        }
        func getvalue:List<string>() {
            return self.value;
        }
        func find:string(key:string) {
            if key.size() == 0; {
                throw Error("Have Not Enough Size");
            }
            value i:int = 0;
            while self.key.size() > i {
                if self.key[i] == argv$key; {
                    return self.value[i];
                }
                i = i + 1;
            }
            throw Error("Can Not Find Value");
        }
    }
}
func probe:public int() {
    value empty:string = null;
    if empty.size() != 0; {
        return 3;
    }
    if string("alpha") != string("alpha"); {
        return 4;
    }
    value keys:List<string>;
    value values:List<string>;
    value i:int = 0;
    while i < 20 {
        keys.new(string("alpha"));
        values.new(string("result"));
        i = i + 1;
    }
    value group:std::Group = std::Group(keys, values);
    if group.find(string("alpha")) == string("result"); {
        return group.getkey().size() + group.getvalue().size() + 2;
    }
    return 1;
}
)";

struct StringBuffer {
    axiom_native_str header{};
    unsigned char bytes[512]{};
};

struct GroupObject {
    axiom_native_object header{2};
    axiom_native_member members[2]{};
};

const char *init_symbol = "_Cnsp_std_Group_____Finitstringlstringlv";
const char *find_symbol = "_Cnsp_std_Group_____Ffindstringstring";

void verify_host_abi(Library &library, const std::string &fault = {}) {
    StringBuffer key_text;
    key_text.header.size = 3;
    key_text.bytes[0] = 'a';
    key_text.bytes[1] = 0;
    key_text.bytes[2] = 'b';
    StringBuffer value_text;
    value_text.header.size = 6;
    std::memcpy(value_text.bytes, "answer", 6);
    axiom_native_string key{{1}, {reinterpret_cast<std::uint64_t>(&key_text), AXIOM_NATIVE_STR}};
    axiom_native_string value{{1},
                              {reinterpret_cast<std::uint64_t>(&value_text), AXIOM_NATIVE_STR}};
    axiom_native_string *key_data[]{&key};
    axiom_native_string *value_data[]{&value};
    axiom_native_string_list keys{1, 1, key_data};
    axiom_native_string_list values{fault == "mismatch" ? 0u : 1u, 1, value_data};
    if (fault == "capacity") {
        keys.capacity = 0;
    }
    GroupObject group;
    library.call<void>(init_symbol, &group.header, &keys, &values);
    auto *copied = library.call<axiom_native_string_list *>("_Cnsp_std_Group_____Fgetkeystringl",
                                                            &group.header);
    require(copied != &keys && copied->size == 1 && copied->data[0] == &key,
            "Group must copy the list while sharing string elements");
    keys.size = 0;
    require(copied->size == 1, "Group list must be independent of input list mutations");
    StringBuffer query_text = key_text;
    axiom_native_string query{{1},
                              {reinterpret_cast<std::uint64_t>(&query_text), AXIOM_NATIVE_STR}};
    if (fault == "empty") {
        query_text.header.size = 0;
    } else if (fault == "missing") {
        query_text.bytes[2] = 'c';
    } else if (fault == "uninitialized") {
        query.text.tag = AXIOM_NATIVE_UNINITIALIZED;
    }
    auto *result = library.call<axiom_native_string *>(find_symbol, &group.header, &query);
    require(result == &value, "Group.find must compare contents, including embedded NUL");
    require(text(reinterpret_cast<const axiom_native_str *>(result->text.value)) == "answer",
            "unexpected Group.find result");
}

} // namespace

int main(int argc, char **argv) {
    if (argc == 4 && std::string(argv[1]) == "--fault") {
#ifdef _WIN32
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#endif
        Library library(argv[2]);
        verify_host_abi(library, argv[3]);
        return 0;
    }
    namespace fs = std::filesystem;
    const auto directory =
        fs::temp_directory_path() /
        ("axiom_group_test_" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(directory);
    try {
        const auto source = directory / "group.ax";
        const auto binary = directory / "group.axbin";
        auto assembly = directory / "group";
        assembly.replace_extension(
            axiom::assembly_file_extension(axiom::configured_assembly_syntax()));
        auto object = directory / "group";
        object.replace_extension(axiom::object_file_extension());
#ifdef _WIN32
        const auto linked = directory / "group.dll";
#elif defined(__APPLE__)
        const auto linked = directory / "group.dylib";
#else
        const auto linked = directory / "group.so";
#endif
        std::ofstream(source) << group_source;
        const auto compiled = axiom::compile_library_file(source);
        axiom::bytecode::write_file(compiled.program, binary);
        std::ofstream(directory / "group.symbol") << compiled.symbols;
        axiom::VirtualMachine vm(compiled.program);
        require(std::get<std::int64_t>(vm.call("probe")) == 42, "VM Group baseline failed");
        axiom::generate_aot_file(binary, assembly, true);
        std::ifstream input(assembly);
        const std::string code{std::istreambuf_iterator<char>(input), {}};
        input.close();
        require(code.find("axiom_aot_execute") == std::string::npos &&
                    code.find("axiom_native_list_append") != std::string::npos,
                "Group must generate native list operations without a VM fallback");
        // A DLL function with a builtin-looking signature must still be rejected.
        auto external = compiled.program;
        for (auto &function : external.functions) {
            if (function.symbol == "_Cstring_____Fsizei") {
                function.flags = 0x20000000u;
            }
        }
        bool rejected = false;
        try {
            (void)axiom::generate_aot(external, true, {find_symbol});
        } catch (const axiom::SourceError &error) {
            rejected = error.message().find("native/external") != std::string::npos;
        }
        require(rejected, "external functions must not be mistaken for native builtins");
        if (argc >= 3) {
            axiom::build_aot(binary, assembly, object, linked,
                             {argv[1], argv[2], axiom::AotToolchainFlavor::system}, true);
            {
                Library library(linked);
                require(library.call<std::int64_t>("_Fprobei") == 42,
                        "native Group disagrees with VM");
                verify_host_abi(library);
            }
            for (const auto *fault :
                 {"mismatch", "empty", "missing", "capacity", "uninitialized"}) {
                require(trapped(fs::absolute(argv[0]), linked, fault),
                        std::string("native Group must trap: ") + fault);
            }
        }
        fs::remove_all(directory);
        std::cout << "native Group regression passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\nArtifacts kept in " << directory.string() << '\n';
        return 1;
    }
}
