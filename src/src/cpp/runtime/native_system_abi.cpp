/*
 * Module: Translates the exported scalar C ABI into platform filesystem,
 * configuration and dialog operations.
 */

#include "AxiomStd.hpp"
#include "native_system.hpp"
#include <mutex>
#include <algorithm>
#include <cstdlib>
#include <memory>

namespace {
thread_local std::string error_text;
thread_local std::string returned_text;
std::mutex config_mutex;

std::string text(Axiom::Str value) {
    if (!value)
        throw axiom::native_system::Error("null text argument");
    std::string result(value);
    return result;
}

template <class Result, class Function> Result guard(Result fallback, Function function) noexcept {
    try {
        error_text.clear();
        return function();
    } catch (const std::exception &error) {
        try {
            error_text = error.what();
            error_text.resize(std::min<std::size_t>(error_text.size(), 512));
        } catch (...) {
        }
    } catch (...) {
        try {
            error_text = "unknown system library error";
        } catch (...) {
        }
    }
    return fallback;
}

std::filesystem::path utf8Path(Axiom::Str path) {
    const auto value = text(path);
    std::u8string encoded;
    for (unsigned char byte : value)
        encoded.push_back(static_cast<char8_t>(byte));
    return std::filesystem::path(encoded);
}

template <class Function> auto readConfig(Axiom::Str path, Function function) {
    std::lock_guard lock(config_mutex);
    axiom::native_system::Config config;
    config.load(utf8Path(path));
    return function(config);
}

template <class Value>
bool writeConfig(Axiom::Str path, Axiom::Str section, Axiom::Str key, Value value) {
    return guard(false, [&] {
        return readConfig(path, [&](axiom::native_system::Config &config) {
            config.set(text(section), text(key), value);
            config.save(utf8Path(path));
            return true;
        });
    });
}
} // namespace

Axiom::Int message_box(Axiom::Str title, Axiom::Str message, Axiom::Int kind) {
    return guard<Axiom::Int>(-2, [&]() -> Axiom::Int {
        if (kind < 0 || kind > 3) {
            error_text = "invalid MessageBox kind";
            return -3;
        }
        const int result = axiom::native_system::messageBox(
            text(title), text(message), static_cast<axiom::native_system::MessageKind>(kind));
        if (result < 0)
            error_text = result == -1 ? "no graphical session or dialog backend available"
                                      : "MessageBox failed";
        return result;
    });
}

Axiom::Str system_error() {
    return error_text.c_str();
}

namespace {
template <class Predicate> bool path_query(Axiom::Str path, Predicate predicate) {
    return guard(false, [&] {
        std::error_code error;
        const auto status = std::filesystem::status(utf8Path(path), error);
        if (error == std::errc::no_such_file_or_directory || error == std::errc::not_a_directory)
            return false;
        if (error)
            throw axiom::native_system::Error(error.message());
        return predicate(status);
    });
}

Axiom::Str path_result(const std::filesystem::path &path) {
    const auto encoded = path.u8string();
    returned_text.assign(encoded.begin(), encoded.end());
    return returned_text.c_str();
}
} // namespace

Axiom::Bool path_exists(Axiom::Str path) {
    return path_query(path, [](auto status) {
        return std::filesystem::exists(status);
    });
}

Axiom::Bool path_is_file(Axiom::Str path) {
    return path_query(path, [](auto status) {
        return std::filesystem::is_regular_file(status);
    });
}

Axiom::Bool path_is_dir(Axiom::Str path) {
    return path_query(path, [](auto status) {
        return std::filesystem::is_directory(status);
    });
}

Axiom::Str path_filename(Axiom::Str path) {
    return guard<Axiom::Str>("", [&] {
        return path_result(utf8Path(path).filename());
    });
}

Axiom::Str path_parent(Axiom::Str path) {
    return guard<Axiom::Str>("", [&] {
        return path_result(utf8Path(path).parent_path());
    });
}

Axiom::Str path_join(Axiom::Str left, Axiom::Str right) {
    return guard<Axiom::Str>("", [&] {
        return path_result(utf8Path(left) / utf8Path(right));
    });
}

Axiom::Bool _Fpath_existssb(Axiom::Str path) {
    return path_exists(path);
}

Axiom::Str path_extension(Axiom::Str path) {
    return guard<Axiom::Str>("", [&] {
        return path_result(utf8Path(path).extension());
    });
}

Axiom::Str path_stem(Axiom::Str path) {
    return guard<Axiom::Str>("", [&] {
        return path_result(utf8Path(path).stem());
    });
}

Axiom::Str path_absolute(Axiom::Str path) {
    return guard<Axiom::Str>("", [&] {
        return path_result(std::filesystem::absolute(utf8Path(path)).lexically_normal());
    });
}

Axiom::Bool path_is_absolute(Axiom::Str path) {
    return guard(false, [&] {
        return utf8Path(path).is_absolute();
    });
}

Axiom::Str _Fpath_extensionss(Axiom::Str path) {
    return path_extension(path);
}

Axiom::Str _Fpath_stemss(Axiom::Str path) {
    return path_stem(path);
}

Axiom::Str _Fpath_absolutess(Axiom::Str path) {
    return path_absolute(path);
}

Axiom::Bool _Fpath_is_absolutesb(Axiom::Str path) {
    return path_is_absolute(path);
}

Axiom::Bool _Fpath_is_filesb(Axiom::Str path) {
    return path_is_file(path);
}

Axiom::Bool _Fpath_is_dirsb(Axiom::Str path) {
    return path_is_dir(path);
}

Axiom::Str _Fpath_filenamess(Axiom::Str path) {
    return path_filename(path);
}

Axiom::Str _Fpath_parentss(Axiom::Str path) {
    return path_parent(path);
}

Axiom::Str _Fpath_joinsss(Axiom::Str left, Axiom::Str right) {
    return path_join(left, right);
}

Axiom::Str config_get(Axiom::Str path, Axiom::Str section, Axiom::Str key, Axiom::Str fallback) {
    return guard<Axiom::Str>("", [&]() -> Axiom::Str {
        returned_text = readConfig(path, [&](const axiom::native_system::Config &config) {
            return config.get(text(section), text(key), text(fallback));
        });
        return returned_text.c_str();
    });
}

Axiom::Int config_int(Axiom::Str path, Axiom::Str section, Axiom::Str key, Axiom::Int fallback) {
    return guard(fallback, [&] {
        return readConfig(path, [&](const axiom::native_system::Config &config) {
            return config.getInt(text(section), text(key), fallback);
        });
    });
}

Axiom::Bool config_bool(Axiom::Str path, Axiom::Str section, Axiom::Str key, Axiom::Bool fallback) {
    return guard(fallback, [&] {
        return readConfig(path, [&](const axiom::native_system::Config &config) {
            return config.getBool(text(section), text(key), fallback);
        });
    });
}

Axiom::Bool config_set(Axiom::Str path, Axiom::Str section, Axiom::Str key, Axiom::Str value) {
    return guard(false, [&] {
        return writeConfig(path, section, key, text(value));
    });
}

Axiom::Bool config_set_int(Axiom::Str path, Axiom::Str section, Axiom::Str key, Axiom::Int value) {
    return guard(false, [&] {
        return writeConfig(path, section, key, std::to_string(value));
    });
}

Axiom::Bool config_set_bool(Axiom::Str path, Axiom::Str section, Axiom::Str key,
                            Axiom::Bool value) {
    return writeConfig(path, section, key, value ? "true" : "false");
}

Axiom::Bool config_has(Axiom::Str path, Axiom::Str section, Axiom::Str key) {
    return guard(false, [&] {
        return readConfig(path, [&](const axiom::native_system::Config &config) {
            return config.has(text(section), text(key));
        });
    });
}

Axiom::Bool config_erase(Axiom::Str path, Axiom::Str section, Axiom::Str key) {
    return guard(false, [&] {
        return readConfig(path, [&](axiom::native_system::Config &config) {
            const bool erased = config.erase(text(section), text(key));
            if (erased)
                config.save(utf8Path(path));
            return erased;
        });
    });
}

Axiom::Int _Fmessage_boxssii(Axiom::Str a, Axiom::Str b, Axiom::Int c) {
    return message_box(a, b, c);
}

Axiom::Str _Fsystem_errors() {
    return system_error();
}

Axiom::Str _Fconfig_getsssss(Axiom::Str a, Axiom::Str b, Axiom::Str c, Axiom::Str d) {
    return config_get(a, b, c, d);
}

Axiom::Int _Fconfig_intsssii(Axiom::Str a, Axiom::Str b, Axiom::Str c, Axiom::Int d) {
    return config_int(a, b, c, d);
}

Axiom::Bool _Fconfig_boolsssbb(Axiom::Str a, Axiom::Str b, Axiom::Str c, Axiom::Bool d) {
    return config_bool(a, b, c, d);
}

Axiom::Bool _Fconfig_setssssb(Axiom::Str a, Axiom::Str b, Axiom::Str c, Axiom::Str d) {
    return config_set(a, b, c, d);
}

Axiom::Bool _Fconfig_set_intsssib(Axiom::Str a, Axiom::Str b, Axiom::Str c, Axiom::Int d) {
    return config_set_int(a, b, c, d);
}

Axiom::Bool _Fconfig_set_boolsssbb(Axiom::Str a, Axiom::Str b, Axiom::Str c, Axiom::Bool d) {
    return config_set_bool(a, b, c, d);
}

Axiom::Bool _Fconfig_hassssb(Axiom::Str a, Axiom::Str b, Axiom::Str c) {
    return config_has(a, b, c);
}

Axiom::Bool _Fconfig_erasesssb(Axiom::Str a, Axiom::Str b, Axiom::Str c) {
    return config_erase(a, b, c);
}

// OS service extensions share the existing thread-local error state.
Axiom::Bool axos_mkdir(Axiom::Str path) {
    return guard(false, [&] { return std::filesystem::create_directory(utf8Path(path)); });
}

Axiom::Bool axos_makedirs(Axiom::Str path) {
    return guard(false, [&] { return std::filesystem::create_directories(utf8Path(path)); });
}

Axiom::Bool axos_remove(Axiom::Str path) {
    return guard(false, [&] { return std::filesystem::remove(utf8Path(path)); });
}

Axiom::Bool axos_rename(Axiom::Str source, Axiom::Str destination) {
    return guard(false, [&] {
        std::filesystem::rename(utf8Path(source), utf8Path(destination));
        return true;
    });
}

Axiom::Str axos_listdir(Axiom::Str path) {
    return guard<Axiom::Str>(nullptr, [&]() -> Axiom::Str {
        std::vector<std::string> names;
        for (const auto &entry : std::filesystem::directory_iterator(utf8Path(path))) {
            const auto encoded = entry.path().filename().u8string();
            names.emplace_back(encoded.begin(), encoded.end());
        }
        std::sort(names.begin(), names.end());
        std::string output = "[";
        for (const auto &name : names) {
            if (output.size() > 1)
                output += ',';
            const auto *encoded = axjson_quote(name.c_str());
            if (!encoded)
                throw axiom::native_system::Error("cannot encode directory entry");
            output += encoded;
        }
        output += ']';
        returned_text = std::move(output);
        return returned_text.c_str();
    });
}

Axiom::Str axos_getenv(Axiom::Str name, Axiom::Str fallback) {
    return guard<Axiom::Str>(nullptr, [&]() -> Axiom::Str {
#ifdef _WIN32
        char *value = nullptr;
        std::size_t length{};
        if (_dupenv_s(&value, &length, name) != 0)
            throw axiom::native_system::Error("cannot read environment variable");
        std::unique_ptr<char, decltype(&std::free)> storage(value, std::free);
        returned_text = value ? value : fallback;
#else
        const auto *value = std::getenv(name);
        returned_text = value ? value : fallback;
#endif
        return returned_text.c_str();
    });
}

Axiom::Bool _Faxos_mkdirsb(Axiom::Str path) { return axos_mkdir(path); }
Axiom::Bool _Faxos_makedirssb(Axiom::Str path) { return axos_makedirs(path); }
Axiom::Bool _Faxos_removesb(Axiom::Str path) { return axos_remove(path); }
Axiom::Bool _Faxos_renamessb(Axiom::Str source, Axiom::Str destination) {
    return axos_rename(source, destination);
}
Axiom::Str _Faxos_listdirss(Axiom::Str path) { return axos_listdir(path); }
Axiom::Str _Faxos_getenvsss(Axiom::Str name, Axiom::Str fallback) {
    return axos_getenv(name, fallback);
}
