#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace mclang {

class string_value {
public:
    std::string value;

    string_value() = default;
    string_value(const char* text) : value(text) {}
    string_value(std::string text) : value(std::move(text)) {}

    std::int64_t size() const { return static_cast<std::int64_t>(value.size()); }
    std::string index(std::int64_t index) const {
        if (index < 0 || static_cast<std::size_t>(index) >= value.size()) {
            throw std::out_of_range("string index out of range");
        }
        return std::string(1, value[static_cast<std::size_t>(index)]);
    }
    static string_value paste(const string_value& left, const string_value& right) {
        return string_value(left.value + right.value);
    }
    static string_value int_str(std::int64_t number) {
        return string_value(std::to_string(number));
    }
};

namespace file {
inline std::filesystem::path current_path;

inline std::int64_t init(const std::string& name) {
    current_path = name;
    std::ofstream(current_path, std::ios::app).close();
    return 0;
}
inline string_value read() {
    std::ifstream stream(current_path);
    return string_value(std::string(std::istreambuf_iterator<char>(stream), {}));
}
inline std::int64_t write(const string_value& content) {
    std::ofstream stream(current_path, std::ios::app);
    stream << content.value;
    return static_cast<std::int64_t>(content.value.size());
}
inline std::int64_t overwrite(const string_value& content) {
    std::ofstream stream(current_path, std::ios::trunc);
    stream << content.value;
    return static_cast<std::int64_t>(content.value.size());
}
inline std::int64_t size() { return static_cast<std::int64_t>(std::filesystem::file_size(current_path)); }
inline bool binary() {
    std::ifstream stream(current_path, std::ios::binary);
    std::string data(std::istreambuf_iterator<char>(stream), {});
    for (unsigned char ch : data) if (ch == 0) return true;
    return false;
}
inline std::vector<std::uint8_t> bread() {
    std::ifstream stream(current_path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), {}};
}
inline std::int64_t bwrite(const std::vector<std::uint8_t>& content) {
    std::ofstream stream(current_path, std::ios::binary | std::ios::app);
    stream.write(reinterpret_cast<const char*>(content.data()), static_cast<std::streamsize>(content.size()));
    return static_cast<std::int64_t>(content.size());
}
inline std::int64_t boverwrite(const std::vector<std::uint8_t>& content) {
    std::ofstream stream(current_path, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(content.data()), static_cast<std::streamsize>(content.size()));
    return static_cast<std::int64_t>(content.size());
}
} // namespace file

namespace oiput {
inline std::int64_t printf(const string_value& text) {
    std::cout << text.value;
    return static_cast<std::int64_t>(text.value.size());
}
inline string_value input(const string_value& prompt) {
    std::cout << prompt.value;
    std::string value;
    std::getline(std::cin, value);
    return string_value(value);
}
} // namespace oiput

namespace object {
inline std::string int_str(std::int64_t value) { return std::to_string(value); }
inline string_value int_string(std::int64_t value) { return string_value(std::to_string(value)); }
inline std::int64_t str_int(const std::string& value) { return std::stoll(value); }
inline double str_float(const std::string& value) { return std::stod(value); }
inline bool str_bool(const std::string& value) { return value == "true"; }
inline std::string string_str(const string_value& value) { return value.value; }
inline std::int64_t string_int(const string_value& value) { return std::stoll(value.value); }
inline double string_float(const string_value& value) { return std::stod(value.value); }
inline bool string_bool(const string_value& value) { return value.value == "true"; }
inline string_value str_string(const std::string& value) { return string_value(value); }
} // namespace object

} // namespace mclang
