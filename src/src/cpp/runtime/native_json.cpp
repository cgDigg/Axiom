/*
 * Module: JSON parser for the Axiom C ABI. Parsed spans retain number spelling and
 * source representation while string escapes are decoded independently.
 */
#include "AxiomStd.hpp"
#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
struct JsonNode {
    char kind{};
    std::size_t begin{}, end{};
    std::string string;
    std::vector<std::string> keys;
    std::vector<JsonNode> values;
};

class JsonParser {
    std::string_view input;
    std::size_t cursor{};

    [[noreturn]] static void invalid() {
        throw std::runtime_error("invalid JSON");
    }

    void whitespace() {
        while (cursor < input.size() &&
               (input[cursor] == ' ' || input[cursor] == '\r' ||
                input[cursor] == '\n' || input[cursor] == '\t'))
            ++cursor;
    }

    bool accept(char expected) {
        if (cursor >= input.size() || input[cursor] != expected)
            return false;
        ++cursor;
        return true;
    }

    void require(char expected) {
        if (!accept(expected))
            invalid();
    }

    static bool digit(char ch) {
        return ch >= '0' && ch <= '9';
    }

    std::uint32_t hex4() {
        std::uint32_t value{};
        for (int i = 0; i < 4; ++i) {
            if (cursor >= input.size())
                invalid();
            const char ch = input[cursor++];
            value <<= 4;
            if (digit(ch))
                value |= static_cast<unsigned>(ch - '0');
            else if (ch >= 'a' && ch <= 'f')
                value |= static_cast<unsigned>(ch - 'a' + 10);
            else if (ch >= 'A' && ch <= 'F')
                value |= static_cast<unsigned>(ch - 'A' + 10);
            else
                invalid();
        }
        return value;
    }

    static void utf8(std::string &result, std::uint32_t cp) {
        if (cp <= 0x7f)
            result += static_cast<char>(cp);
        else if (cp <= 0x7ff) {
            result += static_cast<char>(0xc0 | (cp >> 6));
            result += static_cast<char>(0x80 | (cp & 63));
        } else if (cp <= 0xffff) {
            result += static_cast<char>(0xe0 | (cp >> 12));
            result += static_cast<char>(0x80 | ((cp >> 6) & 63));
            result += static_cast<char>(0x80 | (cp & 63));
        } else {
            result += static_cast<char>(0xf0 | (cp >> 18));
            result += static_cast<char>(0x80 | ((cp >> 12) & 63));
            result += static_cast<char>(0x80 | ((cp >> 6) & 63));
            result += static_cast<char>(0x80 | (cp & 63));
        }
    }

    std::string string() {
        require('"');
        std::string result;
        while (cursor < input.size()) {
            const auto ch = static_cast<unsigned char>(input[cursor++]);
            if (ch == '"')
                return result;
            if (ch < 32)
                invalid();
            if (ch != '\\') {
                result += static_cast<char>(ch);
                if (ch < 128)
                    continue;
                unsigned extra{};
                std::uint32_t cp{};
                std::uint32_t minimum{};
                if (ch >= 0xc2 && ch <= 0xdf) {
                    extra = 1;
                    cp = ch & 31u;
                    minimum = 0x80;
                } else if (ch >= 0xe0 && ch <= 0xef) {
                    extra = 2;
                    cp = ch & 15u;
                    minimum = 0x800;
                } else if (ch >= 0xf0 && ch <= 0xf4) {
                    extra = 3;
                    cp = ch & 7u;
                    minimum = 0x10000;
                } else
                    invalid();
                for (unsigned i = 0; i < extra; ++i) {
                    if (cursor >= input.size())
                        invalid();
                    const auto byte = static_cast<unsigned char>(input[cursor++]);
                    if ((byte & 0xc0) != 0x80)
                        invalid();
                    cp = (cp << 6) | (byte & 63u);
                    result += static_cast<char>(byte);
                }
                if (cp < minimum || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff))
                    invalid();
                continue;
            }
            if (cursor >= input.size())
                invalid();
            switch (input[cursor++]) {
            case '"':
                result += '"';
                break;
            case '\\':
                result += '\\';
                break;
            case '/':
                result += '/';
                break;
            case 'b':
                result += '\b';
                break;
            case 'f':
                result += '\f';
                break;
            case 'n':
                result += '\n';
                break;
            case 'r':
                result += '\r';
                break;
            case 't':
                result += '\t';
                break;
            case 'u': {
                auto cp = hex4();
                if (cp >= 0xd800 && cp <= 0xdbff) {
                    require('\\');
                    require('u');
                    const auto low = hex4();
                    if (low < 0xdc00 || low > 0xdfff)
                        invalid();
                    cp = 0x10000 + ((cp - 0xd800) << 10) + low - 0xdc00;
                } else if (cp >= 0xdc00 && cp <= 0xdfff)
                    invalid();
                utf8(result, cp);
                break;
            }
            default: invalid();
            }
        }
        invalid();
    }

    void digits() {
        const auto start = cursor;
        while (cursor < input.size() && digit(input[cursor]))
            ++cursor;
        if (start == cursor)
            invalid();
    }

    void number() {
        accept('-');
        if (!accept('0'))
            digits();
        if (accept('.'))
            digits();
        if (accept('e') || accept('E')) {
            if (!accept('+'))
                accept('-');
            digits();
        }
    }

    void literal(std::string_view word) {
        if (input.substr(cursor, word.size()) != word)
            invalid();
        cursor += word.size();
    }

    JsonNode value(unsigned depth) {
        if (depth > 128)
            invalid();
        whitespace();
        if (cursor >= input.size())
            invalid();
        JsonNode node;
        node.begin = cursor;
        const auto ch = input[cursor];
        if (ch == '"') {
            node.kind = 's';
            node.string = string();
        } else if (ch == '{' || ch == '[') {
            node.kind = ch;
            ++cursor;
            const char close = ch == '{' ? '}' : ']';
            whitespace();
            if (!accept(close)) {
                do {
                    whitespace();
                    if (ch == '{') {
                        node.keys.push_back(string());
                        whitespace();
                        require(':');
                    }
                    node.values.push_back(value(depth + 1));
                    whitespace();
                } while (accept(','));
                require(close);
            }
        } else if (ch == 't') {
            node.kind = 'b';
            literal("true");
        } else if (ch == 'f') {
            node.kind = 'b';
            literal("false");
        } else if (ch == 'n') {
            node.kind = '0';
            literal("null");
        } else {
            node.kind = 'n';
            number();
        }
        node.end = cursor;
        return node;
    }

  public:
    explicit JsonParser(std::string_view text) : input(text) {}

    JsonNode parse() {
        auto node = value(0);
        whitespace();
        if (cursor != input.size())
            invalid();
        return node;
    }
};

thread_local std::string result;
const char *save(std::string value) {
    if (value.find('\0') != std::string::npos)
        return nullptr;
    result = std::move(value);
    return result.c_str();
}
const char *span(std::string_view text, const JsonNode &node) {
    return save(std::string(text.substr(node.begin, node.end - node.begin)));
}
} // namespace

AXIOM_C_EXPORT Axiom::Bool axjson_valid(Axiom::Str text) {
    try {
        (void)JsonParser(text).parse();
        return true;
    } catch (...) {
        return false;
    }
}

AXIOM_C_EXPORT Axiom::Str axjson_root(Axiom::Str text) {
    try {
        return span(text, JsonParser(text).parse());
    } catch (...) {
        return nullptr;
    }
}

AXIOM_C_EXPORT Axiom::Int axjson_length(Axiom::Str text) {
    return static_cast<Axiom::Int>(std::string_view(text).size());
}

AXIOM_C_EXPORT Axiom::Int axjson_kind(Axiom::Str text) {
    try {
        return JsonParser(text).parse().kind;
    } catch (...) {
        return -1;
    }
}

AXIOM_C_EXPORT Axiom::Int axjson_size(Axiom::Str text) {
    try {
        const auto node = JsonParser(text).parse();
        if (node.kind != '[' && node.kind != '{')
            return -1;
        return static_cast<Axiom::Int>(node.values.size());
    } catch (...) {
        return -1;
    }
}

AXIOM_C_EXPORT Axiom::Str axjson_get(Axiom::Str text, Axiom::Str key) {
    try {
        const auto node = JsonParser(text).parse();
        for (auto i = node.keys.size(); i > 0; --i)
            if (node.keys[i - 1] == key)
                return span(text, node.values[i - 1]);
    } catch (...) {
    }
    return nullptr;
}

AXIOM_C_EXPORT Axiom::Str axjson_at(Axiom::Str text, Axiom::Int index) {
    try {
        const auto node = JsonParser(text).parse();
        if (node.kind == '[' && index >= 0 && static_cast<std::uint64_t>(index) < node.values.size())
            return span(text, node.values[static_cast<std::size_t>(index)]);
    } catch (...) {
    }
    return nullptr;
}

AXIOM_C_EXPORT Axiom::Str axjson_decode(Axiom::Str text) {
    try {
        auto node = JsonParser(text).parse();
        if (node.kind == 's')
            return save(std::move(node.string));
    } catch (...) {
    }
    return nullptr;
}

AXIOM_C_EXPORT Axiom::Str axjson_quote(Axiom::Str text) {
    try {
        std::string output = "\"";
        constexpr char hex[] = "0123456789abcdef";
        for (const auto ch : std::string_view(text)) {
            const auto byte = static_cast<unsigned char>(ch);
            if (ch == '"' || ch == '\\') {
                output += '\\';
                output += ch;
            } else if (byte < 32) {
                output += "\\u00";
                output += hex[byte >> 4];
                output += hex[byte & 15];
            } else
                output += ch;
        }
        output += '"';
        (void)JsonParser(output).parse();
        return save(std::move(output));
    } catch (...) {
        return nullptr;
    }
}

AXIOM_C_EXPORT Axiom::Str _Faxjson_rootss(Axiom::Str text) { return axjson_root(text); }
AXIOM_C_EXPORT Axiom::Int _Faxjson_lengthsi(Axiom::Str text) { return axjson_length(text); }
AXIOM_C_EXPORT Axiom::Bool _Faxjson_validsb(Axiom::Str text) { return axjson_valid(text); }
AXIOM_C_EXPORT Axiom::Int _Faxjson_kindsi(Axiom::Str text) { return axjson_kind(text); }
AXIOM_C_EXPORT Axiom::Int _Faxjson_sizesi(Axiom::Str text) { return axjson_size(text); }
AXIOM_C_EXPORT Axiom::Str _Faxjson_getsss(Axiom::Str text, Axiom::Str key) { return axjson_get(text, key); }
AXIOM_C_EXPORT Axiom::Str _Faxjson_atsis(Axiom::Str text, Axiom::Int index) { return axjson_at(text, index); }
AXIOM_C_EXPORT Axiom::Str _Faxjson_decodess(Axiom::Str text) { return axjson_decode(text); }
AXIOM_C_EXPORT Axiom::Str _Faxjson_quotess(Axiom::Str text) { return axjson_quote(text); }
