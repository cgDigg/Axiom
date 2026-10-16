#include "legacy_lbc.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cctype>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace {
struct Json;
using Object = std::map<std::string, Json>;
using Array = std::vector<Json>;

struct Json : std::variant<std::nullptr_t, bool, double, std::string, Array, Object> {
    using variant::variant;
};

std::vector<std::uint8_t> read_bytes(const std::filesystem::path &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw std::runtime_error("cannot open bytecode file");
    return {std::istreambuf_iterator<char>(in), {}};
}

std::uint32_t be32(const std::uint8_t *p) {
    return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) | (std::uint32_t(p[2]) << 8) |
           p[3];
}

std::uint32_t crc32(const std::uint8_t *data, std::size_t size) {
    std::uint32_t crc = 0xffffffffu;
    for (std::size_t n = 0; n < size; ++n) {
        crc ^= data[n];
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320u & std::uint32_t(-int(crc & 1)));
    }
    return ~crc;
}

std::string inflate(const std::uint8_t *data, std::size_t size) {
    HMODULE module = LoadLibraryW(L"zlib1.dll");
    if (!module)
        throw std::runtime_error("legacy LANGLBC1 requires zlib1.dll");
    using Uncompress =
        int(__cdecl *)(unsigned char *, unsigned long *, const unsigned char *, unsigned long);
    auto uncompress = reinterpret_cast<Uncompress>(GetProcAddress(module, "uncompress"));
    if (!uncompress) {
        FreeLibrary(module);
        throw std::runtime_error("zlib1.dll does not export uncompress");
    }
    std::vector<unsigned char> out(std::max<std::size_t>(4096, size * 4));
    int result = -5;
    while (result == -5 && out.size() <= 64u * 1024u * 1024u) {
        unsigned long length = static_cast<unsigned long>(out.size());
        result = uncompress(out.data(), &length, data, static_cast<unsigned long>(size));
        if (result == 0) {
            FreeLibrary(module);
            return {reinterpret_cast<char *>(out.data()), length};
        }
        out.resize(out.size() * 2);
    }
    FreeLibrary(module);
    throw std::runtime_error("cannot decompress legacy LANGLBC1 payload (zlib error " +
                             std::to_string(result) + ")");
}

class Parser {
    std::string_view text;
    std::size_t pos{};

    void ws() {
        while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos])))
            ++pos;
    }

    char take() {
        if (pos >= text.size())
            throw std::runtime_error("truncated legacy JSON");
        return text[pos++];
    }

    void word(std::string_view value) {
        if (text.substr(pos, value.size()) != value)
            throw std::runtime_error("invalid legacy JSON");
        pos += value.size();
    }

    static void utf8(std::string &out, unsigned value) {
        if (value < 0x80)
            out += char(value);
        else if (value < 0x800) {
            out += char(0xc0 | (value >> 6));
            out += char(0x80 | (value & 63));
        } else {
            out += char(0xe0 | (value >> 12));
            out += char(0x80 | ((value >> 6) & 63));
            out += char(0x80 | (value & 63));
        }
    }

    std::string string() {
        if (take() != '"')
            throw std::runtime_error("invalid legacy JSON string");
        std::string out;
        while (true) {
            char c = take();
            if (c == '"')
                return out;
            if (c != '\\') {
                out += c;
                continue;
            }
            c = take();
            if (c == '"' || c == '\\' || c == '/')
                out += c;
            else if (c == 'b')
                out += '\b';
            else if (c == 'f')
                out += '\f';
            else if (c == 'n')
                out += '\n';
            else if (c == 'r')
                out += '\r';
            else if (c == 't')
                out += '\t';
            else if (c == 'u') {
                unsigned value{};
                for (int n = 0; n < 4; ++n) {
                    char h = take();
                    value = (value << 4) | (h >= '0' && h <= '9'   ? h - '0'
                                            : h >= 'a' && h <= 'f' ? h - 'a' + 10
                                                                   : h - 'A' + 10);
                }
                utf8(out, value);
            } else
                throw std::runtime_error("invalid legacy JSON escape");
        }
    }

    Json value() {
        ws();
        char c = pos < text.size() ? text[pos] : '\0';
        if (c == '"')
            return string();
        if (c == '{') {
            ++pos;
            Object out;
            ws();
            if (pos < text.size() && text[pos] == '}') {
                ++pos;
                return out;
            }
            while (true) {
                ws();
                auto key = string();
                ws();
                if (take() != ':')
                    throw std::runtime_error("invalid legacy JSON object");
                out.emplace(std::move(key), value());
                ws();
                char end = take();
                if (end == '}')
                    return out;
                if (end != ',')
                    throw std::runtime_error("invalid legacy JSON object");
            }
        }
        if (c == '[') {
            ++pos;
            Array out;
            ws();
            if (pos < text.size() && text[pos] == ']') {
                ++pos;
                return out;
            }
            while (true) {
                out.push_back(value());
                ws();
                char end = take();
                if (end == ']')
                    return out;
                if (end != ',')
                    throw std::runtime_error("invalid legacy JSON array");
            }
        }
        if (c == 't') {
            word("true");
            return true;
        }
        if (c == 'f') {
            word("false");
            return false;
        }
        if (c == 'n') {
            word("null");
            return nullptr;
        }
        std::size_t begin = pos;
        if (c == '-')
            ++pos;
        while (pos < text.size() && std::isdigit(static_cast<unsigned char>(text[pos])))
            ++pos;
        if (pos < text.size() && text[pos] == '.') {
            ++pos;
            while (pos < text.size() && std::isdigit(static_cast<unsigned char>(text[pos])))
                ++pos;
        }
        if (pos < text.size() && (text[pos] == 'e' || text[pos] == 'E')) {
            ++pos;
            if (pos < text.size() && (text[pos] == '+' || text[pos] == '-'))
                ++pos;
            while (pos < text.size() && std::isdigit(static_cast<unsigned char>(text[pos])))
                ++pos;
        }
        if (begin == pos)
            throw std::runtime_error("invalid legacy JSON value");
        return std::stod(std::string(text.substr(begin, pos - begin)));
    }

  public:
    explicit Parser(std::string_view input) : text(input) {
    }

    Json parse() {
        auto out = value();
        ws();
        if (pos != text.size())
            throw std::runtime_error("trailing legacy JSON data");
        return out;
    }
};

const Object &object(const Json &v) {
    auto *p = std::get_if<Object>(&v);
    if (!p)
        throw std::runtime_error("invalid legacy object");
    return *p;
}

const Array &array(const Json &v) {
    auto *p = std::get_if<Array>(&v);
    if (!p)
        throw std::runtime_error("invalid legacy array");
    return *p;
}

const Json &field(const Object &o, const char *name) {
    auto i = o.find(name);
    if (i == o.end())
        throw std::runtime_error(std::string("legacy field is missing: ") + name);
    return i->second;
}

std::string text(const Json &v) {
    if (auto *p = std::get_if<std::string>(&v))
        return *p;
    if (std::holds_alternative<std::nullptr_t>(v))
        return "null";
    throw std::runtime_error("invalid legacy string field");
}

std::size_t integer(const Json &v) {
    auto *p = std::get_if<double>(&v);
    if (!p || *p < 0)
        return 0;
    return static_cast<std::size_t>(*p);
}

std::string quote(const std::string &v) {
    std::ostringstream out;
    out << '"';
    for (unsigned char c : v) {
        if (c == '"' || c == '\\')
            out << '\\' << char(c);
        else if (c == '\n')
            out << "\\n";
        else if (c == '\r')
            out << "\\r";
        else if (c == '\t')
            out << "\\t";
        else if (c < 32)
            out << "\\x" << std::hex << std::setw(2) << std::setfill('0') << unsigned(c)
                << std::dec;
        else
            out << char(c);
    }
    return out.str() + '"';
}

void print_json(std::ostream &out, const Json &v) {
    if (std::holds_alternative<std::nullptr_t>(v))
        out << "null";
    else if (auto *boolean = std::get_if<bool>(&v))
        out << (*boolean ? "true" : "false");
    else if (auto *number = std::get_if<double>(&v)) {
        if (*number == static_cast<std::int64_t>(*number))
            out << static_cast<std::int64_t>(*number);
        else
            out << std::setprecision(17) << *number;
    } else if (auto *text = std::get_if<std::string>(&v))
        out << quote(*text);
    else if (auto *array = std::get_if<Array>(&v)) {
        out << '[';
        for (std::size_t n = 0; n < array->size(); ++n) {
            if (n)
                out << ',';
            print_json(out, (*array)[n]);
        }
        out << ']';
    } else
        out << "{...}";
}
} // namespace

bool is_legacy_lbc(const std::filesystem::path &path) {
    auto data = read_bytes(path);
    return data.size() >= 8 && std::memcmp(data.data(), "LANGLBC1", 8) == 0;
}

void disassemble_legacy_lbc(const std::filesystem::path &path, std::ostream &out) {
    auto data = read_bytes(path);
    if (data.size() < 17 || std::memcmp(data.data(), "LANGLBC1", 8) != 0)
        throw std::runtime_error("invalid LANGLBC1 magic");
    const auto version = data[8];
    const auto size = be32(data.data() + 9);
    const auto checksum = be32(data.data() + 13);
    if (size != data.size() - 17)
        throw std::runtime_error("legacy payload length mismatch");
    if (crc32(data.data() + 17, size) != checksum)
        throw std::runtime_error("legacy payload CRC32 mismatch");
    auto root = object(Parser(inflate(data.data() + 17, size)).parse());
    out << "langlbc version=" << unsigned(version) << " format=" << integer(field(root, "format"))
        << " exported=" << (std::get<bool>(field(root, "exported")) ? "true" : "false") << "\n\n";
    auto &imports = array(field(root, "imports"));
    out << "[imports] count=" << imports.size() << '\n';
    for (std::size_t n = 0; n < imports.size(); ++n)
        out << n << " = " << quote(text(imports[n])) << '\n';
    auto &classes = object(field(root, "classes"));
    out << "\n[classes] count=" << classes.size() << '\n';
    for (auto &[name, members] : classes) {
        out << name << " members=";
        print_json(out, members);
        out << '\n';
    }
    auto &overloads = object(field(root, "overloads"));
    out << "\n[overloads] count=" << overloads.size() << '\n';
    for (auto &[name, entries] : overloads)
        for (auto &[signature, symbol] : object(entries))
            out << name << '(' << signature << ") symbol=" << text(symbol) << '\n';
    auto &functions = object(field(root, "functions"));
    out << "\n[functions] count=" << functions.size() << '\n';
    for (auto &[symbol, value] : functions) {
        auto &fn = object(value);
        auto &params = array(field(fn, "params"));
        auto &code = array(field(fn, "code"));
        out << "function name=" << quote(text(field(fn, "name"))) << " symbol=" << symbol
            << " owner=" << text(field(fn, "owner")) << " return=" << text(field(fn, "return"))
            << " parameters=(";
        for (std::size_t n = 0; n < params.size(); ++n) {
            if (n)
                out << ',';
            out << text(params[n]);
        }
        out << ") variables=" << integer(field(fn, "locals")) << " instructions=" << code.size()
            << " native=" << text(field(fn, "native")) << '\n';
        for (std::size_t pc = 0; pc < code.size(); ++pc) {
            auto &ins = array(code[pc]);
            out << "  " << std::setw(8) << std::setfill('0') << pc << std::setfill(' ') << "  ";
            if (ins.empty()) {
                out << "<empty>\n";
                continue;
            }
            out << std::left << std::setw(18) << text(ins[0]) << std::right;
            for (std::size_t n = 1; n < ins.size(); ++n) {
                if (n > 1)
                    out << ',';
                print_json(out, ins[n]);
            }
            out << '\n';
        }
        out << '\n';
    }
}
