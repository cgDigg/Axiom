#include <cstdint>
#include <string>
#ifdef _WIN32
#define EXPORT extern "C" __declspec(dllexport)
#else
#define EXPORT extern "C" __attribute__((visibility("default")))
#endif

EXPORT std::int64_t _Faddiii(std::int64_t left, std::int64_t right) {
    return left + right;
}

EXPORT double _Fhalfif(std::int64_t value) {
    return static_cast<double>(value) / 2.0;
}

EXPORT const char *_Flabelis(std::int64_t value) {
    static thread_local std::string text;
    text = "value=" + std::to_string(value);
    return text.c_str();
}

EXPORT void _Fobserveiv(std::int64_t) {
}

EXPORT std::int64_t _Fmixifybi(std::int64_t value, double delta, std::uint8_t byte, bool flag) {
    return value + static_cast<std::int64_t>(delta) + byte + (flag ? 1 : 0);
}

EXPORT const char *_Fechoss(const char *text) {
    return text;
}

EXPORT bool _Ftruthbb(bool value) {
    return value;
}

EXPORT std::uint8_t _Fidentityyy(std::uint8_t value) {
    return value;
}
