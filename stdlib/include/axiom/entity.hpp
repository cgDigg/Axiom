#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#if defined(AXIOM_STDLIB_BUILD)
#define AXIOM_STDLIB_API __declspec(dllexport)
#else
#define AXIOM_STDLIB_API __declspec(dllimport)
#endif
#else
#define AXIOM_STDLIB_API __attribute__((visibility("default")))
#endif

namespace Axiom::Std {

using Int = std::int64_t;
using Float = double;
using Bool = bool;
using Byte = std::uint8_t;

class Error : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

template <class T> class List;

class AXIOM_STDLIB_API String {
  public:
    String();
    String(const char *value);
    String(std::string value);
    String(std::string_view value);
    String(const String &other);
    String(String &&other);
    String &operator=(const String &other);
    String &operator=(String &&other);
    ~String();

    [[nodiscard]] Int size() const noexcept;
    [[nodiscard]] std::string index(Int position) const;
    [[nodiscard]] String upper() const;
    [[nodiscard]] String lower() const;
    [[nodiscard]] List<String> cut(const String &separator) const;
    [[nodiscard]] const std::string &value() const noexcept;
    [[nodiscard]] const char *c_str() const noexcept;

    [[nodiscard]] static String paste(const String &left, const String &right);
    [[nodiscard]] static String int_str(Int value);

    friend bool operator==(const String &left, const String &right) {
        return left.value() == right.value();
    }

  private:
    struct Impl;
    Impl *impl_{};
};

class AXIOM_STDLIB_API File {
  public:
    explicit File(std::filesystem::path path);
    File(const File &other);
    File(File &&other);
    File &operator=(const File &other);
    File &operator=(File &&other);
    ~File();

    [[nodiscard]] String read() const;
    [[nodiscard]] Int write(const String &content) const;
    [[nodiscard]] Int overwrite(const String &content) const;
    [[nodiscard]] Int size() const;
    [[nodiscard]] Bool binary() const;
    [[nodiscard]] List<Byte> bread() const;
    [[nodiscard]] Int bwrite(const List<Byte> &content) const;
    [[nodiscard]] Int boverwrite(const List<Byte> &content) const;
    [[nodiscard]] const std::filesystem::path &path() const noexcept;

  private:
    struct Impl;
    Impl *impl_{};
};

namespace detail {
template <class> inline constexpr bool is_list = false;
template <class T> inline constexpr bool is_list<List<T>> = true;
} // namespace detail

template <class T> class List {
    static_assert(!detail::is_list<std::remove_cvref_t<T>>, "nested Axiom List is not allowed");
    static_assert(!std::is_void_v<T>, "Axiom List element cannot be void");

  public:
    using value_type = T;

    List() = default;

    List(std::initializer_list<T> values) : values_(values) {
    }

    [[nodiscard]] Int append(T value) {
        values_.push_back(std::move(value));
        return size();
    }

    [[nodiscard]] Int erase(Int index) {
        values_.erase(values_.begin() + checked_index(index));
        return size();
    }

    [[nodiscard]] Int size() const noexcept {
        return static_cast<Int>(values_.size());
    }

    [[nodiscard]] decltype(auto) operator[](Int index) {
        return values_.at(checked_index(index));
    }

    [[nodiscard]] decltype(auto) operator[](Int index) const {
        return values_.at(checked_index(index));
    }

    [[nodiscard]] auto begin() noexcept {
        return values_.begin();
    }

    [[nodiscard]] auto end() noexcept {
        return values_.end();
    }

    [[nodiscard]] auto begin() const noexcept {
        return values_.begin();
    }

    [[nodiscard]] auto end() const noexcept {
        return values_.end();
    }

  private:
    [[nodiscard]] std::size_t checked_index(Int index) const {
        if (index < 0 || static_cast<std::size_t>(index) >= values_.size())
            throw Error("List index out of bounds");
        return static_cast<std::size_t>(index);
    }

    std::vector<T> values_;
};

namespace Io {
AXIOM_STDLIB_API Int print(const String &text);
AXIOM_STDLIB_API String input(const String &prompt);
} // namespace Io

namespace Object {
AXIOM_STDLIB_API String to_string(Int value);
AXIOM_STDLIB_API String to_string(Float value);
AXIOM_STDLIB_API String to_string(Bool value);
AXIOM_STDLIB_API String to_string(Byte value);
AXIOM_STDLIB_API Int to_int(const String &value);
AXIOM_STDLIB_API Float to_float(const String &value);
AXIOM_STDLIB_API Bool to_bool(const String &value);
AXIOM_STDLIB_API Byte to_byte(const String &value);
} // namespace Object

namespace Cpp {
inline constexpr Float PI = 3.1415926535;
AXIOM_STDLIB_API Int abs(Int value);
AXIOM_STDLIB_API Float sqrt(Float value);
AXIOM_STDLIB_API Float pow(Float base, Float exponent);
AXIOM_STDLIB_API Int min(Int left, Int right);
AXIOM_STDLIB_API Int max(Int left, Int right);
AXIOM_STDLIB_API String to_string(Int value);
AXIOM_STDLIB_API Int stoi(const String &value);
AXIOM_STDLIB_API Float stod(const String &value);
AXIOM_STDLIB_API Float sin(Float value);
AXIOM_STDLIB_API Float cos(Float value);
} // namespace Cpp

} // namespace Axiom::Std
