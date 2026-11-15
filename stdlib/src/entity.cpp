#include "axiom/entity.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>

namespace Axiom::Std {
struct String::Impl {
    std::string value;
};

struct File::Impl {
    std::filesystem::path path;
};

namespace {
bool is_single_utf8_character(std::string_view value) {
    if (value.empty())
        return false;

    const auto first = static_cast<unsigned char>(value.front());
    std::size_t width{};
    if (first <= 0x7f)
        width = 1;
    else if (first >= 0xc2 && first <= 0xdf)
        width = 2;
    else if (first >= 0xe0 && first <= 0xef)
        width = 3;
    else if (first >= 0xf0 && first <= 0xf4)
        width = 4;
    else
        return false;

    if (value.size() != width)
        return false;
    for (std::size_t index = 1; index < width; ++index) {
        const auto byte = static_cast<unsigned char>(value[index]);
        if (byte < 0x80 || byte > 0xbf)
            return false;
    }
    if (width == 3 && first == 0xe0 && static_cast<unsigned char>(value[1]) < 0xa0)
        return false;
    if (width == 3 && first == 0xed && static_cast<unsigned char>(value[1]) >= 0xa0)
        return false;
    if (width == 4 && first == 0xf0 && static_cast<unsigned char>(value[1]) < 0x90)
        return false;
    if (width == 4 && first == 0xf4 && static_cast<unsigned char>(value[1]) > 0x8f)
        return false;
    return true;
}

Int checked_size(std::uintmax_t value) {
    if (value > static_cast<std::uintmax_t>(std::numeric_limits<Int>::max()))
        throw Error("size exceeds Axiom Int range");
    return static_cast<Int>(value);
}

Int write_bytes(const std::filesystem::path &path, const char *data, std::size_t size,
                bool append) {
    std::ofstream stream(path, std::ios::binary | (append ? std::ios::app : std::ios::trunc));
    if (!stream)
        throw Error("cannot write file: " + path.string());
    stream.write(data, static_cast<std::streamsize>(size));
    if (!stream)
        throw Error("cannot finish writing file: " + path.string());
    return checked_size(size);
}
} // namespace

String::String() : impl_(new Impl) {
}

String::String(const char *value) : impl_(new Impl{value ? value : ""}) {
}

String::String(std::string value) : impl_(new Impl{std::move(value)}) {
}

String::String(std::string_view value) : impl_(new Impl{std::string(value)}) {
}

String::String(const String &other) : impl_(new Impl{other.impl_->value}) {
}

String::String(String &&other) : impl_(new Impl{std::move(other.impl_->value)}) {
}

String &String::operator=(const String &other) {
    if (this != &other) {
        auto *replacement = new Impl{other.impl_->value};
        delete impl_;
        impl_ = replacement;
    }
    return *this;
}

String &String::operator=(String &&other) {
    if (this != &other)
        impl_->value = std::move(other.impl_->value);
    return *this;
}

String::~String() {
    delete impl_;
}

Int String::size() const noexcept {
    return static_cast<Int>(impl_->value.size());
}

std::string String::index(Int position) const {
    if (position < 0 || static_cast<std::size_t>(position) >= impl_->value.size())
        throw Error("string index out of bounds");
    return std::string(1, impl_->value[static_cast<std::size_t>(position)]);
}

String String::upper() const {
    auto result = impl_->value;
    for (char &item : result)
        item = static_cast<char>(std::toupper(static_cast<unsigned char>(item)));
    return String(std::move(result));
}

String String::lower() const {
    auto result = impl_->value;
    for (char &item : result)
        item = static_cast<char>(std::tolower(static_cast<unsigned char>(item)));
    return String(std::move(result));
}

List<String> String::cut(const String &separator) const {
    if (!is_single_utf8_character(separator.value())) {
        throw Error("string.cut separator must contain exactly one character");
    }

    List<String> result;
    std::size_t begin{};
    for (;;) {
        const auto end = impl_->value.find(separator.value(), begin);
        (void)result.append(
            String(impl_->value.substr(begin, end == std::string::npos ? end : end - begin)));
        if (end == std::string::npos)
            break;
        begin = end + separator.value().size();
    }
    return result;
}

const std::string &String::value() const noexcept {
    return impl_->value;
}

const char *String::c_str() const noexcept {
    return impl_->value.c_str();
}

String String::paste(const String &left, const String &right) {
    return String(left.value() + right.value());
}

String String::int_str(Int value) {
    return String(std::to_string(value));
}

File::File(std::filesystem::path path) {
    if (path.empty())
        throw Error("file path is empty");
    std::ofstream stream(path, std::ios::app);
    if (!stream)
        throw Error("cannot initialize file: " + path.string());
    impl_ = new Impl{std::move(path)};
}

File::File(const File &other) : impl_(new Impl{other.impl_->path}) {
}

File::File(File &&other) : impl_(new Impl{std::move(other.impl_->path)}) {
}

File &File::operator=(const File &other) {
    if (this != &other) {
        auto *replacement = new Impl{other.impl_->path};
        delete impl_;
        impl_ = replacement;
    }
    return *this;
}

File &File::operator=(File &&other) {
    if (this != &other)
        impl_->path = std::move(other.impl_->path);
    return *this;
}

File::~File() {
    delete impl_;
}

String File::read() const {
    std::ifstream stream(impl_->path, std::ios::binary);
    if (!stream)
        throw Error("cannot read file: " + impl_->path.string());
    return String(std::string(std::istreambuf_iterator<char>(stream), {}));
}

Int File::write(const String &content) const {
    return write_bytes(impl_->path, content.value().data(), content.value().size(), true);
}

Int File::overwrite(const String &content) const {
    return write_bytes(impl_->path, content.value().data(), content.value().size(), false);
}

Int File::size() const {
    return checked_size(std::filesystem::file_size(impl_->path));
}

Bool File::binary() const {
    return read().value().find('\0') != std::string::npos;
}

List<Byte> File::bread() const {
    std::ifstream stream(impl_->path, std::ios::binary);
    if (!stream)
        throw Error("cannot read file: " + impl_->path.string());
    List<Byte> result;
    for (char value; stream.get(value);)
        (void)result.append(static_cast<Byte>(static_cast<unsigned char>(value)));
    return result;
}

Int File::bwrite(const List<Byte> &content) const {
    std::vector<Byte> bytes(content.begin(), content.end());
    return write_bytes(impl_->path, reinterpret_cast<const char *>(bytes.data()), bytes.size(),
                       true);
}

Int File::boverwrite(const List<Byte> &content) const {
    std::vector<Byte> bytes(content.begin(), content.end());
    return write_bytes(impl_->path, reinterpret_cast<const char *>(bytes.data()), bytes.size(),
                       false);
}

const std::filesystem::path &File::path() const noexcept {
    return impl_->path;
}

namespace Io {
Int print(const String &text) {
    std::cout << text.value();
    return text.size();
}

String input(const String &prompt) {
    std::cout << prompt.value();
    std::string value;
    std::getline(std::cin, value);
    return String(std::move(value));
}
} // namespace Io

namespace Object {
String to_string(Int value) {
    return String(std::to_string(value));
}

String to_string(Float value) {
    return String(std::to_string(value));
}

String to_string(Bool value) {
    return String(value ? "true" : "false");
}

String to_string(Byte value) {
    return String(std::to_string(value));
}

Int to_int(const String &value) {
    return std::stoll(value.value());
}

Float to_float(const String &value) {
    return std::stod(value.value());
}

Bool to_bool(const String &value) {
    if (value.value() == "true")
        return true;
    if (value.value() == "false")
        return false;
    throw Error("bool text must be 'true' or 'false'");
}

Byte to_byte(const String &value) {
    const auto result = std::stoll(value.value());
    if (result < 0 || result > std::numeric_limits<Byte>::max())
        throw Error("byte value out of range");
    return static_cast<Byte>(result);
}
} // namespace Object

namespace Cpp {
Int abs(Int value) {
    if (value == std::numeric_limits<Int>::min())
        throw Error("absolute value is out of range");
    return value < 0 ? -value : value;
}

Float sqrt(Float value) {
    return std::sqrt(value);
}

Float pow(Float base, Float exponent) {
    return std::pow(base, exponent);
}

Int min(Int left, Int right) {
    return std::min(left, right);
}

Int max(Int left, Int right) {
    return std::max(left, right);
}

String to_string(Int value) {
    return Object::to_string(value);
}

Int stoi(const String &value) {
    return Object::to_int(value);
}

Float stod(const String &value) {
    return Object::to_float(value);
}

Float sin(Float value) {
    return std::sin(value);
}

Float cos(Float value) {
    return std::cos(value);
}
} // namespace Cpp

} // namespace Axiom::Std
