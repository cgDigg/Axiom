/*
 * Module: Serializes debug metadata and associates source locations with the
 * exact bytecode program using fingerprints.
 */

#include "axiom/debug.hpp"
#include <fstream>
#include <iomanip>
#include <stdexcept>
#include <unordered_map>

namespace axiom {
namespace {
/*
 * Compute a program identity so debug metadata cannot silently attach to a
 * different instruction stream.
 */
std::uint64_t fingerprint(const bytecode::Program &p) {
    std::uint64_t hash = 14695981039346656037ull;
    for (auto byte : bytecode::encode(p)) {
        hash ^= byte;
        hash *= 1099511628211ull;
    }
    return hash;
}
} // namespace

std::uint64_t source_fingerprint(const std::filesystem::path &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw std::runtime_error("cannot read debug source: " + path.string());
    std::uint64_t hash = 14695981039346656037ull;
    char byte{};
    while (in.get(byte)) {
        hash ^= static_cast<unsigned char>(byte);
        hash *= 1099511628211ull;
    }
    return hash;
}

void write_debug_file(const bytecode::Program &p, const std::filesystem::path &binary,
                      const std::vector<bytecode::Program::DebugRecord> *records) {
    const auto &entries = records ? *records : p.debug_records;
    if (entries.empty())
        return;
    auto path = binary;
    path.replace_extension(".axdb");
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
        throw std::runtime_error("cannot write debug file: " + path.string());
    out << "AXDB 1 " << fingerprint(p) << '\n';
    std::unordered_map<std::string, std::uint64_t> source_hashes;
    for (const auto &r : entries) {
        auto hash = r.source_hash;
        if (!hash && !r.path.empty()) {
            const auto [entry, inserted] = source_hashes.try_emplace(r.path);
            if (inserted)
                entry->second = source_fingerprint(r.path);
            hash = entry->second;
        }
        out << std::quoted(r.path) << ' ' << std::quoted(r.symbol) << ' ' << r.line << ' '
            << r.column << ' ' << r.begin << ' ' << r.end << ' ' << std::quoted(r.annotations)
            << ' ' << hash << '\n';
    }
    if (!out)
        throw std::runtime_error("cannot finish debug file");
}

std::vector<bytecode::Program::DebugRecord> read_debug_file(const bytecode::Program &p,
                                                            const std::filesystem::path &binary) {
    auto path = binary;
    path.replace_extension(".axdb");
    std::ifstream in(path, std::ios::binary);
    std::string magic;
    unsigned version{};
    std::uint64_t hash{};
    if (!(in >> magic >> version >> hash) || magic != "AXDB" || version != 1 ||
        hash != fingerprint(p))
        throw std::runtime_error("missing, invalid or stale .axdb file");
    std::vector<bytecode::Program::DebugRecord> result;
    for (;;) {
        in >> std::ws;
        if (in.eof())
            break;
        bytecode::Program::DebugRecord r;
        if (!(in >> std::quoted(r.path) >> std::quoted(r.symbol) >> r.line >> r.column >> r.begin >>
              r.end >> std::quoted(r.annotations) >> r.source_hash) ||
            r.begin > r.end || r.end > p.code.size())
            throw std::runtime_error("invalid debug record");
        result.push_back(std::move(r));
    }
    return result;
}
} // namespace axiom
