#include "AxiomStd.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

namespace {
void require(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}
} // namespace

int main() {
    const auto directory =
        std::filesystem::temp_directory_path() /
        ("axiom-native-system-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        std::filesystem::create_directories(directory);
        const auto file = (directory / "settings.ini").string();
        require(config_get(file.c_str(), "app", "absent", "fallback") == std::string("fallback"),
                "missing fallback");
        require(config_set(file.c_str(), "app", "text", "first\nsecond=42"), "config write failed");
        require(config_get(file.c_str(), "app", "text", "") == std::string("first\nsecond=42"),
                "config round trip failed");
        require(config_set_int(file.c_str(), "app", "number", 42), "integer write failed");
        require(config_int(file.c_str(), "app", "number", 0) == 42, "integer read failed");
        require(config_set_bool(file.c_str(), "app", "flag", true), "bool write failed");
        require(config_bool(file.c_str(), "app", "flag", false), "bool read failed");
        require(config_has(file.c_str(), "app", "number"), "has failed");
        require(config_erase(file.c_str(), "app", "number"), "erase failed");
        require(!config_has(file.c_str(), "app", "number"), "erase did not persist");
        require(path_exists(file.c_str()) && path_is_file(file.c_str()), "file query failed");
        require(path_is_dir(directory.string().c_str()), "directory query failed");
        require(path_filename(file.c_str()) == std::string("settings.ini"), "filename failed");
        require(path_extension(file.c_str()) == std::string(".ini"), "extension failed");
        require(!config_set(file.c_str(), "bad\nsection", "key", "value"),
                "invalid section accepted");
        require(!std::string(system_error()).empty(), "missing diagnostic");
        require(message_box("title", "text", 99) == -3, "invalid dialog mode accepted");
        const auto error = std::string(system_error());
        std::thread other([&] {
            (void)path_exists(file.c_str());
        });
        other.join();
        require(system_error() == error, "error state is not thread local");
        require(_Fpath_existssb(file.c_str()), "mangled path ABI missing");
        std::filesystem::remove_all(directory);
        std::cout << "SDK-native system ABI checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        std::filesystem::remove_all(directory);
        return 1;
    }
}
