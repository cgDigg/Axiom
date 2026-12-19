/*
 * Module: Converts source bytes into tokens while maintaining offsets and
 * handling literals, comments and operators.
 */

#include "language_internal.hpp"

namespace axiom {
using namespace language_detail;

Lexer::Lexer(std::string_view source) : source_(source) {
}

/*
 * Keep the original source positions even when literal contents require
 * decoding.
 */
std::vector<Token> Lexer::scan() {
    std::vector<Token> out;
    auto add = [&](TokenKind k, std::string s, std::uint32_t l, std::uint32_t c) {
        out.push_back({k, std::move(s), l, c});
    };
    const auto ascii_letter = [](char value) {
        return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z');
    };
    const auto ascii_digit = [](char value) {
        return value >= '0' && value <= '9';
    };
    const auto identifier_part = [&](char value) {
        return ascii_letter(value) || ascii_digit(value) || value == '_';
    };
    auto advance = [&]() {
        char c = source_[position_++];
        if (c == '\n') {
            ++line_;
            column_ = 1;
        } else
            ++column_;
        return c;
    };
    // Find hole boundaries without treating braces in strings or comments as syntax.
    std::function<void(unsigned)> skip_hole, skip_interpolation;
    auto skip_quoted = [&]() {
        const auto line = line_, column = column_;
        const char quote = advance();
        while (position_ < source_.size()) {
            const auto character = advance();
            if (character == quote)
                return;
            if (character == '\\' && position_ < source_.size())
                advance();
        }
        throw SourceError("unterminated string in interpolation", line, column);
    };
    skip_interpolation = [&](unsigned depth) {
        if (depth > 64)
            throw SourceError("interpolation nesting exceeds 64", line_, column_);
        advance(); // $
        advance(); // "
        while (position_ < source_.size()) {
            const auto character = advance();
            if (character == '"')
                return;
            if (character == '\\' && position_ < source_.size()) {
                advance();
                continue;
            }
            if ((character == '{' || character == '}') && position_ < source_.size() &&
                source_[position_] == character) {
                advance();
                continue;
            }
            if (character == '{')
                skip_hole(depth + 1);
            else if (character == '}')
                throw SourceError("unescaped '}' in interpolation", line_, column_ - 1);
        }
        throw SourceError("unterminated interpolated string", line_, column_);
    };
    skip_hole = [&](unsigned depth) {
        if (depth > 64)
            throw SourceError("interpolation nesting exceeds 64", line_, column_);
        while (position_ < source_.size()) {
            const char character = source_[position_];
            if (character == '$' && source_.substr(position_, 2) == "$\"")
                skip_interpolation(depth + 1);
            else if (character == '"' || character == '\'')
                skip_quoted();
            else if (character == '#' || (source_.substr(position_, 2) == "//" &&
                                          source_.substr(position_, 3) != "//=")) {
                while (position_ < source_.size() && source_[position_] != '\n')
                    advance();
            } else {
                advance();
                if (character == '}')
                    return;
                if (character == '{')
                    skip_hole(depth + 1);
            }
        }
        throw SourceError("unterminated interpolation expression", line_, column_);
    };
    while (position_ < source_.size()) {
        char c = source_[position_];
        if (c == '/') {
            auto end = position_ + 1;
            while (end < source_.size() && (source_[end] == ' ' || source_[end] == '\t'))
                ++end;
            if (end < source_.size() && (source_[end] == '\n' || source_[end] == '\r')) {
                advance();
                while (position_ < end)
                    advance();
                if (source_[position_] == '\r')
                    advance();
                if (position_ < source_.size() && source_[position_] == '\n')
                    advance();
                continue;
            }
        }
        if (std::isspace(static_cast<unsigned char>(c))) {
            advance();
            continue;
        }
        auto line = line_, column = column_;
        if (source_.substr(position_, 2) == "$\"") {
            advance();
            advance();
            add(TokenKind::symbol, "(", line, column);
            std::string literal;
            auto flush = [&]() {
                if (literal.size() > axiom_str_max)
                    throw SourceError("interpolation text exceeds compiler size limit", line,
                                      column);
                add(TokenKind::string, std::move(literal), line, column);
                literal.clear();
            };
            bool closed{};
            while (position_ < source_.size()) {
                const char character = advance();
                if (character == '"') {
                    closed = true;
                    break;
                }
                if (character == '\\' && position_ < source_.size()) {
                    const char escaped = advance();
                    literal += escaped == 'n'   ? '\n'
                               : escaped == 'r' ? '\r'
                               : escaped == 't' ? '\t'
                               : escaped == '0' ? '\0'
                                                : escaped;
                    continue;
                }
                if ((character == '{' || character == '}') && position_ < source_.size() &&
                    source_[position_] == character) {
                    advance();
                    literal += character;
                    continue;
                }
                if (character == '}')
                    throw SourceError("unescaped '}' in interpolation", line_, column_ - 1);
                if (character != '{') {
                    literal += character;
                    continue;
                }
                flush();
                const auto hole = position_;
                const auto hole_line = line_, hole_column = column_;
                skip_hole(1);
                std::vector<Token> tokens;
                try {
                    tokens = Lexer(source_.substr(hole, position_ - hole - 1)).scan();
                } catch (const SourceError &error) {
                    if (!error.has_location())
                        throw;
                    throw SourceError(error.message(), hole_line + error.line() - 1,
                                      error.column() + (error.line() == 1 ? hole_column - 1 : 0));
                }
                if (tokens.size() == 1)
                    throw SourceError("interpolation expression cannot be empty", hole_line,
                                      hole_column);
                add(TokenKind::symbol, "+", hole_line, hole_column);
                add(TokenKind::identifier, "$interpolate", hole_line, hole_column);
                add(TokenKind::symbol, "(", hole_line, hole_column);
                for (auto &token : tokens) {
                    if (token.kind == TokenKind::end)
                        break;
                    if (token.line == 1)
                        token.column += hole_column - 1;
                    token.line += hole_line - 1;
                    out.push_back(std::move(token));
                }
                add(TokenKind::symbol, ")", line_, column_ - 1);
                add(TokenKind::symbol, "+", line_, column_);
            }
            if (!closed)
                throw SourceError("unterminated interpolated string", line, column);
            flush();
            add(TokenKind::symbol, ")", line_, column_);
            if (position_ < source_.size() &&
                (source_[position_] == 'S' || source_[position_] == 's') &&
                (position_ + 1 == source_.size() || !identifier_part(source_[position_ + 1]))) {
                advance();
            }
            continue;
        }
        if (c == '/' && source_.substr(position_, 3) == "//=") {
            advance();
            advance();
            advance();
            add(TokenKind::symbol, "//=", line, column);
            continue;
        }
        if (c == '#' ||
            (c == '/' && position_ + 1 < source_.size() && source_[position_ + 1] == '/')) {
            while (position_ < source_.size() && source_[position_] != '\n')
                advance();
            continue;
        }
        if (ascii_letter(c) || c == '_') {
            std::string s;
            while (position_ < source_.size() && identifier_part(source_[position_]))
                s += advance();
            add(TokenKind::identifier, std::move(s), line, column);
            continue;
        }
        if (ascii_digit(c) ||
            (c == '.' && position_ + 1 < source_.size() && ascii_digit(source_[position_ + 1]))) {
            std::string s;
            bool f = false;
            const bool hex = c == '0' && position_ + 1 < source_.size() &&
                             (source_[position_ + 1] == 'x' || source_[position_ + 1] == 'X');
            if (hex) {
                while (position_ < source_.size() && identifier_part(source_[position_]))
                    s += advance();
            } else if (c == '.') {
                f = true;
                s = "0";
                s += advance();
                while (position_ < source_.size() && ascii_digit(source_[position_]))
                    s += advance();
            } else {
                while (position_ < source_.size() && ascii_digit(source_[position_]))
                    s += advance();
                if (position_ < source_.size() && source_[position_] == '.') {
                    f = true;
                    s += advance();
                    while (position_ < source_.size() && ascii_digit(source_[position_]))
                        s += advance();
                    if (s.back() == '.')
                        s += '0';
                }
            }
            if (position_ < source_.size() &&
                (ascii_letter(source_[position_]) || source_[position_] == '_')) {
                while (position_ < source_.size() && identifier_part(source_[position_]))
                    s += advance();
                throw SourceError("identifier cannot start with a digit: " + s, line, column);
            }
            if (f) {
                add(TokenKind::floating, std::move(s), line, column);
                continue;
            }
            const bool octal = !hex && s.size() > 1 && s.front() == '0';
            const int base = hex ? 16 : octal ? 8 : 10;
            const auto end = s.data() + s.size();
            std::int64_t value{};
            const auto result = std::from_chars(s.data() + (hex ? 2 : 0), end, value, base);
            if (result.ptr != end || result.ec == std::errc::invalid_argument) {
                if (hex)
                    throw SourceError("invalid hexadecimal integer literal: " + s, line, column);
                throw SourceError("invalid octal integer literal: " + s, line, column);
            }
            if (result.ec == std::errc::result_out_of_range ||
                value > bytecode::unsigned_integer_max)
                throw SourceError("int literal out of range: " + s, line, column);
            out.push_back({TokenKind::integer, std::move(s), line, column, value});
            continue;
        }
        if (c == '"' || c == '\'') {
            const char quote = advance();
            std::string value;
            while (position_ < source_.size() && source_[position_] != quote) {
                const char character = advance();
                if (character == '\\' && position_ < source_.size()) {
                    switch (const char escaped = advance()) {
                    case 'n':
                        value += '\n';
                        break;
                    case 't':
                        value += '\t';
                        break;
                    case 'r':
                        value += '\r';
                        break;
                    case '0':
                        value += '\0';
                        break;
                    default:
                        value += escaped;
                        break;
                    }
                } else {
                    value += character;
                }
            }
            if (position_ >= source_.size()) {
                throw SourceError("unterminated string", line, column);
            }
            advance();
            if (value.size() > axiom_str_max) {
                throw SourceError("string literal exceeds compiler size limit", line, column);
            }
            auto kind = TokenKind::string;
            if (position_ < source_.size() &&
                (source_[position_] == 's' || source_[position_] == 'S') &&
                (position_ + 1 == source_.size() || !identifier_part(source_[position_ + 1]))) {
                if (source_[position_] == 'S') {
                    kind = TokenKind::string_object;
                }
                advance();
            }
            add(kind, std::move(value), line, column);
            continue;
        }
        if (static_cast<unsigned char>(c) >= 0x80)
            throw SourceError("identifier names must use ASCII letters, digits, or '_'", line,
                              column);
        std::string s(1, advance());
        if (position_ < source_.size()) {
            std::string two = s + source_[position_];
            if (two == "<<" || two == ">>" || two == "==" || two == "!=" || two == "<=" ||
                two == ">=" || two == "=<" || two == "=>" || two == "->" || two == "::" || two == "++" ||
                two == "--" || two == "+=" || two == "-=" || two == "*=" || two == "/=") {
                s += advance();
            }
        }
        add(TokenKind::symbol, std::move(s), line, column);
    }
    out.push_back({TokenKind::end, "", line_, column_});
    return out;
}

} // namespace axiom
