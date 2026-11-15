#pragma once
#include "axiom/entity.hpp"
#include <map>

namespace Axiom::Std {
enum class MessageKind {
    information,
    warning,
    error,
    question
};
// accepted=1, dismissed=0, unavailable=-1, failure=-2, invalid=-3.
AXIOM_STDLIB_API int messageBox(const std::string &title, const std::string &text,
                                MessageKind kind = MessageKind::information);

class Config {
  public:
    AXIOM_STDLIB_API void load(const std::filesystem::path &path);
    AXIOM_STDLIB_API void save(const std::filesystem::path &path) const;
    AXIOM_STDLIB_API bool has(const std::string &section, const std::string &key) const;
    AXIOM_STDLIB_API std::string get(const std::string &section, const std::string &key,
                                     const std::string &fallback = {}) const;
    AXIOM_STDLIB_API Int getInt(const std::string &section, const std::string &key,
                                Int fallback) const;
    AXIOM_STDLIB_API bool getBool(const std::string &section, const std::string &key,
                                  bool fallback) const;
    AXIOM_STDLIB_API void set(const std::string &section, const std::string &key,
                              std::string value);
    AXIOM_STDLIB_API bool erase(const std::string &section, const std::string &key);

  private:
    std::map<std::string, std::map<std::string, std::string>> values_;
};
} // namespace Axiom::Std
