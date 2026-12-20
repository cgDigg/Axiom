/*
 * Module: Builds the AST from tokens, resolves syntactic type aliases and
 * implements precedence-aware expression parsing.
 */

#include "language_internal.hpp"

namespace axiom {
using namespace language_detail;

Parser::Parser(std::vector<Token> tokens, const std::vector<TypeAlias> &aliases)
    : tokens_(std::move(tokens)) {
    for (std::size_t index = 0; index + 1 < tokens_.size(); ++index) {
        if (tokens_[index].kind != TokenKind::identifier ||
            (tokens_[index].text != "class" && tokens_[index].text != "enum" &&
             tokens_[index].text != "namespace"))
            continue;
        const auto next = index + 1 + (tokens_[index + 1].text == "unsigned" ? 1 : 0);
        if (next < tokens_.size())
            cast_type_names_.emplace(tokens_[next].text, true);
    }
    for (const auto &alias : aliases)
        if (!aliases_.emplace(alias.name, alias.type).second)
            throw SourceError("duplicate type alias: " + alias.name, alias.line, alias.column);
}

std::optional<Type> Parser::find_alias(std::string_view name) const {
    auto scope = namespace_prefix_;
    for (;;) {
        const auto found = aliases_.find(lower_namespace_name(scope + std::string(name)));
        if (found != aliases_.end())
            return found->second;
        if (scope.empty())
            return std::nullopt;
        scope.resize(scope.size() - 2);
        const auto parent = scope.rfind("::");
        scope = parent == std::string::npos ? std::string{} : scope.substr(0, parent + 2);
    }
}

std::string Parser::alias_receiver(std::string name) const {
    auto end = name.size();
    for (;;) {
        if (const auto alias = find_alias(name.substr(0, end)); alias && alias->is_custom())
            return alias->name + name.substr(end);
        if (end == 0)
            return name;
        const auto separator = name.rfind("::", end - 1);
        if (separator == std::string::npos)
            return name;
        end = separator;
    }
}

/*
 * Consume only an actual matching syntax token. Literal text must never stand
 * in for punctuation.
 */
bool Parser::accept(std::string_view s) {
    // String literals never satisfy keyword or operator matches, even when
    // their content equals one, for example the a+"::"S expression.
    const auto &token = tokens_[current_];
    if (token.kind == TokenKind::string || token.kind == TokenKind::string_object)
        return false;
    if (token.text == s) {
        ++current_;
        return true;
    }
    return false;
}

const Token &Parser::expect(std::string_view s) {
    if (!accept(s))
        error(std::string("expected '") + std::string(s) + "'");
    return tokens_[current_ - 1];
}

std::string Parser::identifier() {
    if (tokens_[current_].kind != TokenKind::identifier)
        error("expected identifier");
    if (tokens_[current_].text == "None" || tokens_[current_].text == "unsigned" ||
        tokens_[current_].text == "rmtype" || tokens_[current_].text == "using" ||
        tokens_[current_].text.starts_with("__axiom_nullable_") ||
        tokens_[current_].text.starts_with("__axiom_unsigned_"))
        error("reserved identifier");
    return tokens_[current_++].text;
}

std::string Parser::qualified_identifier() {
    auto result = identifier();
    while (accept("::"))
        result += "::" + identifier();
    return lower_namespace_name(std::move(result));
}

/*
 * Handle closing angle brackets in nested types even when the lexer combined
 * adjacent characters.
 */
void Parser::expect_list_close() {
    if (accept(">"))
        return;
    if (tokens_[current_].text == ">>") {
        if (speculative_splits_)
            speculative_splits_->emplace_back(current_, tokens_[current_]);
        tokens_[current_].text = ">";
        ++tokens_[current_].column;
        return;
    }
    if (tokens_[current_].text == ">=") {
        if (speculative_splits_)
            speculative_splits_->emplace_back(current_, tokens_[current_]);
        tokens_[current_].text = "=";
        ++tokens_[current_].column;
        return;
    }
    error("expected '>'");
}

[[noreturn]] void Parser::error(std::string_view msg) const {
    const auto &t = tokens_[current_];
    throw SourceError(std::string(msg), t.line, t.column);
}

/*
 * Parse a complete structural type and its modifiers before checking semantic
 * restrictions.
 */
Type Parser::type() {
    const bool unsigned_type = accept("unsigned");
    auto n = qualified_identifier();
    auto qualifier = std::string{};
    if (accept("$")) {
        qualifier = std::move(n);
        if (qualifier != "type" && qualifier != "class" && qualifier != "enum") {
            error("unknown type qualifier");
        }
        n = qualified_identifier();
    }

    Type result;
    if (n == "List" || n == "nsp_std_List") {
        if (!accept("<")) {
            error("List requires an element type");
        }
        result = Type::list(type());
        expect_list_close();
    } else if (n == "handle") {
        if (!accept("<")) {
            error("handle requires a target type");
        }
        result = Type::handle(type());
        expect_list_close();
    } else if (n == "fhandle") {
        expect("<");
        std::vector<Type> signature;
        signature.push_back(type());
        while (accept(","))
            signature.push_back(type());
        expect_list_close();
        result = Type::function_handle(std::move(signature));
    } else if (n == "container") {
        std::vector<std::string> allowed;
        if (accept("<")) {
            do {
                auto candidate = type();
                if (candidate.is_generic() || candidate.is_container() ||
                    candidate == Type::void_type || candidate.is_handle()) {
                    error("container constraint must be a concrete storable type");
                }
                if (std::find(allowed.begin(), allowed.end(), candidate.display()) !=
                    allowed.end()) {
                    error("duplicate container constraint type");
                }
                allowed.push_back(candidate.display());
            } while (accept(","));
            expect_list_close();
            if (allowed.empty()) {
                error("container constraint list cannot be empty");
            }
        }
        result = Type::container(std::move(allowed));
    } else if (n == "auto") {
        std::vector<std::string> allowed;
        if (accept("<")) {
            do {
                auto candidate = type();
                if (candidate.is_generic() || candidate == Type::void_type) {
                    error("auto constraint must be a concrete non-void type");
                }
                allowed.push_back(candidate.display());
            } while (accept(","));
            expect_list_close();
            if (allowed.empty()) {
                error("auto constraint list cannot be empty");
            }
        }
        result = Type::generic(std::move(allowed));
    } else {
        if (const auto parameter = model_types_.find(n); parameter != model_types_.end())
            result = parameter->second;
        else
            result = n == "int"                      ? Type::integer
                     : n == "float"                  ? Type::floating
                     : n == "bool"                   ? Type::boolean
                     : (n == "str" || n == "string") ? Type::string
                     : n == "byte"                   ? Type::byte
                     : n == "void"                   ? Type::void_type
                                                     : Type::custom(n);
        if (result.is_custom() && accept("<")) {
            auto argument = type();
            expect_list_close();
            const auto base = find_alias(n);
            result = Type::model(base && base->is_custom() ? base->name : n, std::move(argument));
        }
    }

    if (result.is_custom())
        if (const auto alias = find_alias(result.name))
            result = *alias;
    if (unsigned_type && result.is_custom() && qualifier.empty()) {
        // An imported alias is resolved when the source is parsed with its interfaces.
        result.name = "unsigned " + result.name;
    } else if (unsigned_type) {
        if (!qualifier.empty() || (result != Type::integer && result != Type::floating))
            error("unsigned requires int or float");
        result = result == Type::integer ? Type::unsigned_integer : Type::unsigned_floating;
    }
    if (!qualifier.empty()) {
        if (result.is_list() || result.is_generic() || result.is_handle() ||
            result.is_container() || result.is_fhandle()) {
            error("type qualifier cannot prefix this type");
        }
        result.qualifier = std::move(qualifier);
    }
    if (accept("[")) {
        if (tokens_[current_].kind != TokenKind::integer) {
            error("array length is required");
        }
        const auto raw = tokens_[current_++].integer_value;
        if (raw == 0 || raw > std::numeric_limits<std::uint32_t>::max()) {
            error("invalid array length");
        }
        expect("]");
        result = Type::array(std::move(result), static_cast<std::uint32_t>(raw));
    }
    if (accept("?"))
        result = Type::nullable(std::move(result));
    return result;
}

Visibility Parser::visibility() {
    if (accept("public"))
        return Visibility::public_access;
    if (accept("private"))
        return Visibility::private_access;
    if (accept("static"))
        return Visibility::static_access;
    if (accept("override"))
        return Visibility::override_access;
    error("expected visibility");
}

std::string Parser::model_parameter() {
    expect("<");
    auto parameter = identifier();
    if (parameter == "int" || parameter == "float" || parameter == "bool" || parameter == "byte" ||
        parameter == "str" || parameter == "void" || parameter == "auto")
        error("model parameter must have its own type name");
    expect_list_close();
    return parameter;
}

/*
 * Collect top-level declarations in source order; later compiler phases
 * resolve their dependencies.
 */
ModuleAst Parser::parse() {
    ModuleAst m;
    auto import_declaration = [&]() {
        ImportAst item;
        if (accept("dimport")) {
            item.name = identifier();
            item.dynamic_path = item.name + ".axbin";
            if (accept("=")) {
                if (tokens_[current_].kind != TokenKind::string)
                    error("dimport library path must be a compile-time string literal");
                item.dynamic_path = tokens_[current_++].text;
            }
            std::string dependency;
            if (item.dynamic_path.size() > axiom_str_max)
                error("dimport library path exceeds compiler size limit");
            try {
                dependency = detail::dynamic_import_dependency(item.name, item.dynamic_path);
            } catch (const std::invalid_argument &exception) {
                error(exception.what());
            }
            SpaceAst dynamic_space;
            dynamic_space.name = item.name;
            dynamic_space.non_type = true;
            dynamic_space.dynamic_interface = true;
            dynamic_space.visibility = Visibility::public_access;
            if (accept("{")) {
                while (!accept("}")) {
                    dynamic_space.methods.push_back(dynamic_function(item.name, dependency));
                }
                accept(";");
            } else {
                expect(";");
            }
            m.spaces.push_back(std::move(dynamic_space));
            m.imports.push_back(std::move(item));
            return;
        }
        if (accept("from")) {
            auto source = identifier();
            item.source = source == "local"  ? ImportSource::local
                          : source == "std"  ? ImportSource::standard
                          : source == "file" ? ImportSource::file
                                             : ImportSource::automatic;
            if (item.source == ImportSource::automatic)
                error("from source must be local, std, or file");
            expect("import");
        } else
            expect("import");
        item.name = identifier();
        expect(";");
        m.imports.push_back(std::move(item));
    };
    if (accept("export")) {
        m.exported = true;
        accept(";");
    }
    while (tokens_[current_].text == "import" || tokens_[current_].text == "from" ||
           tokens_[current_].text == "dimport")
        import_declaration();
    std::function<void(std::string)> declarations = [&](std::string prefix) {
        while (tokens_[current_].kind != TokenKind::end && tokens_[current_].text != "}") {
            namespace_prefix_ = prefix;
            if (tokens_[current_].text == "using") {
                m.using_directives.push_back(using_directive());
                continue;
            }
            const auto declaration_start = current_;
            auto declaration_attributes = annotations();
            std::string class_model;
            if (accept("model")) {
                const auto declaration = current_ - 1;
                class_model = model_parameter();
                auto following_attributes = annotations();
                declaration_attributes.insert(declaration_attributes.end(),
                                              following_attributes.begin(),
                                              following_attributes.end());
                if (tokens_[current_].text != "class" && tokens_[current_].text != "public" &&
                    tokens_[current_].text != "private" && tokens_[current_].text != "static") {
                    current_ = declaration;
                    class_model.clear();
                }
            }
            const bool class_declaration =
                tokens_[current_].text == "class" ||
                ((tokens_[current_].text == "public" || tokens_[current_].text == "private" ||
                  tokens_[current_].text == "static") &&
                 tokens_[current_ + 1].text == "class");
            if (!declaration_attributes.empty() && !class_declaration &&
                tokens_[current_].text != "func" && tokens_[current_].text != "function" &&
                tokens_[current_].text != "model" && tokens_[current_].text != "@")
                error("declaration annotations require a function or class");
            if (class_declaration)
                for (const auto &attribute : declaration_attributes)
                    if (attribute.name != "database" && attribute.name != "datamove")
                        throw SourceError("class annotation must be @database or @datamove",
                                          attribute.line, attribute.column);
            if (accept("rmtype")) {
                const auto start = tokens_[current_];
                const auto name = identifier();
                if (name == "int" || name == "float" || name == "bool" || name == "byte" ||
                    name == "str" || name == "string" || name == "void" || name == "auto" ||
                    name == "List" || name == "handle" || name == "container" || name == "fhandle")
                    error("type alias cannot redefine a built-in type");
                expect("=");
                auto target = type();
                if (target.is_generic())
                    error("type alias requires a concrete type");
                expect(";");
                const auto qualified = lower_namespace_name(prefix + name);
                if (target.is_custom() && target.name == qualified)
                    throw SourceError("type alias cannot refer to itself: " + name, start.line,
                                      start.column);
                if (!aliases_.emplace(qualified, target).second)
                    throw SourceError("duplicate type alias: " + qualified, start.line,
                                      start.column);
                m.aliases.push_back({qualified, std::move(target), start.line, start.column});
                continue;
            }
            if (prefix.empty() &&
                (tokens_[current_].text == "import" || tokens_[current_].text == "from" ||
                 tokens_[current_].text == "dimport")) {
                import_declaration();
                continue;
            }
            if (prefix.empty() && accept("export")) {
                m.exported = true;
                accept(";");
                continue;
            }
            if (tokens_[current_].text == "export" || tokens_[current_].text == "import" ||
                tokens_[current_].text == "from")
                error("imports and export are only valid at file scope");
            if (accept("namespace")) {
                auto name = identifier();
                expect("{");
                m.namespaces.emplace_back(prefix + name, std::string{});
                declarations(prefix + name + "::");
                expect("}");
                continue;
            }
            if (tokens_[current_].text == "value" || tokens_[current_].text == "const") {
                const auto start = tokens_[current_];
                const bool prefix_const = accept("const");
                if (!prefix_const)
                    expect("value");
                const auto names = declaration_names();
                expect(":");
                const bool constant = prefix_const || accept("const");
                if (!constant)
                    error("global variable must be const");
                const auto declared = type();
                auto values = declaration_initializers(names.size());
                for (std::size_t index = 0; index < names.size(); ++index) {
                    if (!values[index])
                        throw SourceError("global const requires initializer", start.line, start.column);
                    GlobalAst global;
                    global.line = names[index].line;
                    global.column = names[index].column;
                    global.constant = constant;
                    global.type = declared;
                    global.initializer = std::move(values[index]);
                    global.namespace_name =
                        prefix.empty() ? std::string{} : prefix.substr(0, prefix.size() - 2);
                    global.name = lower_namespace_name(prefix + names[index].text);
                    m.globals.push_back(std::move(global));
                }
                continue;
            }
            const bool bodyless_class = std::any_of(
                declaration_attributes.begin(), declaration_attributes.end(),
                [](const Annotation &attribute) { return attribute.name == "datamove"; });
            if (tokens_[current_].text == "enum") {
                auto item = enumeration();
                item.namespace_name = prefix.empty() ? std::string{} : prefix.substr(0, prefix.size() - 2);
                item.name = lower_namespace_name(prefix + item.name);
                aliases_.try_emplace(item.name, Type::custom(item.name));
                for (auto &member : item.members)
                    member.type = Type::custom(item.name);
                m.spaces.push_back(std::move(item));
            } else if (tokens_[current_].text == "class") {
                auto item = space(Visibility::public_access, class_model, bodyless_class);
                item.annotations = declaration_attributes;
                item.namespace_name = prefix.empty() ? std::string{} : prefix.substr(0, prefix.size() - 2);
                item.name = lower_namespace_name(prefix + item.name);
                aliases_.try_emplace(item.name, Type::custom(item.name));
                for (auto &method : item.methods) {
                    method.owner = item.name;
                    method.namespace_name =
                        prefix.empty() ? std::string{} : prefix.substr(0, prefix.size() - 2);
                }
                if (item.model_parameter.empty())
                    m.spaces.push_back(std::move(item));
                else
                    m.models.push_back(std::move(item));
            } else if ((tokens_[current_].text == "public" || tokens_[current_].text == "private" ||
                        tokens_[current_].text == "static") &&
                       tokens_[current_ + 1].text == "class") {
                auto access = visibility();
                auto item = space(access, class_model, bodyless_class);
                item.annotations = declaration_attributes;
                item.namespace_name = prefix.empty() ? std::string{} : prefix.substr(0, prefix.size() - 2);
                item.name = lower_namespace_name(prefix + item.name);
                for (auto &method : item.methods) {
                    method.owner = item.name;
                    method.namespace_name =
                        prefix.empty() ? std::string{} : prefix.substr(0, prefix.size() - 2);
                }
                if (item.model_parameter.empty())
                    m.spaces.push_back(std::move(item));
                else
                    m.models.push_back(std::move(item));
            } else {
                current_ = declaration_start;
                auto item = function();
                item.namespace_name =
                    prefix.empty() ? std::string{} : prefix.substr(0, prefix.size() - 2);
                item.name = lower_namespace_name(prefix + item.name);
                m.functions.push_back(std::move(item));
            }
        }
    };
    declarations("");
    return m;
}

/*
 * Preserve annotation arguments and locations until the relevant semantic
 * phase.
 */
std::vector<Annotation> Parser::annotations() {
    std::vector<Annotation> result;
    std::unordered_set<std::string> names;
    while (accept("@")) {
        auto token = tokens_[current_];
        auto name = identifier();
        if (name != "like" && name != "unlike" && name != "debug" && name != "hot" &&
            name != "unhot" && name != "withobj" && name != "agree" && name != "database" &&
            name != "datamove")
            throw SourceError("unknown annotation: @" + name, token.line, token.column);
        std::string argument;
        if (name == "agree" || name == "datamove") {
            expect("(");
            if (name == "datamove") {
                if (!accept("::"))
                    error("@datamove requires an absolute target beginning with '::'");
            } else
                accept("::");
            argument = identifier();
            while (accept("::"))
                argument += "::" + identifier();
            expect(")");
            argument = lower_namespace_name(argument);
        }
        if (!names.insert(name).second && name != "agree")
            throw SourceError("duplicate annotation: @" + name, token.line, token.column);
        result.push_back({name, token.line, token.column, argument});
    }
    if ((names.contains("like") && names.contains("unlike")) ||
        (names.contains("hot") && names.contains("unhot")))
        error("conflicting annotations");
    return result;
}

UsingAst Parser::using_directive() {
    const auto start = expect("using");
    auto target = identifier();
    while (accept("::"))
        target += "::" + identifier();
    expect(";");
    return {std::move(target), namespace_prefix_.empty() ? std::string{} :
            namespace_prefix_.substr(0, namespace_prefix_.size() - 2), {}, start.line, start.column};
}

std::vector<StmtPtr> Parser::block(std::vector<UsingAst> *directives) {
    expect("{");
    std::vector<StmtPtr> b;
    while (directives && tokens_[current_].text == "using")
        directives->push_back(using_directive());
    while (!accept("}")) {
        if (tokens_[current_].kind == TokenKind::end)
            error("unterminated block");
        if (tokens_[current_].text == "using")
            error("function using declarations must precede statements");
        b.push_back(statement());
        for (auto &declaration : pending_declarations_)
            b.push_back(std::move(declaration));
        pending_declarations_.clear();
    }
    return b;
}

/*
 * Select the statement grammar from its leading token and retain nested blocks
 * as owned syntax.
 */
std::vector<Token> Parser::declaration_names() {
    std::vector<Token> names;
    do {
        const auto token = tokens_[current_];
        (void)identifier();
        if (std::any_of(names.begin(), names.end(), [&](const Token &name) {
                return name.text == token.text;
            }))
            throw SourceError("duplicate variable in declaration: " + token.text,
                              token.line, token.column);
        names.push_back(token);
    } while (accept(","));
    return names;
}

std::vector<ExprPtr> Parser::declaration_initializers(std::size_t count) {
    std::vector<ExprPtr> values;
    if (accept("=")) {
        do {
            values.push_back(expression());
        } while (accept(","));
        if (values.size() != count)
            error("variable declaration initializer count must match name count");
    } else
        values.resize(count);
    expect(";");
    return values;
}

StmtPtr Parser::statement() {
    auto attributes = annotations();
    const auto start = tokens_[current_];
    for (const auto &a : attributes)
        if (a.name == "database" || a.name == "datamove")
            throw SourceError("data annotations require a function or class declaration", a.line,
                              a.column);
        else if (a.name == "withobj")
            throw SourceError("@withobj requires a class instance method", a.line, a.column);
    const bool agreements =
        !attributes.empty() && std::all_of(attributes.begin(), attributes.end(), [](const auto &a) {
            return a.name == "agree";
        });
    if (agreements && start.text != "value")
        error("@agree requires a local handle declaration");
    if (!attributes.empty() && !agreements && start.text != "if" && start.text != "while" &&
        start.text != "{")
        error("statement annotations require if, while or a block");
    for (const auto &a : attributes)
        if ((a.name == "like" || a.name == "unlike") && start.text != "if" && start.text != "while")
            throw SourceError("branch annotation requires if or while", a.line, a.column);
    auto located = [&](StmtPtr statement) {
        statement->line = start.line;
        statement->column = start.column;
        statement->annotations = attributes;
        return statement;
    };
    if (accept("pass")) {
        expect(";");
        return located(std::make_unique<PassStmt>());
    }
    if (accept("asm")) {
        expect("{");
        auto statement = std::make_unique<AsmStmt>();
        auto line = start.line;
        while (tokens_[current_].text != "}") {
            const auto &token = tokens_[current_++];
            if (token.kind == TokenKind::end || token.text == "{")
                throw SourceError("expected closing brace for asm block", start.line, start.column);
            while (line < token.line) {
                statement->source += '\n';
                ++line;
            }
            statement->source += token.text + " ";
        }
        expect("}");
        return located(std::move(statement));
    }
    if (start.text == "{") {
        auto statement = std::make_unique<IfStmt>();
        auto condition = std::make_unique<LiteralExpr>();
        condition->value = true;
        statement->condition = std::move(condition);
        statement->then_body = block();
        return located(std::move(statement));
    }
    const bool prefix_const = accept("const");
    if (prefix_const || accept("value")) {
        const auto names = declaration_names();
        expect(":");
        const bool constant = prefix_const || accept("const");
        const bool managed = accept("gc");
        const auto declared = type();
        auto values = declaration_initializers(names.size());
        StmtPtr first;
        for (std::size_t index = 0; index < names.size(); ++index) {
            auto variable = std::make_unique<VariableStmt>();
            variable->name = names[index].text;
            variable->type = declared;
            variable->constant = constant;
            variable->managed = managed;
            variable->initializer = std::move(values[index]);
            auto statement = located(std::move(variable));
            if (index == 0)
                first = std::move(statement);
            else {
                statement->line = names[index].line;
                statement->column = names[index].column;
                pending_declarations_.push_back(std::move(statement));
            }
        }
        return first;
    }
    if (accept("free")) {
        auto s = std::make_unique<FreeStmt>();
        s->name = identifier();
        if (accept("$")) {
            s->qualifier = std::move(s->name);
            s->name = identifier();
        }
        expect(";");
        return located(std::move(s));
    }
    if (accept("return")) {
        auto s = std::make_unique<ReturnStmt>();
        if (!accept(";")) {
            s->value = expression();
            expect(";");
        }
        return located(std::move(s));
    }
    if (accept("throw")) {
        auto s = std::make_unique<ThrowStmt>();
        s->value = expression();
        expect(";");
        return located(std::move(s));
    }
    if (accept("try")) {
        auto s = std::make_unique<TryStmt>();
        s->body = block();
        do {
            const auto &token = expect("catch");
            CatchClause clause;
            clause.line = token.line;
            clause.column = token.column;
            if (accept("(")) {
                if (!accept(")")) {
                    clause.error_type = type();
                    expect(")");
                }
            }
            clause.body = block();
            s->catches.push_back(std::move(clause));
        } while (tokens_[current_].text == "catch");
        return located(std::move(s));
    }
    if (accept("if")) {
        auto root = std::make_unique<IfStmt>();
        auto *branch = root.get();
        branch->condition = expression();
        accept(";");
        branch->then_body = block();
        while (accept("elif")) {
            auto next = std::make_unique<IfStmt>();
            next->condition = expression();
            accept(";");
            next->then_body = block();
            branch->else_body.push_back(std::move(next));
            branch = static_cast<IfStmt *>(branch->else_body.back().get());
        }
        if (accept("else"))
            branch->else_body = block();
        return located(std::move(root));
    }
    if (accept("compif")) {
        auto s = std::make_unique<CompIfStmt>();
        s->condition = expression();
        accept(";");
        s->then_body = block();
        if (accept("else"))
            s->else_body = block();
        return located(std::move(s));
    }
    if (accept("while")) {
        auto s = std::make_unique<WhileStmt>();
        s->condition = expression();
        accept(";");
        s->body = block();
        return located(std::move(s));
    }
    if (accept("loop")) {
        auto s = std::make_unique<LoopStmt>();
        s->body = block();
        return located(std::move(s));
    }
    if (accept("break")) {
        expect(";");
        return located(std::make_unique<BreakStmt>());
    }
    if (accept("continue")) {
        expect(";");
        return located(std::make_unique<ContinueStmt>());
    }
    if (accept("switch")) {
        auto s = std::make_unique<SwitchStmt>();
        expect("(");
        s->value = expression();
        expect(")");
        expect("{");
        while (!accept("}")) {
            expect("case");
            if (accept("default")) {
                if (!s->default_body.empty())
                    error("duplicate switch default");
                s->default_body = block();
                continue;
            }
            SwitchCase item;
            item.value = primary();
            if (!dynamic_cast<LiteralExpr *>(item.value.get()) &&
                !dynamic_cast<MemberExpr *>(item.value.get()))
                error("case requires a literal or enum member");
            item.body = block();
            s->cases.push_back(std::move(item));
        }
        return located(std::move(s));
    }
    auto left = expression();
    if (tokens_[current_].text == "+=" || tokens_[current_].text == "-=" ||
        tokens_[current_].text == "*=" || tokens_[current_].text == "/=" ||
        tokens_[current_].text == "//=") {
        const auto token = tokens_[current_++];
        auto update = std::make_unique<UpdateExpr>();
        update->line = token.line;
        update->column = token.column;
        update->target = std::move(left);
        update->calculation = std::make_unique<BinaryExpr>();
        update->calculation->op = token.text.substr(0, token.text.size() - 1);
        update->calculation->line = token.line;
        update->calculation->column = token.column;
        update->calculation->right = expression();
        auto statement = std::make_unique<ExprStmt>();
        statement->value = std::move(update);
        expect(";");
        return located(std::move(statement));
    }
    if (accept("=")) {
        auto s = std::make_unique<AssignStmt>();
        s->target = std::move(left);
        s->value = tokens_[current_].text == "(" ? init_list() : expression();
        expect(";");
        return located(std::move(s));
    }
    auto s = std::make_unique<ExprStmt>();
    s->value = std::move(left);
    expect(";");
    return located(std::move(s));
}

/*
 * Parse atomic expressions and postfix operations, which bind before binary
 * operators.
 */
ExprPtr Parser::primary() {
    const auto start = tokens_[current_];
    if (accept("::")) {
        auto address = std::make_unique<NameExpr>();
        address->name = identifier();
        while (accept("::"))
            address->name += "::" + identifier();
        address->function_address = true;
        address->line = start.line;
        address->column = start.column;
        return address;
    }
    if (tokens_[current_].kind == TokenKind::symbol && (accept("++") || accept("--"))) {
        auto update = std::make_unique<UpdateExpr>();
        update->line = start.line;
        update->column = start.column;
        update->step = true;
        update->target = primary();
        update->calculation = std::make_unique<BinaryExpr>();
        update->calculation->op = start.text == "++" ? "+" : "-";
        update->calculation->line = start.line;
        update->calculation->column = start.column;
        return update;
    }
    if (accept("not") || accept("!")) {
        auto value = expression(start.text == "!" ? 5 : 3);
        auto literal = std::make_unique<LiteralExpr>();
        literal->value = false;
        auto result = std::make_unique<BinaryExpr>();
        result->op = start.text;
        result->left = std::move(value);
        result->right = std::move(literal);
        result->line = start.line;
        result->column = start.column;
        return result;
    }
    if (accept("+") || accept("-")) {
        // The magnitude of INT64_MIN is representable only as an unsigned token.
        if (start.text == "-" && tokens_[current_].kind == TokenKind::integer &&
            tokens_[current_].integer_value == (std::uint64_t{1} << 63)) {
            ++current_;
            auto literal = std::make_unique<LiteralExpr>();
            literal->line = start.line;
            literal->column = start.column;
            literal->value = axiom_int_min;
            return literal;
        }
        auto value = primary();
        auto zero = std::make_unique<LiteralExpr>();
        zero->value = std::int64_t{0};
        auto result = std::make_unique<BinaryExpr>();
        result->op = "u" + start.text;
        result->left = std::move(value);
        result->right = std::move(zero);
        result->line = start.line;
        result->column = start.column;
        return result;
    }
    if (accept("*")) {
        auto result = std::make_unique<DerefExpr>();
        result->value = primary();
        return result;
    }
    ExprPtr result;
    if (accept("{") || accept("[")) {
        auto array = std::make_unique<ArrayLiteralExpr>();
        array->list_literal = tokens_[current_ - 1].text == "[";
        const auto close = array->list_literal ? "]" : "}";
        if (!accept(close)) {
            do {
                array->values.push_back(expression());
            } while (accept(","));
            expect(close);
        }
        result = std::move(array);
    } else {
        const auto token = tokens_[current_++];
        if (token.kind == TokenKind::integer) {
            auto e = std::make_unique<LiteralExpr>();
            if (token.integer_value > static_cast<std::uint64_t>(axiom_int_max)) {
                e->value = token.integer_value;
                e->wide_integer_spelling = token.text;
            } else {
                e->value = static_cast<std::int64_t>(token.integer_value);
            }
            result = std::move(e);
        } else if (token.kind == TokenKind::floating) {
            auto e = std::make_unique<LiteralExpr>();
            e->value = std::stod(token.text);
            result = std::move(e);
        } else if (token.kind == TokenKind::string || token.kind == TokenKind::string_object) {
            auto e = std::make_unique<LiteralExpr>();
            e->value = token.text;
            e->object_string = false;
            result = std::move(e);
        } else if (token.text == "true" || token.text == "false") {
            auto e = std::make_unique<LiteralExpr>();
            e->value = token.text == "true";
            result = std::move(e);
        } else if (token.text == "unsigned") {
            auto conversion = std::make_unique<CallExpr>();
            if (accept("int"))
                conversion->name = "$unsigned_int";
            else if (accept("float"))
                conversion->name = "$unsigned_float";
            else
                error("unsigned conversion requires int or float");
            expect("(");
            conversion->arguments.push_back(expression());
            expect(")");
            result = std::move(conversion);
        } else if (token.text == "None") {
            result = std::make_unique<NoneExpr>();
        } else if (token.text == "null") {
            auto e = std::make_unique<NullExpr>();
            if (accept(":"))
                e->explicit_type = type();
            result = std::move(e);
        } else if (token.text == "(") {
            const auto saved = current_;
            std::vector<std::pair<std::size_t, Token>> saved_closers;
            auto *previous_splits = speculative_splits_;
            speculative_splits_ = &saved_closers;
            std::optional<Type> target;
            try {
                auto candidate = type();
                expect(")");
                const auto &next = tokens_[current_];
                const auto &first = tokens_[saved].text;
                static const std::unordered_set<std::string> builtin_types{
                    "int",  "float", "str",     "string", "bool",
                    "byte", "void",  "fhandle", "handle", "container"};
                const bool known = builtin_types.contains(first) || find_alias(first) ||
                                   model_types_.contains(first) || first == "unsigned" ||
                                   first == "List" || cast_type_names_.contains(first) ||
                                   first == "class" || first == "type";
                const bool unambiguous = (next.kind == TokenKind::identifier &&
                                          next.text != "and" && next.text != "or") ||
                                         next.kind == TokenKind::integer ||
                                         next.kind == TokenKind::floating ||
                                         next.kind == TokenKind::string ||
                                         next.kind == TokenKind::string_object || next.text == "(";
                if (unambiguous ||
                    (known && (next.text == "+" || next.text == "-" || next.text == "*" ||
                               next.text == "!" || next.text == "++" || next.text == "--" ||
                               next.text == "::")))
                    target = std::move(candidate);
            } catch (const SourceError &) {
            }
            speculative_splits_ = previous_splits;
            if (target) {
                auto conversion = std::make_unique<BinaryExpr>();
                conversion->op = "()";
                conversion->cast_target = std::move(target);
                conversion->left = primary();
                auto dummy = std::make_unique<LiteralExpr>();
                dummy->value = false;
                conversion->right = std::move(dummy);
                result = std::move(conversion);
            } else {
                for (auto entry = saved_closers.rbegin(); entry != saved_closers.rend(); ++entry)
                    tokens_[entry->first] = std::move(entry->second);
                current_ = saved;
                result = expression();
                expect(")");
            }
        } else if (token.kind == TokenKind::identifier) {
            if (token.text == "List" && accept("<")) {
                auto e = std::make_unique<ListExpr>();
                e->element = type();
                expect_list_close();
                expect("(");
                expect(")");
                result = std::move(e);
            } else if (token.text == "handle" && accept("<")) {
                auto e = std::make_unique<HandleExpr>();
                e->element = type();
                expect_list_close();
                expect("(");
                e->value = expression();
                expect(")");
                result = std::move(e);
            } else {
                std::string name = token.text, qualifier;
                while (tokens_[current_].text == "::" &&
                       tokens_[current_ + 1].kind == TokenKind::identifier) {
                    current_ += 2;
                    name += "::" + tokens_[current_ - 1].text;
                }
                std::optional<Type> explicit_model;
                if (name != "std::List" && tokens_[current_].text == "<") {
                    const auto saved = current_;
                    std::vector<std::pair<std::size_t, Token>> saved_closers;
                    auto *previous_splits = speculative_splits_;
                    speculative_splits_ = &saved_closers;
                    try {
                        expect("<");
                        auto argument = type();
                        expect_list_close();
                        if (tokens_[current_].text == "(" || tokens_[current_].text == "::")
                            explicit_model =
                                Type::model(lower_namespace_name(name), std::move(argument));
                        else
                            current_ = saved;
                    } catch (const SourceError &) {
                        current_ = saved;
                    }
                    speculative_splits_ = previous_splits;
                    if (!explicit_model)
                        for (auto entry = saved_closers.rbegin(); entry != saved_closers.rend();
                             ++entry)
                            tokens_[entry->first] = std::move(entry->second);
                }
                if (name == "std::List" && accept("<")) {
                    auto list = std::make_unique<ListExpr>();
                    list->element = type();
                    expect_list_close();
                    expect("(");
                    expect(")");
                    result = std::move(list);
                } else if (accept("$")) {
                    qualifier = std::move(name);
                    name = identifier();
                    while (tokens_[current_].text == "::" &&
                           tokens_[current_ + 1].kind == TokenKind::identifier) {
                        current_ += 2;
                        name += "::" + tokens_[current_ - 1].text;
                    }
                }
                const auto alias = find_alias(name);
                if (!result && accept("(")) {
                    if (alias && alias->is_list()) {
                        auto list = std::make_unique<ListExpr>();
                        list->element = alias->element_type();
                        expect(")");
                        result = std::move(list);
                    } else if (alias && alias->is_handle()) {
                        auto handle = std::make_unique<HandleExpr>();
                        handle->element = alias->element_type();
                        handle->value = expression();
                        expect(")");
                        result = std::move(handle);
                    } else if (qualifier == "member") {
                        auto self = std::make_unique<NameExpr>();
                        self->name = "self";
                        auto e = std::make_unique<MethodCallExpr>();
                        e->receiver = std::move(self);
                        e->name = std::move(name);
                        e->implicit_receiver = true;
                        if (!accept(")")) {
                            do {
                                e->arguments.push_back(expression());
                            } while (accept(","));
                            expect(")");
                        }
                        result = std::move(e);
                    } else {
                        auto e = std::make_unique<CallExpr>();
                        e->model_type = explicit_model;
                        e->name = qualifier.empty() || qualifier == "class"
                                      ? alias_receiver(std::move(name))
                                      : std::move(name);
                        e->qualifier = std::move(qualifier);
                        if (!accept(")")) {
                            do {
                                e->arguments.push_back(expression());
                            } while (accept(","));
                            expect(")");
                        }
                        result = std::move(e);
                    }
                } else if (!result && explicit_model) {
                    auto value = std::make_unique<NameExpr>();
                    value->name = explicit_model->model_name;
                    value->model_type = explicit_model;
                    result = std::move(value);
                } else if (!result && qualifier == "member") {
                    auto self = std::make_unique<NameExpr>();
                    self->name = "self";
                    auto e = std::make_unique<MemberExpr>();
                    e->value = std::move(self);
                    e->name = std::move(name);
                    result = std::move(e);
                } else if (!result) {
                    if ((qualifier.empty() && name.find("::") != std::string::npos) ||
                        qualifier == "class" || qualifier == "enum" || qualifier == "type")
                        name = alias_receiver(std::move(name));
                    if (auto split = name.rfind("::"); split != std::string::npos) {
                        auto receiver = std::make_unique<NameExpr>();
                        receiver->name = name.substr(0, split);
                        receiver->model_type = explicit_model;
                        auto member = std::make_unique<MemberExpr>();
                        member->value = std::move(receiver);
                        member->name = name.substr(split + 2);
                        member->qualifier = std::move(qualifier);
                        member->scope_access = true;
                        result = std::move(member);
                    } else {
                        auto value = std::make_unique<NameExpr>();
                        value->model_type = explicit_model;
                        value->name = std::move(name);
                        value->qualifier = std::move(qualifier);
                        result = std::move(value);
                    }
                }
            }
        } else
            error("expected expression");
    }
    while (true) {
        if (accept("[")) {
            auto index = expression();
            if (accept(":")) {
                auto node = std::make_unique<SliceExpr>();
                node->value = std::move(result);
                node->lower = std::move(index);
                node->upper = expression();
                expect("]");
                result = std::move(node);
            } else {
                expect("]");
                auto node = std::make_unique<IndexExpr>();
                node->value = std::move(result);
                node->index = std::move(index);
                result = std::move(node);
            }
        } else if (tokens_[current_].text == "." || tokens_[current_].text == "::") {
            const bool scoped = accept("::");
            if (!scoped)
                expect(".");
            auto name = identifier();
            if (accept("(")) {
                auto node = std::make_unique<MethodCallExpr>();
                node->receiver = std::move(result);
                node->name = std::move(name);
                node->scope_access = scoped;
                if (!accept(")")) {
                    do {
                        node->arguments.push_back(expression());
                    } while (accept(","));
                    expect(")");
                }
                result = std::move(node);
            } else {
                auto node = std::make_unique<MemberExpr>();
                node->value = std::move(result);
                node->name = std::move(name);
                node->scope_access = scoped;
                result = std::move(node);
            }
        } else
            break;
    }
    if (tokens_[current_].kind == TokenKind::symbol &&
        (tokens_[current_].text == "++" || tokens_[current_].text == "--")) {
        const auto token = tokens_[current_++];
        auto update = std::make_unique<UpdateExpr>();
        update->line = token.line;
        update->column = token.column;
        update->step = true;
        update->postfix = true;
        update->target = std::move(result);
        update->calculation = std::make_unique<BinaryExpr>();
        update->calculation->op = token.text == "++" ? "+" : "-";
        update->calculation->line = token.line;
        update->calculation->column = token.column;
        result = std::move(update);
    }
    if (result && result->line == 0) {
        result->line = start.line;
        result->column = start.column;
    }
    return result;
}

/*
 * Consume binary operators according to their precedence and recursively parse
 * the right operand.
 */
ExprPtr Parser::expression(int minimum) {
    auto left = primary();
    static const std::unordered_map<std::string, int> precedence{
        {"or", 1}, {"and", 1}, {"==", 3}, {"!=", 3}, {"<", 3}, {">", 3}, {"<=", 3},
        {">=", 3}, {"=<", 3},  {"=>", 3}, {"->", 3}, {"&", 4},  {"|", 4}, {"^", 4}, {"<<", 4},
        {">>", 4}, {"+", 7},   {"-", 7},  {"*", 8},  {"/", 8}, {"%", 8}};
    while (true) {
        const auto found = precedence.find(tokens_[current_].text);
        if (found == precedence.end() || found->second < minimum)
            break;
        const auto operation = tokens_[current_++];
        auto right = expression(found->second + 1);
        auto binary = std::make_unique<BinaryExpr>();
        binary->line = operation.line;
        binary->column = operation.column;
        binary->op = operation.text;
        binary->left = std::move(left);
        binary->right = std::move(right);
        left = std::move(binary);
    }
    return left;
}

ExprPtr Parser::init_list() {
    expect("(");
    auto result = std::make_unique<InitListExpr>();
    if (!accept(")")) {
        do {
            result->arguments.push_back(expression());
        } while (accept(","));
        expect(")");
    }
    return result;
}

} // namespace axiom
