#include "axiom/language.hpp"
#include "axiom/aot.hpp"
#include "axiom/jit.hpp"
#include "AxiomStd.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {
void require(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}

int run(const std::filesystem::path &path) {
#ifdef _WIN32
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(path.c_str(), nullptr, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                        nullptr, &startup, &process))
        throw std::runtime_error("cannot launch pathlib AOT test");
    const auto waited = WaitForSingleObject(process.hProcess, 15000);
    if (waited != WAIT_OBJECT_0)
        TerminateProcess(process.hProcess, 1);
    DWORD code{};
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return waited == WAIT_OBJECT_0 ? static_cast<int>(code) : -1;
#else
    const auto child = fork();
    if (child < 0)
        throw std::runtime_error("cannot fork pathlib AOT test");
    if (child == 0) {
        execl(path.c_str(), path.c_str(), static_cast<char *>(nullptr));
        _exit(127);
    }
    int status{};
    if (waitpid(child, &status, 0) != child)
        return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 3 && argc != 5)
        return 2;
    const auto directory =
        std::filesystem::temp_directory_path() /
        ("axiom-pathlib-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto old = std::filesystem::current_path();
    try {
        std::filesystem::create_directories(directory / "std");
        const std::filesystem::path extension = argv[1], wrapper = argv[2];
        std::filesystem::copy_file(extension, directory / extension.filename());
        std::filesystem::copy_file(wrapper, directory / "std/pathlib.axbin");
        auto symbol = wrapper;
        symbol.replace_extension(".symbol");
        std::filesystem::copy_file(symbol, directory / "std/pathlib.symbol");
        for (const auto *module : {"text", "numbers", "encoding", "hash"}) {
            for (const auto *suffix : {".axbin", ".symbol"}) {
                const auto name = std::string(module) + suffix;
                std::filesystem::copy_file(wrapper.parent_path() / name, directory / "std" / name);
            }
        }
        std::filesystem::current_path(directory);
        std::ofstream("data.txt") << "data";
        std::ofstream(std::filesystem::path(u8"文件.txt")) << "unicode";
        require(path_exists("data.txt") && path_is_file("data.txt") && !path_is_dir("data.txt"),
                "file query");
        require(path_exists("std") && path_is_dir("std") && !path_is_file("std"),
                "directory query");
        require(!path_exists("missing") && system_error()[0] == '\0', "missing is not an error");
        require(!path_exists("data.txt/child") && system_error()[0] == '\0',
                "non-directory ancestor");
        require(!path_exists(nullptr) && system_error()[0] != '\0', "null argument error");
        require(std::string(path_filename(std::string(1024, 'a').c_str())) ==
                    std::string(1024, 'a'),
                "dynamic path text");
        require(std::string(path_filename("std/name.txt")) == "name.txt" &&
                    system_error()[0] == '\0',
                "filename and error reset");
        require(std::string(path_parent("std/name.txt")) == "std", "parent");
        require(std::filesystem::path(path_join("std", "name.txt")) ==
                    std::filesystem::path("std/name.txt"),
                "join");
        require(!std::string(path_join(std::string(510, 'a').c_str(), "bbbb")).empty() &&
                    system_error()[0] == '\0',
                "dynamic join result");
        std::error_code error;
        std::filesystem::create_symlink("data.txt", "link", error);
        if (!error) {
            require(path_is_file("link"), "symlink target");
            std::filesystem::remove("data.txt");
            require(!path_exists("link") && system_error()[0] == '\0', "dangling symlink");
            std::ofstream("data.txt") << "data";
        }
        std::ofstream("main.ax") << R"(
from std import pathlib;
from std import text;
from std import numbers;
from std import encoding;
from std import hash;
import std;
func main:int(){
    if not std::pathlib::exists("data.txt");{return 1;}
    if not std::pathlib::is_file("data.txt");{return 2;}
    if not std::pathlib::is_dir("std");{return 3;}
    if std::pathlib::exists("missing");{return 4;}
    if std::pathlib::error()!="";{return 5;}
    if std::pathlib::filename("std/name.txt")!="name.txt";{return 6;}
    if std::pathlib::parent("std/name.txt")!="std";{return 7;}
    if not std::pathlib::exists(std::pathlib::join("std",".."));{return 8;}
    if not std::pathlib::is_file("文件.txt");{return 9;}
    if std::pathlib::extension("archive.tar.gz")!=".gz";{return 10;}
    if std::pathlib::stem("archive.tar.gz")!="archive.tar";{return 11;}
    if not std::pathlib::is_absolute(std::pathlib::absolute("data.txt"));{return 12;}
    if std::numbers::gcd(-48,18)!=6;{return 13;}
    if std::numbers::gcd(0,0)!=0;{return 14;}
    if std::numbers::clamp(100,-5,5)!=5;{return 15;}
    if not std::numbers::is_power_of_two(4294967296);{return 16;}
    if std::numbers::is_power_of_two(0);{return 17;}
    if std::numbers::is_power_of_two(-2);{return 29;}
    if std::numbers::gcd(-4294967296,0)!=4294967296;{return 30;}
    value message:string="  hello\t\n"S;
    if std::text::trim(message)!="hello"S;{return 18;}
    if std::text::find("abab"S,"ab"S,1)!=2;{return 19;}
    if std::text::find("aaaaab"S,"aaab"S,0)!=2;{return 39;}
    if std::text::find("abcabcabd"S,"abcabd"S,0)!=3;{return 40;}
    if not std::text::contains("a\0b"S,"\0"S);{return 20;}
    if not std::text::starts_with("abc"S,""S);{return 21;}
    if not std::text::ends_with("abc"S,"bc"S);{return 22;}
    if std::text::find("a"S,"long"S,0)!=-1;{return 31;}
    if std::text::find("a"S,""S,1)!=1;{return 32;}
    if std::text::trim(" \t\r\n"S).size()!=0;{return 33;}
    if std::text::ends_with("a"S,"aa"S);{return 34;}
    if std::text::slice("a\0b"S,1,2)!="\0"S;{return 35;}
    value bytes:List<byte> = List<byte>();
    value i:int=0;
    while i<256;{bytes.new(oiput::int_byte(i));i++;}
    value encoded:string=std::encoding::hex_encode(bytes);
    if encoded.size()!=512;{return 23;}
    value decoded:List<byte> = std::encoding::hex_decode(encoded);
    i=0;
    while i<256;{if decoded[i]!=bytes[i];{return 24;}i++;}
    if std::encoding::hex_decode("aB"S)[0]!=oiput::int_byte(171);{return 25;}
    value check:string="123456789"S;
    if std::hash::crc32(check.bytes())!=3421780262;{return 26;}
    if std::hash::adler32(check.bytes())!=152961502;{return 27;}
    value empty:List<byte> = List<byte>();
    if std::hash::crc32(empty)!=0 or std::hash::adler32(empty)!=1;{return 36;}
    if std::encoding::hex_encode(empty).size()!=0;{return 37;}
    if std::encoding::hex_decode(""S).size()!=0;{return 38;}
    return 42;
}
)";
        auto program = axiom::compile_file(directory / "main.ax", {directory / "std"});
        require(std::get<std::int64_t>(axiom::VirtualMachine(program, directory).call("main")) ==
                    42,
                "VM wrapper");
        require(std::get<std::int64_t>(axiom::ExecutionEngine(program, directory).call("main")) ==
                    42,
                "mixed JIT wrapper");
        std::ofstream("invalid.ax") << R"(
from std import encoding;
from std import numbers;
from std import text;
import std;
func main:int(){
    value caught:int=0;
    try {std::encoding::hex_decode("g0"S);}catch(Error){caught++;}
    try {std::encoding::hex_decode("0"S);}catch(Error){caught++;}
    try {std::numbers::clamp(0,5,1);}catch(Error){caught++;}
    try {std::text::find("a"S,"b"S,-1);}catch(Error){caught++;}
    try {std::text::slice("a"S,1,0);}catch(Error){caught++;}
    value empty:List<byte> = List<byte>();
    try {std::encoding::hex_range(empty,-1,0);}catch(Error){caught++;}
    return caught;
}
)";
        auto invalid = axiom::compile_file(directory / "invalid.ax", {directory / "std"});
        require(std::get<std::int64_t>(axiom::VirtualMachine(invalid, directory).call("main")) == 6,
                "module error checks");
        axiom::bytecode::write_file(program, directory / "main.axbin");
        axiom::generate_aot_file(directory / "main.axbin",
                                 directory / ("main" + std::string(axiom::assembly_file_extension(
                                                           axiom::configured_assembly_syntax()))));
        if (argc == 5) {
            const auto assembly = directory / ("main" + std::string(axiom::assembly_file_extension(
                                                            axiom::configured_assembly_syntax())));
            const auto object = directory / ("main" + std::string(axiom::object_file_extension()));
            const auto executable = directory / "pathlib-test.exe";
            axiom::build_aot(directory / "main.axbin", assembly, object, executable,
                             {argv[3], argv[4], axiom::AotToolchainFlavor::system});
            require(run(executable) == 42, "native AOT execution");
        }
        std::filesystem::current_path(old);
        std::filesystem::remove_all(directory);
        std::cout << "Pathlib ABI, VM, AOT generation and package tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::filesystem::current_path(old);
        std::filesystem::remove_all(directory);
        std::cerr << error.what() << '\n';
        return 1;
    }
}
