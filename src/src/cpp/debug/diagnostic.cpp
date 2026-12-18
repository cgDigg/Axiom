/*
 * Module: Renders source diagnostics and highlights the relevant range while
 * retaining source and call information.
 */

#include "../language/language_internal.hpp"

namespace axiom {
using namespace language_detail;

std::string format_source_warning(std::string_view source, const SourceWarning &warning,
                                  std::string_view path) {
    SourceError error(warning.message, warning.line, warning.column);
    auto text = format_source_diagnostic(source, error, path);
    if (const auto at = text.find(": error:"); at != std::string::npos)
        text.replace(at, 8, ": warning:");
    const auto marker = text.rfind('\n');
    if (marker != std::string::npos)
        for (auto at = marker + 1; at < text.size(); ++at)
            if (text[at] == '~')
                text[at] = '^';
    return text;
}

/*
 * Render a location-aware error and preserve diagnostic context from nested
 * calls or instantiations.
 */
std::string format_source_diagnostic(std::string_view source, const SourceError &error,
                                     std::string_view path) {
    std::ostringstream out;
    if (!path.empty())
        out << path << ':';
    if (error.has_location())
        out << error.line() << ':' << error.column() << ": ";
    out << "error: " << error.message();
    if (!error.has_location())
        return out.str();
    std::size_t begin{}, line_number = 1;
    while (line_number < error.line() && begin < source.size()) {
        auto next = source.find('\n', begin);
        if (next == std::string_view::npos)
            return out.str();
        begin = next + 1;
        ++line_number;
    }
    auto end = source.find('\n', begin);
    if (end == std::string_view::npos)
        end = source.size();
    if (end > begin && source[end - 1] == '\r')
        --end;
    const auto line = source.substr(begin, end - begin);
    const auto column = std::min<std::size_t>(error.column() ? error.column() - 1 : 0, line.size());
    const auto diagnostic_part = [](char value) {
        return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') ||
               (value >= '0' && value <= '9') || value == '_' || value == ':' || value == '$';
    };
    std::size_t length = 1;
    if (column + 1 < line.size() &&
        (line.substr(column, 2) == "<<" || line.substr(column, 2) == ">>"))
        length = 2;
    else if (column < line.size() && diagnostic_part(line[column]))
        while (column + length < line.size() && diagnostic_part(line[column + length]))
            ++length;
    const auto width = std::to_string(error.line()).size();
    out << '\n'
        << std::string(width, ' ') << " |\n"
        << error.line() << " | " << line << '\n'
        << std::string(width, ' ') << " | " << std::string(column, '-') << std::string(length, '~');
    return out.str();
}

} // namespace axiom
