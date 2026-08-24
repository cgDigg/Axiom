#pragma once
#include <filesystem>
#include <iosfwd>

bool is_legacy_lbc(const std::filesystem::path& path);
void disassemble_legacy_lbc(const std::filesystem::path& path, std::ostream& output);
