/*
 * Module: Loads source and interface dependencies, reconstructs imported
 * declarations and emits library symbol tables.
 */

#include "language_internal.hpp"
#include "compile_time.hpp"
#include "using_namespaces.hpp"

namespace axiom {
using namespace language_detail;

namespace {
/*
 * Serialize visible declarations using canonical names and complete type
 * signatures.
 */
std::string symbol_text(ModuleAst &module, std::string_view origin = {});

struct LoadedModule {
    ModuleAst module;
    bool root_exported{};
    std::string root_symbols;
};

std::vector<std::string> split_type_list(const std::string &text) {
    std::vector<std::string> result;
    std::size_t begin{};
    int angle{}, square{};
    for (std::size_t i = 0; i <= text.size(); ++i) {
        const char value = i < text.size() ? text[i] : ',';
        if (value == '<')
            ++angle;
        else if (value == '>')
            --angle;
        else if (value == '[')
            ++square;
        else if (value == ']')
            --square;
        else if (value == ',' && angle == 0 && square == 0) {
            result.push_back(text.substr(begin, i - begin));
            begin = i + 1;
        }
    }
    return result;
}

} // namespace

namespace language_detail {
Type symbol_type(std::string text) {
    if (text == "unsigned int")
        return Type::unsigned_integer;
    if (text == "unsigned float")
        return Type::unsigned_floating;
    if (text.ends_with("?"))
        return Type::nullable(symbol_type(text.substr(0, text.size() - 1)));
    if (text.starts_with("fhandle<") && text.ends_with(">")) {
        std::vector<Type> signature;
        for (auto &item : split_type_list(text.substr(8, text.size() - 9)))
            signature.push_back(symbol_type(item));
        return Type::function_handle(std::move(signature));
    }
    if (text == "container")
        return Type::container();
    if (text.starts_with("container<") && text.ends_with(">")) {
        std::vector<std::string> allowed;
        for (auto &item : split_type_list(text.substr(10, text.size() - 11)))
            allowed.push_back(symbol_type(item).display());
        return Type::container(std::move(allowed));
    }
    if (text.starts_with("List<") && text.ends_with(">"))
        return Type::list(symbol_type(text.substr(5, text.size() - 6)));
    if (text.starts_with("handle<") && text.ends_with(">"))
        return Type::handle(symbol_type(text.substr(7, text.size() - 8)));
    if (text.ends_with("]")) {
        auto open = text.rfind('[');
        if (open == std::string::npos)
            throw SourceError("invalid symbol array type: " + text);
        auto element = symbol_type(text.substr(0, open));
        auto length = text.substr(open + 1, text.size() - open - 2);
        return Type::array(std::move(element),
                           length.empty() ? std::nullopt
                                          : std::optional<std::uint32_t>{
                                                static_cast<std::uint32_t>(std::stoul(length))});
    }
    if (text == "int")
        return Type::integer;
    if (text == "float")
        return Type::floating;
    if (text == "bool")
        return Type::boolean;
    if (text == "str")
        return Type::string;
    if (text == "byte")
        return Type::byte;
    if (text == "void")
        return Type::void_type;
    const auto opening = text.find('<');
    if (opening != std::string::npos && text.ends_with(">"))
        return Type::model(text.substr(0, opening),
                           symbol_type(text.substr(opening + 1, text.size() - opening - 2)));
    return Type::custom(std::move(text));
}

} // namespace language_detail

namespace {
std::vector<std::string> split_fields(const std::string &line, char delimiter) {
    std::vector<std::string> result;
    std::size_t begin{};
    while (true) {
        auto end = line.find(delimiter, begin);
        result.push_back(line.substr(begin, end == std::string::npos ? end : end - begin));
        if (end == std::string::npos)
            return result;
        begin = end + 1;
    }
}

std::string hex_text(std::string_view value) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(value.size() * 2);
    for (unsigned char byte : value) {
        result.push_back(digits[byte >> 4]);
        result.push_back(digits[byte & 15]);
    }
    return result;
}

std::string unhex_text(std::string_view value) {
    if (value.size() % 2)
        throw SourceError("invalid hex text in symbol file");
    auto digit = [](char c) -> unsigned {
        if (c >= '0' && c <= '9')
            return static_cast<unsigned>(c - '0');
        if (c >= 'a' && c <= 'f')
            return static_cast<unsigned>(c - 'a' + 10);
        if (c >= 'A' && c <= 'F')
            return static_cast<unsigned>(c - 'A' + 10);
        throw SourceError("invalid hex text in symbol file");
    };
    std::string result;
    result.reserve(value.size() / 2);
    for (std::size_t i = 0; i < value.size(); i += 2)
        result.push_back(static_cast<char>((digit(value[i]) << 4) | digit(value[i + 1])));
    return result;
}

std::string global_literal(const GlobalAst &global) {
    if (dynamic_cast<NoneExpr *>(global.initializer.get()))
        return "n:";
    auto *literal = dynamic_cast<LiteralExpr *>(global.initializer.get());
    if (!literal)
        throw SourceError("exported global const initializer must be a literal: " + global.name,
                          global.line, global.column);
    if (auto *value = std::get_if<std::int64_t>(&literal->value))
        return "i:" + std::to_string(*value);
    if (auto *value = std::get_if<std::uint64_t>(&literal->value))
        return "u:" + std::to_string(*value);
    if (auto *value = std::get_if<double>(&literal->value)) {
        std::ostringstream text;
        text << std::setprecision(17) << *value;
        return "f:" + text.str();
    }
    if (auto *value = std::get_if<bool>(&literal->value))
        return std::string("b:") + (*value ? '1' : '0');
    return std::string(literal->object_string ? "S:" : "s:") +
           hex_text(std::get<std::string>(literal->value));
}

std::string_view canonical_symbol_kind(std::string_view kind) {
    // Legacy symbol files remain readable, but newly emitted tags are ASCII.
    if (kind == "空间") {
        return "class";
    }
    if (kind == "枚举") {
        return "enum";
    }
    if (kind == "成员") {
        return "member";
    }
    if (kind == "方法") {
        return "method";
    }
    if (kind == "静态方法") {
        return "static_method";
    }
    if (kind == "函数") {
        return "function";
    }
    return kind;
}

/*
 * Reconstruct the public dependency contract from its symbol file without
 * evaluating implementation code.
 */
void import_symbols(const std::filesystem::path &path, const std::string &library,
                    const std::string &origin, ModuleAst &module) {
    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw SourceError("cannot open symbol file: " + path.string());
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line == "__compile_time__|source_required||void|") {
            continue;
        }
        auto fields = split_fields(line, '|');
        if (fields.size() != 5) {
            throw SourceError("invalid symbol line in " + path.string() + ": " + line);
        }
        fields[0] = detail::decode_symbol_field(std::move(fields[0]));
        fields[2] = detail::decode_symbol_field(std::move(fields[2]));
        constexpr std::string_view withobj_suffix = "_withobj";
        auto kind = canonical_symbol_kind(fields[1]);
        const bool withobj = kind.ends_with(withobj_suffix);
        if (withobj)
            kind.remove_suffix(withobj_suffix.size());
        if (kind == "namespace") {
            module.namespaces.emplace_back(fields[0], origin);
            continue;
        }
        if (kind == "alias") {
            module.aliases.push_back({fields[0], symbol_type(fields[3]), 0, 0, origin});
            continue;
        }
        if (kind == "global") {
            auto metadata = split_fields(fields[4], ',');
            if (metadata.size() != 2 || metadata[1].size() < 2 || metadata[1][1] != ':') {
                throw SourceError("invalid global symbol: " + fields[0]);
            }
            GlobalAst global;
            global.name = fields[0];
            global.namespace_name = metadata[0];
            global.origin = origin;
            global.type = symbol_type(fields[3]);
            global.constant = true;
            if (metadata[1] == "n:") {
                if (!global.type.is_nullable())
                    throw SourceError("None global requires nullable type: " + global.name);
                global.initializer = std::make_unique<NoneExpr>();
                module.globals.push_back(std::move(global));
                continue;
            }
            auto literal = std::make_unique<LiteralExpr>();
            auto payload = metadata[1].substr(2);
            switch (metadata[1][0]) {
            case 'i':
                literal->value = std::stoll(payload);
                break;
            case 'u':
                literal->value = std::stoull(payload);
                break;
            case 'f':
                literal->value = std::stod(payload);
                break;
            case 'b':
                literal->value = payload == "1";
                break;
            case 'S':
                literal->object_string = true;
                [[fallthrough]];
            case 's':
                literal->value = unhex_text(payload);
                break;
            default:
                throw SourceError("invalid global literal tag: " + fields[0]);
            }
            global.initializer = std::move(literal);
            module.globals.push_back(std::move(global));
            continue;
        }
        if (kind == "class" || kind == "enum") {
            SpaceAst space;
            space.name = fields[0];
            space.origin = origin;
            space.unsigned_class = fields[4].starts_with("unsigned,");
            space.base_name = space.unsigned_class ? fields[4].substr(9) : fields[4];
            space.visibility = Visibility::public_access;
            space.non_type = true;
            space.enumeration = kind == "enum";
            module.spaces.push_back(std::move(space));
            continue;
        }
        if (kind == "friend_function" || kind == "friend_class" || kind == "friend_method") {
            auto space = std::find_if(module.spaces.begin(), module.spaces.end(),
                                      [&](const SpaceAst &candidate) {
                                          return candidate.name == fields[0];
                                      });
            if (space == module.spaces.end()) {
                throw SourceError("friend appears before its space symbol: " + fields[0]);
            }
            FriendAst item;
            item.kind = kind == "friend_function" ? FriendKind::function
                        : kind == "friend_class"  ? FriendKind::class_type
                                                  : FriendKind::method;
            item.target = fields[4];
            if (item.kind == FriendKind::method) {
                auto separator = item.target.rfind("::");
                if (separator == std::string::npos) {
                    throw SourceError("invalid friend method symbol: " + fields[0]);
                }
                item.member = item.target.substr(separator + 2);
                item.target.resize(separator);
            }
            space->friends.push_back(std::move(item));
            continue;
        }
        if (kind == "member" || kind == "override_member") {
            auto separator = fields[0].find('.');
            if (separator == std::string::npos) {
                throw SourceError("invalid member symbol name: " + fields[0]);
            }
            auto owner = fields[0].substr(0, separator);
            auto space = std::find_if(module.spaces.begin(), module.spaces.end(),
                                      [&](const SpaceAst &candidate) {
                                          return candidate.name == owner;
                                      });
            if (space == module.spaces.end()) {
                throw SourceError("member appears before its space symbol: " + fields[0]);
            }
            auto metadata = split_fields(fields[4], ',');
            if (metadata.size() < 2 || metadata.size() > 3) {
                throw SourceError("invalid member metadata: " + fields[0]);
            }
            SpaceMember member;
            member.name = fields[0].substr(separator + 1);
            member.type = symbol_type(fields[3]);
            member.visibility = kind == "override_member"  ? Visibility::override_access
                                : metadata[0] == "private" ? Visibility::private_access
                                : metadata[0] == "static"  ? Visibility::static_access
                                                           : Visibility::public_access;
            member.constant = metadata[1] == "1";
            if (metadata.size() == 3) {
                auto initializer = std::make_unique<LiteralExpr>();
                initializer->value = std::stoll(metadata[2]);
                member.initializer = std::move(initializer);
            }
            space->members.push_back(std::move(member));
            continue;
        }
        FunctionAst function;
        function.result = symbol_type(fields[3]);
        function.external_library = library;
        function.external_symbol = fields[2];
        function.origin = origin;
        function.visibility = Visibility::public_access;
        if (function.external_symbol.empty()) {
            throw SourceError("missing shorthand symbol: " + fields[0]);
        }
        if (!fields[4].empty()) {
            auto parameters = split_type_list(fields[4]);
            for (std::size_t index = 0; index < parameters.size(); ++index) {
                function.parameters.push_back(
                    {"arg" + std::to_string(index), symbol_type(parameters[index])});
            }
        }
        if (kind == "function" || kind == "free_operator") {
            function.name = fields[0];
            function.operator_result = kind == "free_operator";
            module.functions.push_back(std::move(function));
            continue;
        }
        const auto private_tag = kind == "private_method" || kind == "private_static_method" ||
                                 kind == "private_operator_left" ||
                                 kind == "private_operator_right";
        const auto scoped_tag = kind == "static_method" || kind == "private_static_method";
        const auto scoped_name = fields[0].find("::") != std::string::npos;
        auto separator = fields[0].find(scoped_name ? "::" : ".");
        if (separator == std::string::npos) {
            throw SourceError("invalid method symbol name: " + fields[0]);
        }
        auto owner = fields[0].substr(0, separator);
        function.owner = owner;
        function.name = fields[0].substr(separator + (scoped_name ? 2 : 1));
        if (withobj) {
            if (scoped_name ||
                (kind != "method" && kind != "private_method" && kind != "override_method"))
                throw SourceError("invalid @withobj method symbol: " + fields[0]);
            function.annotations.push_back({"withobj", 0, 0});
        }
        if (function.name == "null")
            function.operator_result = true;
        function.visibility = private_tag                 ? Visibility::private_access
                              : kind == "override_method" ? Visibility::override_access
                              : scoped_tag                ? Visibility::static_access
                                                          : Visibility::public_access;
        if (kind == "operator_left" || kind == "operator_right" ||
            kind == "private_operator_left" || kind == "private_operator_right") {
            function.operator_result = true;
            function.self_parameter_index = kind.ends_with("left") ? 0u : 1u;
        }
        auto space = std::find_if(module.spaces.begin(), module.spaces.end(),
                                  [&](const SpaceAst &candidate) {
                                      return candidate.name == owner;
                                  });
        if (space == module.spaces.end()) {
            throw SourceError("method appears before its space symbol: " + fields[0]);
        }
        if (function.name == "init") {
            space->non_type = false;
        }
        space->methods.push_back(std::move(function));
    }
    for (auto &space : module.spaces)
        for (auto &method : space.methods)
            method.non_type_owner = space.non_type;
}

std::string trim_copy(std::string value) {
    auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

Type c_header_type(std::string value) {
    value = trim_copy(std::move(value));
    if (value.starts_with("const "))
        value = trim_copy(value.substr(6));
    if (value == "Axiom::Int" || value == "int64_t" || value == "std::int64_t" ||
        value == "long long")
        return Type::integer;
    if (value == "Axiom::Byte" || value == "uint8_t" || value == "std::uint8_t")
        return Type::byte;
    if (value == "Axiom::Float" || value == "double" || value == "float")
        return Type::floating;
    if (value == "Axiom::Bool" || value == "bool")
        return Type::boolean;
    if (value == "Axiom::Str" || value == "Axiom::String" || value == "const char*" ||
        value == "char const*" || value == "char*")
        return Type::string;
    if (value == "Axiom::Void" || value == "void")
        return Type::void_type;
    throw SourceError("unsupported C extension type in header: " + value);
}

/*
 * Translate the supported subset of C declarations to checked foreign-function
 * signatures.
 */
void import_c_header(const std::filesystem::path &header, const std::string &library_file,
                     const std::string &owner, ModuleAst &module) {
    std::ifstream input(header, std::ios::binary);
    if (!input)
        throw SourceError("cannot open C extension header: " + header.string());
    std::string text(std::istreambuf_iterator<char>(input), {});
    text = std::regex_replace(text, std::regex(R"(/\*[\s\S]*?\*/|//[^\r\n]*)"), "");
    SpaceAst space;
    space.name = owner;
    space.origin = owner;
    space.non_type = true;
    space.visibility = Visibility::public_access;
    const std::regex declaration(
        R"((?:AXIOM_C_EXPORT|extern\s+"C"(?:\s+__declspec\s*\(\s*dllexport\s*\))?)\s+([A-Za-z_][A-Za-z0-9_:]*(?:\s+const)?\s*\*?)\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(([^)]*)\)\s*;)");
    for (std::sregex_iterator it(text.begin(), text.end(), declaration), end; it != end; ++it) {
        FunctionAst function;
        function.owner = owner;
        function.name = (*it)[2].str();
        if (function.name.starts_with("_F"))
            continue;
        function.result = c_header_type((*it)[1].str());
        function.visibility = Visibility::static_access;
        function.non_type_owner = true;
        function.c_external = true;
        function.external_library = library_file;
        auto arguments = trim_copy((*it)[3].str());
        if (!arguments.empty() && arguments != "void") {
            for (auto field : split_fields(arguments, ',')) {
                field = trim_copy(std::move(field));
                auto split = field.find_last_of(" \t");
                auto type_text = split == std::string::npos ? field : field.substr(0, split);
                function.parameters.push_back(
                    {"arg" + std::to_string(function.parameters.size()), c_header_type(type_text)});
            }
        }
        space.methods.push_back(std::move(function));
    }
    if (space.methods.empty())
        throw SourceError(
            "C extension header contains no AXIOM_C_EXPORT or extern \"C\" declarations: " +
            header.string());
    module.spaces.push_back(std::move(space));
}

/*
 * Resolve imports recursively while retaining direct visibility boundaries and
 * tracking dependencies.
 */
LoadedModule load_linked_module(const std::filesystem::path &source,
                                const std::vector<std::filesystem::path> &library_paths,
                                ImportPriority priority = ImportPriority::default_order,
                                std::optional<std::string_view> root_source = std::nullopt) {
    enum class Visit {
        visiting,
        done
    };
    std::unordered_map<std::string, Visit> visits;
    std::unordered_set<std::string> imported_interfaces;
    std::unordered_map<std::string, std::pair<std::filesystem::path, std::filesystem::path>>
        imported_c_headers;
    LoadedModule result;
    auto read = [&](const std::filesystem::path &path) {
        if (root_source &&
            std::filesystem::weakly_canonical(path) == std::filesystem::weakly_canonical(source))
            return std::string(*root_source);
        std::ifstream input(path, std::ios::binary);
        if (!input)
            throw SourceError("cannot open source file: " + path.string());
        std::ostringstream text;
        text << input.rdbuf();
        return text.str();
    };
    auto append_unique = [](std::vector<std::filesystem::path> &values,
                            const std::filesystem::path &value) {
        auto normalized = value.lexically_normal();
        if (std::find(values.begin(), values.end(), normalized) == values.end())
            values.push_back(std::move(normalized));
    };
    auto standard_directories = [&]() {
        std::vector<std::filesystem::path> directories;
        for (const auto &directory : library_paths)
            if (directory.filename() == "std")
                append_unique(directories, directory);
        append_unique(directories, std::filesystem::current_path() / "std");
        return directories;
    };
    std::function<void(const std::filesystem::path &, bool, const std::string &, bool)> load;
    load = [&](const std::filesystem::path &path, bool root, const std::string &origin,
               bool file_link) {
        auto absolute = std::filesystem::weakly_canonical(path);
        auto key = absolute.generic_string();
        if (auto state = visits.find(key); state != visits.end()) {
            if (state->second == Visit::visiting)
                throw SourceError("circular import detected at: " + key);
            return;
        }
        visits.emplace(key, Visit::visiting);
        Parser parser(Lexer(read(absolute)).scan());
        auto module = parser.parse();
        if (root) {
            result.root_exported = module.exported;
        }
        if (!root && !file_link && !module.exported)
            throw SourceError("imported library does not begin with export: " + key);
        for (const auto &item : module.imports) {
            if (item.source != ImportSource::file)
                result.module.direct_imports[origin].insert(item.name);
            if (!item.dynamic_path.empty()) {
                result.module.imports.push_back(item);
                continue;
            }
            const auto &name = item.name;
            if (item.source != ImportSource::local && item.source != ImportSource::file) {
                if (name == "std") {
                    install_std(result.module);
                    continue;
                }
                if (name == "cpp") {
                    install_cpp(result.module);
                    continue;
                }
                if (name == "os") {
                    install_os(result.module);
                    continue;
                }
            }
            std::vector<std::filesystem::path> directories;
            if (item.source == ImportSource::local || item.source == ImportSource::file)
                append_unique(directories, absolute.parent_path());
            else if (item.source == ImportSource::standard)
                directories = standard_directories();
            else {
                directories = standard_directories();
                for (const auto &directory : library_paths)
                    append_unique(directories, directory);
                append_unique(directories, absolute.parent_path());
                append_unique(directories, std::filesystem::current_path() / "src" / "Clib");
                append_unique(directories, std::filesystem::current_path() / "Clib");
            }
            if (item.source == ImportSource::file) {
                auto linked = absolute.parent_path() / (name + ".ax");
                if (!std::filesystem::is_regular_file(linked))
                    throw SourceError("linked source file not found: " + linked.string());
                load(linked, false, origin, true);
                continue;
            }
            auto load_header = [&] {
                for (const auto &directory : directories) {
                    const auto declaration_file = directory / (name + ".axi");
                    if (!std::filesystem::is_regular_file(declaration_file))
                        continue;
                    const auto interface_key =
                        name + '\x1f' +
                        std::filesystem::weakly_canonical(declaration_file).generic_string();
                    if (imported_interfaces.contains(interface_key)) {
                        return true;
                    }
                    ModuleAst declarations;
                    try {
                        Parser declaration_parser(Lexer(read(declaration_file)).scan());
                        declarations = declaration_parser.parse_interface(name);
                    } catch (const SourceError &error) {
                        throw SourceError(format_source_diagnostic(read(declaration_file), error,
                                                                   declaration_file.string()));
                    }
                    for (auto &function : declarations.functions) {
                        function.origin = name;
                        function.source_path = declaration_file.string();
                        result.module.functions.push_back(std::move(function));
                    }
                    for (auto &dependency : declarations.imports)
                        result.module.imports.push_back(std::move(dependency));
                    imported_interfaces.insert(interface_key);
                    return true;
                }
                return false;
            };
            auto load_symbols = [&] {
                for (const auto &directory : directories) {
                    auto symbols = directory / (name + ".symbol"),
                         binary = directory / (name + ".axbin");
                    if (std::filesystem::is_regular_file(symbols)) {
                        if (read(symbols).find("__compile_time__|source_required||void|") !=
                            std::string::npos) {
                            auto body = directory / (name + ".ax");
                            // Build outputs may be staged separately from their source files.
                            // Reuse the declared import search order when the adjacent body is absent.
                            if (!std::filesystem::is_regular_file(body)) {
                                for (const auto &source_directory : directories) {
                                    const auto candidate = source_directory / (name + ".ax");
                                    if (std::filesystem::is_regular_file(candidate)) {
                                        body = candidate;
                                        break;
                                    }
                                }
                            }
                            if (!std::filesystem::is_regular_file(body))
                                throw SourceError("inline/const library requires source body: " +
                                                  body.string());
                            load(body, false, name, false);
                        } else {
                            if (!std::filesystem::is_regular_file(binary))
                                throw SourceError("library binary missing beside symbol file: " +
                                                  binary.string());
                            import_symbols(symbols, binary.filename().string(), name,
                                           result.module);
                        }
                        return true;
                    }
                }
                return false;
            };
            auto load_c_header = [&] {
                for (const auto &directory : directories) {
                    std::filesystem::path binary;
                    for (const auto &candidate : std::array{
                             directory / (name + ".dll"), directory / ("lib" + name + ".dylib"),
                             directory / (name + ".dylib"), directory / ("lib" + name + ".so"),
                             directory / (name + ".so"), directory / "bin" / (name + ".dll"),
                             directory / "bin" / ("lib" + name + ".so")})
                        if (std::filesystem::is_regular_file(candidate)) {
                            binary = candidate;
                            break;
                        }
                    std::filesystem::path header;
                    for (const auto &candidate :
                         std::array{directory / "include" / (name + ".hpp"),
                                    directory / "include" / (name + ".h"),
                                    directory / (name + ".hpp"), directory / (name + ".h")})
                        if (std::filesystem::is_regular_file(candidate)) {
                            header = candidate;
                            break;
                        }
                    if (!binary.empty() || !header.empty()) {
                        if (binary.empty())
                            throw SourceError("C extension dynamic library missing for import: " +
                                              name);
                        if (header.empty())
                            throw SourceError("C extension header missing for import: " + name);
                        // Multiple source modules commonly share the same native
                        // standard-library dependency. Import its type space once.
                        const auto identity = std::pair{std::filesystem::weakly_canonical(header),
                                                        std::filesystem::weakly_canonical(binary)};
                        const auto [entry, inserted] = imported_c_headers.emplace(name, identity);
                        if (!inserted && entry->second != identity)
                            throw SourceError("conflicting C extension imports: " + name);
                        if (inserted)
                            import_c_header(header, binary.filename().string(), name, result.module);
                        return true;
                    }
                }
                return false;
            };
            auto load_source = [&] {
                for (const auto &directory : directories) {
                    const auto candidate = directory / (name + ".ax");
                    if (std::filesystem::is_regular_file(candidate)) {
                        load(candidate, false, name, false);
                        return true;
                    }
                }
                return false;
            };
            const bool source_available =
                std::any_of(directories.begin(), directories.end(), [&](const auto &directory) {
                    return std::filesystem::is_regular_file(directory / (name + ".ax"));
                });
            const auto load_kind = [&](ImportPriority kind) {
                switch (kind) {
                case ImportPriority::source:
                    return load_source();
                case ImportPriority::header:
                    return load_header();
                case ImportPriority::c_header:
                    return load_c_header();
                case ImportPriority::symbol:
                    return load_symbols();
                default:
                    return false;
                }
            };
            if (load_kind(priority) ||
                (priority != ImportPriority::header && !source_available && load_header()) ||
                (priority != ImportPriority::symbol && load_symbols()) ||
                (priority != ImportPriority::c_header && load_c_header()) ||
                (priority != ImportPriority::source && load_source()))
                continue;
            throw SourceError((item.source == ImportSource::standard
                                   ? "standard library not found: "
                               : item.source == ImportSource::local ? "local library not found: "
                                                                    : "library not found: ") +
                              name);
        }
        if (!result.module.aliases.empty()) {
            Parser resolved_parser(Lexer(read(absolute)).scan(), result.module.aliases);
            module = resolved_parser.parse();
        }
        for (auto &global : module.globals)
            global.origin = origin;
        for (auto &function : module.functions) {
            function.origin = origin;
            function.source_path = absolute.string();
        }
        for (auto *collection : {&module.spaces, &module.models})
            for (auto &space : *collection) {
                space.origin = origin;
                space.source_path = absolute.string();
                for (auto &method : space.methods) {
                    method.origin = origin;
                    method.source_path = absolute.string();
                }
            }
        for (auto &alias : module.aliases) {
            alias.origin = origin;
            result.module.aliases.push_back(std::move(alias));
        }
        for (auto &directive : module.using_directives) {
            directive.origin = origin;
            result.module.using_directives.push_back(std::move(directive));
        }
        for (auto &item : module.namespaces) {
            item.second = origin;
            result.module.namespaces.push_back(std::move(item));
        }
        const bool include_all = root || file_link;
        for (auto &global : module.globals)
            result.module.globals.push_back(std::move(global));
        for (auto &function : module.functions)
            result.module.functions.push_back(std::move(function));
        for (auto &space : module.spaces)
            if (include_all || space.visibility == Visibility::public_access)
                result.module.spaces.push_back(std::move(space));
        for (auto &space : module.models)
            if (include_all || space.visibility == Visibility::public_access)
                result.module.models.push_back(std::move(space));
        visits[key] = Visit::done;
    };
    load(source, true, "__root", false);
    result.module.restrict_imports = true;
    install_core(result.module);
    resolve_using(result.module);
    apply_declaration_moves(result.module);
    if (result.root_exported)
        result.root_symbols = symbol_text(result.module, "__root");
    return result;
}

std::string symbol_text(ModuleAst &module, std::string_view origin) {
    prepare_compile_time_globals(module);
    std::ostringstream output;
    std::unordered_set<std::string> namespaces;
    for (const auto &[name, declared_origin] : module.namespaces)
        if ((origin.empty() || declared_origin == origin) && namespaces.insert(name).second)
            output << detail::encode_symbol_field(name) << "|namespace||void|\n";
    for (const auto &alias : module.aliases)
        if (origin.empty() || alias.origin == origin)
            output << alias.name << "|alias||" << alias.type.display() << "|\n";
    bool source_required = std::any_of(
        module.functions.begin(), module.functions.end(), [&](const FunctionAst &function) {
            if (!origin.empty() && function.origin != origin)
                return false;
            return data_annotation(function.annotations, "database") ||
                   data_annotation(function.annotations, "datamove") || function.generic_template ||
                   function.inline_function || function.const_function ||
                   !function.model_parameter.empty();
        });
    for (const auto &space : module.spaces)
        if (origin.empty() || space.origin == origin)
            source_required =
                source_required || data_annotation(space.annotations, "database") ||
                std::any_of(space.methods.begin(), space.methods.end(),
                            [](const FunctionAst &function) {
                                return function.inline_function || function.const_function;
                            });
    source_required =
        source_required ||
        std::any_of(module.models.begin(), module.models.end(), [&](const auto &model) {
            return origin.empty() || model.origin == origin;
        });
    if (source_required)
        output << "__compile_time__|source_required||void|\n";
    for (const auto &global : module.globals)
        if (origin.empty() || global.origin == origin)
            output << global.name << "|global|_G" << global.name << '|' << global.type.display()
                   << '|' << global.namespace_name << ',' << global_literal(global) << '\n';
    for (const auto &function : module.functions) {
        if ((!origin.empty() && function.origin != origin) ||
            function.visibility != Visibility::public_access || function.generic_template)
            continue;
        std::vector<Type> types;
        for (const auto &parameter : function.parameters)
            types.push_back(parameter.type);
        output << detail::encode_symbol_field(function.name) << '|'
               << ((is_binary_operator_name(function.name) || is_unary_operator_name(function.name))
                       ? "free_operator"
                       : "function")
               << '|' << detail::encode_symbol_field(ast_function_symbol(function)) << '|'
               << function.result.display() << '|';
        for (std::size_t index = 0; index < types.size(); ++index) {
            if (index)
                output << ',';
            output << types[index].display();
        }
        output << '\n';
    }
    for (const auto &space : module.spaces) {
        if ((!origin.empty() && space.origin != origin) ||
            space.visibility != Visibility::public_access || space.dynamic_interface) {
            continue;
        }
        output << space.name << '|' << (space.enumeration ? "enum" : "class") << '|'
               << space_symbol(space.name) << '|' << space.name << '|'
               << (space.unsigned_class ? "unsigned," : "") << space.base_name << '\n';
        for (const auto &item : space.friends) {
            const auto tag = item.kind == FriendKind::function     ? "friend_function"
                             : item.kind == FriendKind::class_type ? "friend_class"
                                                                   : "friend_method";
            output << space.name << '|' << tag << "||void|" << item.target;
            if (item.kind == FriendKind::method) {
                output << "::" << item.member;
            }
            output << '\n';
        }
        for (const auto &member : space.members) {
            const auto access = member.visibility == Visibility::private_access    ? "private"
                                : member.visibility == Visibility::static_access   ? "static"
                                : member.visibility == Visibility::override_access ? "override"
                                                                                   : "public";
            output << space.name << '.' << member.name << '|'
                   << (member.visibility == Visibility::override_access ? "override_member"
                                                                        : "member")
                   << '|' << space_symbol(space.name) << symbol_separator << "_V" << member.name
                   << '|' << member.type.display() << '|' << access << ','
                   << (member.constant ? 1 : 0);
            if (space.enumeration && member.initializer) {
                output << ','
                       << std::get<std::int64_t>(
                              static_cast<LiteralExpr *>(member.initializer.get())->value);
            }
            output << '\n';
        }
        for (const auto &method : space.methods) {
            if (method.visibility == Visibility::private_access && space.friends.empty()) {
                continue;
            }
            std::vector<Type> types;
            for (const auto &parameter : method.parameters) {
                types.push_back(parameter.type);
            }
            const auto scoped_method = method.visibility == Visibility::static_access ||
                                       space.non_type || method.name == "null";
            std::string tag;
            if (method.self_parameter_index) {
                if (method.visibility == Visibility::private_access) {
                    tag = *method.self_parameter_index == 0 ? "private_operator_left"
                                                            : "private_operator_right";
                } else {
                    tag = *method.self_parameter_index == 0 ? "operator_left" : "operator_right";
                }
            } else if (method.visibility == Visibility::private_access) {
                tag = scoped_method ? "private_static_method" : "private_method";
            } else if (method.visibility == Visibility::override_access) {
                tag = "override_method";
            } else {
                tag = scoped_method ? "static_method" : "method";
            }
            if (std::any_of(method.annotations.begin(), method.annotations.end(),
                            [](const Annotation &a) {
                                return a.name == "withobj";
                            }))
                tag += "_withobj";
            output << detail::encode_symbol_field(space.name + (scoped_method ? "::" : ".") +
                                                  method.name)
                   << '|' << tag << '|' << detail::encode_symbol_field(ast_function_symbol(method))
                   << '|' << method.result.display() << '|';
            for (std::size_t index = 0; index < types.size(); ++index) {
                if (index != 0) {
                    output << ',';
                }
                output << types[index].display();
            }
            output << '\n';
        }
    }
    return output.str();
}
} // namespace

/*
 * Compile an in-memory source unit through the same front-end stages as file
 * compilation.
 */
bytecode::Program compile_source_at(std::string_view source,
                                    const std::filesystem::path &source_path,
                                    const std::vector<std::filesystem::path> &library_paths,
                                    std::vector<SourceWarning> *warnings,
                                    const std::function<void(const ModuleAst &)> &inspect) {
    auto loaded =
        load_linked_module(source_path, library_paths, ImportPriority::default_order, source);
    TypeChecker{}.check(loaded.module, true);
    if (inspect)
        inspect(loaded.module);
    if (warnings)
        *warnings = loaded.module.warnings;
    Optimizer{}.optimize(loaded.module);
    return Compiler{}.compile(loaded.module, true);
}

bytecode::Program compile_file(const std::filesystem::path &source,
                               const std::vector<std::filesystem::path> &library_paths,
                               std::vector<SourceWarning> *warnings, ImportPriority priority) {
    return compile_file(source, library_paths, warnings, priority, false);
}

bytecode::Program compile_file(const std::filesystem::path &source,
                               const std::vector<std::filesystem::path> &library_paths,
                               std::vector<SourceWarning> *warnings, ImportPriority priority,
                               bool lto) {
    auto loaded = load_linked_module(source, library_paths, priority);
    TypeChecker{}.check(loaded.module, true);
    if (warnings)
        *warnings = loaded.module.warnings;
    Optimizer{}.optimize(loaded.module);
    auto program = Compiler{}.compile(loaded.module, true);
    if (lto)
        program =
            link_time_optimize(std::move(program), std::filesystem::absolute(source).parent_path(),
                               {false, {}, library_paths});
    return program;
}

/*
 * Compile the library and construct its matching symbol-table artifact.
 */
LibraryArtifacts compile_library_file(const std::filesystem::path &source,
                                      const std::vector<std::filesystem::path> &library_paths,
                                      std::vector<SourceWarning> *warnings,
                                      ImportPriority priority) {
    return compile_library_file(source, library_paths, warnings, priority, false);
}

LibraryArtifacts compile_library_file(const std::filesystem::path &source,
                                      const std::vector<std::filesystem::path> &library_paths,
                                      std::vector<SourceWarning> *warnings, ImportPriority priority,
                                      bool lto) {
    auto loaded = load_linked_module(source, library_paths, priority);
    if (!loaded.root_exported)
        throw SourceError("library source must begin with export");
    TypeChecker{}.check(loaded.module, false);
    if (warnings)
        *warnings = loaded.module.warnings;
    Optimizer{}.optimize(loaded.module);
    auto program = Compiler{}.compile(loaded.module, false);
    if (lto) {
        std::vector<std::string> public_symbols;
        for (const auto &function : loaded.module.functions)
            if (function.origin == "__root" && function.visibility == Visibility::public_access &&
                !function.generic_template)
                public_symbols.push_back(ast_function_symbol(function));
        for (const auto &space : loaded.module.spaces)
            if (space.origin == "__root" && space.visibility == Visibility::public_access)
                for (const auto &method : space.methods)
                    if (!method.generic_template &&
                        (method.visibility != Visibility::private_access || !space.friends.empty()))
                        public_symbols.push_back(ast_function_symbol(method));
        program =
            link_time_optimize(std::move(program), std::filesystem::absolute(source).parent_path(),
                               {true, std::move(public_symbols), library_paths});
    }
    return {std::move(program), std::move(loaded.root_symbols)};
}

ModuleAst load_aot_module_file(const std::filesystem::path &source,
                               const std::vector<std::filesystem::path> &library_paths) {
    auto loaded = load_linked_module(source, library_paths);
    TypeChecker{}.check(loaded.module, true);
    Optimizer{}.optimize(loaded.module);
    return std::move(loaded.module);
}

std::string assembly_function_symbol(const bytecode::Function &function,
                                     const std::vector<std::string> &signature) {
    if (signature.size() != static_cast<std::size_t>(function.parameter_count) + 1)
        throw SourceError("assembly signature parameter count mismatch: " + function.name);
    std::string declaration =
        "export; func " + function.name + ":public " + signature.front() + "(";
    for (std::size_t index = 1; index < signature.size(); ++index) {
        if (index > 1)
            declaration += ',';
        declaration += signature[index] + " arg" + std::to_string(index);
    }
    declaration += "){}";
    auto module = Parser(Lexer(declaration).scan()).parse();
    if (module.functions.size() != 1 || !module.spaces.empty() || !module.globals.empty() ||
        !module.imports.empty())
        throw SourceError("invalid assembly function signature");
    const auto &parsed = module.functions.front();
    if (parsed.parameters.size() != function.parameter_count ||
        static_cast<std::uint32_t>(parsed.result.kind) != function.return_type ||
        ast_function_symbol(parsed) != function.symbol)
        throw SourceError("assembly signature does not match .function: " + function.name);
    for (const auto &parameter : parsed.parameters)
        if (parameter.type == Type::void_type || parameter.type.is_generic())
            throw SourceError("assembly export requires concrete non-void parameters");
    if (parsed.result.is_generic())
        throw SourceError("assembly export requires a concrete return type");
    return symbol_text(module);
}

} // namespace axiom
