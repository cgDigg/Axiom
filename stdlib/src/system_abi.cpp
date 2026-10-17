#include "AxiomStd.hpp"
#include "axiom/system.hpp"
#include <mutex>
#include <algorithm>

namespace {
thread_local std::string error_text;
thread_local std::string returned_text;
std::mutex config_mutex;

std::string text(Axiom::Str value) {
    if (!value)
        throw Axiom::Std::Error("null text argument");
    std::string result(value);
    if (result.size() > 512)
        throw Axiom::Std::Error("text exceeds 512 bytes");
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
    Axiom::Std::Config config;
    config.load(utf8Path(path));
    return function(config);
}

template <class Value>
bool writeConfig(Axiom::Str path, Axiom::Str section, Axiom::Str key, Value value) {
    return guard(false, [&] {
        return readConfig(path, [&](Axiom::Std::Config &config) {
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
        const int result = Axiom::Std::messageBox(text(title), text(message),
                                                  static_cast<Axiom::Std::MessageKind>(kind));
        if (result < 0)
            error_text = result == -1 ? "no graphical session or dialog backend available"
                                      : "MessageBox failed";
        return result;
    });
}

Axiom::Str system_error() {
    return error_text.c_str();
}

Axiom::Str config_get(Axiom::Str path, Axiom::Str section, Axiom::Str key, Axiom::Str fallback) {
    return guard<Axiom::Str>("", [&]() -> Axiom::Str {
        returned_text = readConfig(path, [&](const Axiom::Std::Config &config) {
            return config.get(text(section), text(key), text(fallback));
        });
        if (returned_text.size() > 512)
            throw Axiom::Std::Error("INI value exceeds 512-byte str capacity");
        return returned_text.c_str();
    });
}

Axiom::Int config_int(Axiom::Str path, Axiom::Str section, Axiom::Str key, Axiom::Int fallback) {
    return guard(fallback, [&] {
        return readConfig(path, [&](const Axiom::Std::Config &config) {
            return config.getInt(text(section), text(key), fallback);
        });
    });
}

Axiom::Bool config_bool(Axiom::Str path, Axiom::Str section, Axiom::Str key, Axiom::Bool fallback) {
    return guard(fallback, [&] {
        return readConfig(path, [&](const Axiom::Std::Config &config) {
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
        if (value < -4294967296LL || value > 4294967296LL)
            throw Axiom::Std::Error("integer outside Axiom range");
        return writeConfig(path, section, key, std::to_string(value));
    });
}

Axiom::Bool config_set_bool(Axiom::Str path, Axiom::Str section, Axiom::Str key,
                            Axiom::Bool value) {
    return writeConfig(path, section, key, value ? "true" : "false");
}

Axiom::Bool config_has(Axiom::Str path, Axiom::Str section, Axiom::Str key) {
    return guard(false, [&] {
        return readConfig(path, [&](const Axiom::Std::Config &config) {
            return config.has(text(section), text(key));
        });
    });
}

Axiom::Bool config_erase(Axiom::Str path, Axiom::Str section, Axiom::Str key) {
    return guard(false, [&] {
        return readConfig(path, [&](Axiom::Std::Config &config) {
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
