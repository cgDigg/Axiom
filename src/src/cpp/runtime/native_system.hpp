/*
 * Module: Defines the private configuration and platform service interfaces
 * shared by native runtime modules.
 */

#pragma once
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>
#include <map>

namespace axiom::native_system {
using Int = std::int64_t;
using Error = std::runtime_error;
enum class MessageKind {
    information,
    warning,
    error,
    question
};
// accepted=1, dismissed=0, unavailable=-1, failure=-2, invalid=-3.
int messageBox(const std::string &title, const std::string &text,
               MessageKind kind = MessageKind::information);

class Config {
  public:
    void load(const std::filesystem::path &path);
    void save(const std::filesystem::path &path) const;
    bool has(const std::string &section, const std::string &key) const;
    std::string get(const std::string &section, const std::string &key,
                    const std::string &fallback = {}) const;
    Int getInt(const std::string &section, const std::string &key, Int fallback) const;
    bool getBool(const std::string &section, const std::string &key, bool fallback) const;
    void set(const std::string &section, const std::string &key, std::string value);
    bool erase(const std::string &section, const std::string &key);

  private:
    std::map<std::string, std::map<std::string, std::string>> values_;
};
} // namespace axiom::native_system
