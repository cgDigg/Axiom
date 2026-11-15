#include "axiom/system.hpp"
#include "AxiomStd.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <cstdlib>

namespace {
void require(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}
} // namespace

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    using namespace Axiom::Std;
    const auto directory =
        std::filesystem::temp_directory_path() /
        ("axiom-system-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        std::filesystem::create_directories(directory);
        const auto path = directory / std::filesystem::path(u8"配置.ini");
        const auto encoded = (directory / "abi.ini").u8string();
        const std::string abi_path(encoded.begin(), encoded.end());
        require(_Fconfig_set_intsssib(abi_path.c_str(), "app", "count", 42), "C ABI write failed");
        require(_Fconfig_intsssii(abi_path.c_str(), "app", "count", 0) == 42, "C ABI read failed");
        require(_Fmessage_boxssii("test", "no UI", 99) == -3 && _Fsystem_errors()[0] != '\0',
                "C ABI error status failed");
        Config config;
        config.load(path);
        require(config.get("app", "missing", "fallback") == "fallback", "missing default failed");
        config.set("", "root", "yes");
        config.set("app", "title", "你好 = Axiom\nline\t\\end ");
        config.set("app", "count", "42");
        config.set("app", "enabled", "true");
        config.save(path);
        Config restored;
        restored.load(path);
        require(restored.get("app", "title") == config.get("app", "title"),
                "escaped text round trip failed");
        require(restored.getInt("app", "count", 0) == 42, "integer parse failed");
        require(restored.getBool("app", "enabled", false), "boolean parse failed");
        require(restored.erase("app", "count") && !restored.has("app", "count"), "erase failed");
        restored.save(path);
        restored.load(path);
        require(!restored.has("app", "count"), "atomic replacement failed");
        std::ofstream(path, std::ios::binary)
            << "\xef\xbb\xbf[app]\r\ncount=1\r\ncount=2\r\n; comment\r\n";
        restored.load(path);
        require(restored.getInt("app", "count", 0) == 2, "BOM/duplicate/CRLF parse failed");
        std::ofstream(path) << "malformed\n";
        bool failed = false;
        try {
            restored.load(path);
        } catch (const Error &) {
            failed = true;
        }
        require(failed && restored.getInt("app", "count", 0) == 2,
                "load must preserve state on error");
        restored.set("app", "bad", "12x");
        failed = false;
        try {
            (void)restored.getInt("app", "bad", 0);
        } catch (const Error &) {
            failed = true;
        }
        require(failed, "invalid integer accepted");
        failed = false;
        try {
            restored.set("app]", "x", "v");
        } catch (const Error &) {
            failed = true;
        }
        require(failed, "invalid section accepted");
        const auto large_path = directory / "large.ini";
        Config limits;
        limits.set("", "saved", "yes");
        std::ofstream(large_path, std::ios::binary) << std::string(1024 * 1024 + 1, 'x');
        failed = false;
        try {
            limits.load(large_path);
        } catch (const Error &) {
            failed = true;
        }
        require(failed && limits.get("", "saved") == "yes",
                "oversized input must preserve prior state");
        std::ofstream(large_path, std::ios::binary) << "#" << std::string(1024 * 1024 - 1, 'x');
        limits.load(large_path);
        require(!limits.has("", "saved"), "exact 1 MiB input without newline must be accepted");
        require(messageBox("test", "must not display", static_cast<MessageKind>(99)) == -3,
                "invalid message kind must not display UI");
#if !defined(_WIN32) && !defined(__APPLE__)
        unsetenv("DISPLAY");
        unsetenv("WAYLAND_DISPLAY");
        require(messageBox("test", "headless") == -1, "headless MessageBox must be unavailable");
        setenv("DISPLAY", "", 1);
        require(messageBox("test", "headless") == -1, "empty display must be treated as headless");
        require(argc == 2, "dialog probe missing");
        std::filesystem::create_symlink(argv[1], directory / "zenity");
        setenv("DISPLAY", ":axiom-test", 1);
        setenv("PATH", directory.c_str(), 1);
        setenv("AXIOM_DIALOG_TEST_EXIT", "0", 1);
        require(messageBox("Axiom ; $()", "literal ' \" text") == 1,
                "zenity argv or acceptance failed");
        setenv("AXIOM_DIALOG_TEST_EXIT", "1", 1);
        require(messageBox("Axiom ; $()", "literal ' \" text") == 0, "dialog dismissal failed");
        setenv("AXIOM_DIALOG_TEST_EXIT", "2", 1);
        require(messageBox("Axiom ; $()", "literal ' \" text") == -2, "dialog failure failed");
        std::filesystem::remove(directory / "zenity");
        std::filesystem::create_symlink(argv[1], directory / "kdialog");
        setenv("AXIOM_DIALOG_TEST_EXIT", "0", 1);
        require(messageBox("Axiom ; $()", "literal ' \" text") == 1, "kdialog fallback failed");
#endif
        std::filesystem::remove_all(directory);
        std::cout << "system standard library passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
