/*
 * Module: Public language syntax, semantic types, AST ownership and VM
 * interfaces.
 */

#pragma once
#include "axiom/bytecode.hpp"
#include <memory>
#include <filesystem>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <functional>
#include <deque>
#include <utility>

namespace axiom {
struct ObjectValue;

/*
 * Carries source location and runtime exception context through compiler and
 * VM boundaries.
 */
struct SourceError final : std::runtime_error {
    explicit SourceError(std::string message)
        : runtime_error(message), message_(std::move(message)) {
    }

    SourceError(std::string message, std::uint32_t line, std::uint32_t column)
        : runtime_error(std::to_string(line) + ":" + std::to_string(column) + ": " + message),
          message_(std::move(message)), line_(line), column_(column) {
    }

    [[nodiscard]] bool has_location() const noexcept {
        return line_ != 0;
    }

    [[nodiscard]] const std::string &message() const noexcept {
        return message_;
    }

    [[nodiscard]] std::uint32_t line() const noexcept {
        return line_;
    }

    [[nodiscard]] std::uint32_t column() const noexcept {
        return column_;
    }

    SourceError(std::string message, std::uint32_t line, std::uint32_t column,
                std::shared_ptr<ObjectValue> object,
                std::optional<std::string> original_message = std::nullopt)
        : runtime_error(line ? std::to_string(line) + ":" + std::to_string(column) + ": " + message
                             : message),
          message_(std::move(message)), line_(line), column_(column), object_(std::move(object)),
          original_message_(std::move(original_message)) {
    }

    [[nodiscard]] const std::shared_ptr<ObjectValue> &object() const noexcept {
        return object_;
    }

    [[nodiscard]] const std::string &original_message() const noexcept {
        return original_message_ ? *original_message_ : message_;
    }

    [[nodiscard]] bool mark_debug_reported() const noexcept {
        return !std::exchange(debug_reported_, true);
    }

  private:
    std::string message_;
    std::uint32_t line_{}, column_{};
    std::shared_ptr<ObjectValue> object_;
    std::optional<std::string> original_message_;
    mutable bool debug_reported_{};
};
enum class TokenKind {
    identifier,
    integer,
    floating,
    string,
    string_object,
    symbol,
    end
};

/*
 * A lexical token retains decoded spelling and originating source location.
 */
struct Token {
    TokenKind kind{};
    std::string text;
    std::uint32_t line{}, column{};
    std::uint64_t integer_value{};
};

/*
 * Stores a parsed annotation and its arguments until semantic validation.
 */
struct Annotation {
    std::string name;
    std::uint32_t line{}, column{};
    std::string argument{};
};

class Lexer {
  public:
    explicit Lexer(std::string_view source);
    [[nodiscard]] std::vector<Token> scan();

  private:
    std::string_view source_;
    std::size_t position_{};
    std::uint32_t line_{1}, column_{1};
};

enum class TypeKind : std::uint8_t {
    integer,
    floating,
    boolean,
    string,
    byte,
    custom,
    array,
    void_type,
    list,
    generic,
    handle,
    container,
    fhandle,
    nullable
};

/*
 * Structural type descriptor shared by syntax checking, mangling and lowering.
 * Compound types retain the information required to reconstruct their element
 * types.
 */
struct Type {
    TypeKind kind{TypeKind::void_type};
    std::string name;
    /*
     * Fixed array length when present; omitted length represents the unsized
     * form.
     */
    std::optional<std::uint32_t> length;
    std::string qualifier{};
    /*
     * Optional restriction set carried by generic and container types.
     */
    std::vector<std::string> allowed_types{};
    /*
     * Complete structural signature of a function-handle or model type.
     */
    std::vector<Type> signature{};
    /*
     * Name of the class template from which a concrete model type was
     * instantiated.
     */
    std::string model_name{};
    [[nodiscard]] static Type model(std::string name, Type argument);
    [[nodiscard]] static Type function_handle(std::vector<Type> signature);

    [[nodiscard]] bool is_fhandle() const noexcept {
        return kind == TypeKind::fhandle;
    }

    static const Type integer, floating, boolean, string, byte, void_type;
    static const Type unsigned_integer, unsigned_floating;

    [[nodiscard]] bool is_unsigned_numeric() const noexcept {
        return *this == unsigned_integer || *this == unsigned_floating;
    }

    [[nodiscard]] static Type custom(std::string name);
    [[nodiscard]] static Type array(Type element,
                                    std::optional<std::uint32_t> length = std::nullopt);
    [[nodiscard]] static Type list(Type element);
    [[nodiscard]] static Type generic(std::vector<std::string> allowed = {});
    [[nodiscard]] static Type handle(Type element);
    [[nodiscard]] static Type container(std::vector<std::string> allowed = {});
    [[nodiscard]] static Type nullable(Type element);

    [[nodiscard]] bool is_nullable() const noexcept {
        return kind == TypeKind::nullable;
    }

    [[nodiscard]] bool is_array() const noexcept {
        return kind == TypeKind::array || kind == TypeKind::list;
    }

    [[nodiscard]] bool is_list() const noexcept {
        return kind == TypeKind::list;
    }

    [[nodiscard]] bool is_custom() const noexcept {
        return kind == TypeKind::custom;
    }

    [[nodiscard]] bool is_generic() const noexcept {
        return kind == TypeKind::generic;
    }

    [[nodiscard]] bool is_handle() const noexcept {
        return kind == TypeKind::handle;
    }

    [[nodiscard]] bool is_container() const noexcept {
        return kind == TypeKind::container;
    }

    [[nodiscard]] Type element_type() const;
    [[nodiscard]] std::string display() const;

    explicit operator std::uint32_t() const noexcept {
        return static_cast<std::uint32_t>(kind);
    }

    [[nodiscard]] bool operator==(const Type &) const noexcept;
};

[[nodiscard]] std::string type_code(const Type &type);
[[nodiscard]] std::string function_symbol(std::string_view name,
                                          const std::vector<Type> &parameters, const Type &result,
                                          std::string_view owner = {}, bool non_type_owner = false);
struct FunctionAst;
void restore_native_function_symbols(bytecode::Program &program);
[[nodiscard]] std::string ast_function_symbol(const FunctionAst &function);
[[nodiscard]] std::string space_symbol(std::string_view name);
// Separates the space part from the function part of a mangled symbol. It must
// stay a valid identifier fragment on every target: '@' is rejected by ELF
// linkers (read as a symbol version) and by the MSVC linker.
inline constexpr std::string_view symbol_separator{"____"};

/*
 * Base of the owned expression tree. Semantic checking annotates expressions
 * before the compiler reads them.
 */
struct Expr {
    virtual ~Expr() = default;
    Type inferred{Type::void_type};
    std::uint32_t line{}, column{};
    std::optional<Type> model_type;
    std::string using_hint;
};

using ExprPtr = std::unique_ptr<Expr>;

struct LiteralExpr : Expr {
    std::string wide_integer_spelling;
    bytecode::Constant value;
    bool object_string{};
};

struct NullExpr : Expr {
    std::optional<Type> explicit_type;
    std::string resolved_symbol, resolved_origin;
    bool builtin_default{};
};

struct NoneExpr : Expr {};

// Checked reads never change the declared type of the original expression.
struct NullableReadExpr : Expr {
    ExprPtr value;
    bool presence{};
};

/*
 * Reference whose resolved symbol and origin identify its binding after name
 * lookup.
 */
struct NameExpr : Expr {
    std::string name, qualifier, resolved_origin, resolved_symbol;
    bool global{}, function_address{};
    std::uint32_t global_index{};
};

struct BinaryExpr : Expr {
    std::string op, resolved_symbol;
    std::optional<Type> cast_target;
    ExprPtr left, right;
    bool overloaded{}, receiver_right{};
    bool nullable_equality{}, none_test{};
};

struct UpdateExpr : Expr {
    ExprPtr target;
    std::unique_ptr<BinaryExpr> calculation;
    bool postfix{}, step{};
};

/*
 * Direct function call whose resolved signature is retained after overload
 * selection.
 */
struct CallExpr : Expr {
    std::string name, qualifier;
    std::vector<ExprPtr> arguments;
    bool constructs_space{};
    std::uint32_t member_count{};
    std::string resolved_symbol, resolved_origin;
};

/*
 * Call with an explicit receiver and independently owned arguments.
 */
struct MethodCallExpr : Expr {
    ExprPtr receiver;
    std::string name;
    std::vector<ExprPtr> arguments;
    std::string resolved_symbol;
    bool static_call{}, scope_access{}, implicit_receiver{};
};

struct InitListExpr : Expr {
    std::vector<ExprPtr> arguments;
    std::string space_name, resolved_symbol;
    std::uint32_t member_count{};
};

struct ArrayLiteralExpr : Expr {
    bool list_literal{};
    std::vector<ExprPtr> values;
};

struct ListExpr : Expr {
    Type element;
};

struct HandleExpr : Expr {
    Type element;
    ExprPtr value;
};

struct DerefExpr : Expr {
    ExprPtr value;
};

struct IndexExpr : Expr {
    ExprPtr value, index;
    std::string resolved_symbol;
    bool overloaded{};
};

struct SliceExpr : Expr {
    ExprPtr value, lower, upper;
};

struct SizeExpr : Expr {
    ExprPtr value;
};

struct MemberExpr : Expr {
    ExprPtr value;
    std::string name, qualifier;
    std::uint32_t member_index{};
    bool static_member{}, scope_access{}, container_type{}, caught_message{};
};

/*
 * Base of the statement tree with source position for diagnostics and debugger
 * mappings.
 */
struct Statement {
    virtual ~Statement() = default;
    std::uint32_t line{}, column{};
    std::vector<Annotation> annotations;
};

using StmtPtr = std::unique_ptr<Statement>;

struct VariableStmt : Statement {
    std::string name;
    Type type;
    bool constant{}, managed{};
    ExprPtr initializer;
};

struct FreeStmt : Statement {
    std::string name, qualifier;
};

struct AssignStmt : Statement {
    ExprPtr target, value;
};

struct ReturnStmt : Statement {
    ExprPtr value;
};

struct ExprStmt : Statement {
    ExprPtr value;
};

struct AsmStmt : Statement {
    std::string source;
    std::vector<std::string> referenced_locals;
    std::vector<std::string> boolean_locals;
};

struct IfStmt : Statement {
    ExprPtr condition;
    std::vector<StmtPtr> then_body, else_body;
};

struct CompIfStmt : Statement {
    ExprPtr condition;
    std::vector<StmtPtr> then_body, else_body;
    bool selected{}, resolved{};
};

struct WhileStmt : Statement {
    ExprPtr condition;
    std::vector<StmtPtr> body;
};

struct LoopStmt : Statement {
    std::vector<StmtPtr> body;
};

struct BreakStmt : Statement {};

struct PassStmt : Statement {};

struct ContinueStmt : Statement {};

struct SwitchCase {
    ExprPtr value;
    std::vector<StmtPtr> body;
};

struct SwitchStmt : Statement {
    ExprPtr value;
    std::vector<SwitchCase> cases;
    std::vector<StmtPtr> default_body;
    // Resolved "==" operator when the switch value type overloads equality, so
    // cases compare with the same semantics as an explicit == expression.
    std::string equality_symbol;
};

struct CatchClause {
    std::optional<Type> error_type;
    std::vector<StmtPtr> body;
    std::uint32_t line{}, column{};
};

struct TryStmt : Statement {
    std::vector<StmtPtr> body;
    std::vector<CatchClause> catches;
};

struct ThrowStmt : Statement {
    ExprPtr value;
};

struct Parameter {
    std::string name;
    Type type;
    std::uint32_t line{}, column{};
};
enum class Visibility : std::uint8_t {
    public_access,
    private_access,
    static_access,
    override_access
};
enum class FriendKind : std::uint8_t {
    function,
    class_type,
    method
};

struct FriendAst {
    FriendKind kind{FriendKind::function};
    std::string target;
    std::string member;
    std::uint32_t line{}, column{};
};

/*
 * Function declaration and its owned body. Resolved metadata distinguishes
 * imported declarations, native implementations and concrete generic
 * instances.
 */
struct UsingAst {
    std::string target, scope, origin;
    std::uint32_t line{}, column{};
};

struct FunctionAst {
    std::vector<UsingAst> using_directives;
    std::vector<Annotation> annotations;
    std::string name;
    Type result;
    // Source-level conversion target; the canonical ABI name remains ().
    std::optional<Type> conversion_target;
    std::vector<Parameter> parameters;
    std::vector<StmtPtr> body;
    std::string owner;
    std::string native_name, external_library, external_symbol, namespace_name, origin, source_path;
    /*
     * Concrete generic argument retained by an instantiated function
     * declaration.
     */
    std::optional<Type> generic_binding;
    /*
     * Position of an explicit self operand in a method operator declaration.
     */
    std::optional<std::uint32_t> self_parameter_index;
    bool non_type_owner{}, c_external{}, generic_template{}, operator_result{};
    bool inline_function{}, const_function{};
    std::string model_parameter;
    Visibility visibility{Visibility::public_access};
    std::uint32_t line{}, column{};
};

struct SpaceMember {
    std::string name;
    Type type;
    Visibility visibility{Visibility::private_access};
    bool constant{};
    ExprPtr initializer;
    std::uint32_t line{}, column{};
};

/*
 * Class or namespace contract, including inheritance, members and access
 * metadata.
 */
struct SpaceAst {
    std::vector<Annotation> annotations;
    std::string namespace_name, origin, source_path;
    std::string name;
    std::string base_name;
    Visibility visibility{Visibility::public_access};
    bool non_type{};
    bool enumeration{};
    bool unsigned_class{};
    std::string model_parameter;
    /*
     * Type identifying the model instantiation represented by this concrete
     * class.
     */
    std::optional<Type> model_base;
    bool list_template{};
    bool dynamic_interface{};
    std::uint32_t line{}, column{};
    std::vector<FriendAst> friends;
    std::vector<SpaceMember> members;
    std::vector<FunctionAst> methods;
};

struct GlobalAst {
    std::string name, namespace_name, origin;
    Type type;
    bool constant{};
    ExprPtr initializer;
    std::uint32_t line{}, column{}, slot{};
};
enum class ImportSource : std::uint8_t {
    automatic,
    local,
    standard,
    file
};

struct ImportAst {
    std::string name;
    ImportSource source{ImportSource::automatic};
    std::string dynamic_path;
};

struct SourceWarning {
    std::string message, path;
    std::uint32_t line{}, column{};
};

struct TypeAlias {
    std::string name;
    Type type;
    std::uint32_t line{}, column{};
    std::string origin{};
};

/*
 * Translation unit after parsing and import expansion. Owns source
 * declarations and tracks dependency visibility.
 */
struct ModuleAst {
    /*
     * Maps each source origin to its direct imports. The semantic checker uses
     * this boundary for name visibility.
     */
    std::unordered_map<std::string, std::unordered_set<std::string>> direct_imports;
    bool restrict_imports{}, using_resolved{};
    std::vector<UsingAst> using_directives;
    std::vector<std::pair<std::string, std::string>> namespaces;
    bool exported{};
    std::vector<ImportAst> imports;
    std::vector<GlobalAst> globals;
    std::vector<FunctionAst> functions;
    std::deque<SpaceAst> spaces;
    std::deque<SpaceAst> models;
    std::vector<SourceWarning> warnings{};
    std::vector<TypeAlias> aliases;
};

class Parser {
  public:
    explicit Parser(std::vector<Token> tokens, const std::vector<TypeAlias> &aliases = {});
    [[nodiscard]] ModuleAst parse();
    [[nodiscard]] ModuleAst parse_interface(const std::string &library_name);

  private:
    std::vector<Token> tokens_;
    std::vector<StmtPtr> pending_declarations_;
    std::vector<Token> declaration_names();
    std::vector<ExprPtr> declaration_initializers(std::size_t count);
    /*
     * Journal of token changes during speculative parsing, allowing combined
     * closing operators to be restored on failure.
     */
    std::vector<std::pair<std::size_t, Token>> *speculative_splits_{};
    std::size_t current_{};
    std::unordered_map<std::string, Type> aliases_;
    std::unordered_map<std::string, bool> cast_type_names_;
    std::string namespace_prefix_;
    std::unordered_map<std::string, Type> model_types_;
    std::string model_parameter();
    [[nodiscard]] std::optional<Type> find_alias(std::string_view name) const;
    [[nodiscard]] std::string alias_receiver(std::string name) const;
    bool accept(std::string_view);
    const Token &expect(std::string_view);
    std::string identifier();
    std::string qualified_identifier();
    void expect_list_close();
    std::vector<Annotation> annotations();
    Type type();
    FunctionAst function(bool declaration = false, bool class_member = false);
    FunctionAst dynamic_function(const std::string &owner, const std::string &dependency);
    std::vector<StmtPtr> block(std::vector<UsingAst> *directives = nullptr);
    UsingAst using_directive();
    StmtPtr statement();
    SpaceAst space(Visibility visibility = Visibility::public_access,
                   std::string model_parameter = {}, bool allow_bodyless = false);
    SpaceAst enumeration();
    Visibility visibility();
    ExprPtr expression(int minimum = 0);
    ExprPtr primary();
    ExprPtr init_list();
    [[noreturn]] void error(std::string_view) const;
};

class TypeChecker {
  public:
    void check(ModuleAst &module, bool require_main = true);
};

class Optimizer {
  public:
    void optimize(ModuleAst &module);
};

class Compiler {
  public:
    [[nodiscard]] bytecode::Program compile(ModuleAst &module, bool executable = true);
};
struct ArrayValue;
struct ObjectValue;

struct FunctionValue {
    std::uint32_t index{};
    auto operator==(const FunctionValue &) const -> bool = default;
};

using Value =
    std::variant<std::monostate, bool, std::int64_t, double, std::string,
                 std::shared_ptr<ArrayValue>, std::shared_ptr<ObjectValue>, FunctionValue, std::uint64_t>;

/*
 * Shared runtime sequence storage used by array values.
 */
struct ArrayValue {
    std::vector<Value> elements;
};

/*
 * Shared runtime aggregate whose type name and member ordering identify its
 * class layout.
 */
struct ObjectValue {
    std::string type_name;
    std::string native_state;
    std::vector<Value> members;
    std::vector<std::string> base_types;
};

/*
 * Executes a complete bytecode program and owns execution state and loaded
 * dependencies. Hooks permit debugger and adaptive JIT integration.
 */
class VirtualMachine {
  public:
    explicit VirtualMachine(bytecode::Program program,
                            std::vector<std::string> process_arguments = {});
    VirtualMachine(bytecode::Program program, const std::filesystem::path &library_directory,
                   std::vector<std::string> process_arguments = {});
    ~VirtualMachine();
    VirtualMachine(const VirtualMachine &) = delete;
    VirtualMachine &operator=(const VirtualMachine &) = delete;
    [[nodiscard]] Value call(std::string_view function, const std::vector<Value> &arguments = {});

    /*
     * Optional callbacks expose frame lifetimes, control-flow observations and
     * checked instruction state to the execution engine and debugger.
     */
    struct ExecutionHooks {
        std::function<void(std::uint32_t, bool)> frame;
        std::function<void(std::uint32_t, std::uint32_t &, std::vector<Value> &,
                           std::vector<Value> &)>
            region;
        std::function<void(std::uint32_t, std::uint32_t, bool)> branch;
        std::function<void(const bytecode::Program &, std::uint32_t, bool)> debug_frame;
        std::function<std::optional<bytecode::Instruction>(const bytecode::Program &, std::uint32_t,
                                                           std::uint32_t, std::vector<Value> &,
                                                           std::vector<Value> &)>
            instruction;
        std::function<void(const std::exception &)> fault;
        std::function<void(const bytecode::Instruction &, std::uint32_t, const std::vector<Value> &,
                           const std::vector<Value> &, const Value *, const std::exception *)>
            instruction_result;
        std::function<void(const bytecode::Program &, std::string_view,
                           const bytecode::Function &, const std::vector<Value> &,
                           const Value *)> external_call{};
    };

    void set_execution_hooks(ExecutionHooks hooks) {
        hooks_ = std::move(hooks);
    }

  private:
    bytecode::Program program_;
    using HeapNode = std::variant<std::weak_ptr<ArrayValue>, std::weak_ptr<ObjectValue>>;
    /*
     * Weak references record managed objects for cycle detection without
     * keeping them alive.
     */
    std::vector<HeapNode> heap_nodes_;
    std::size_t allocations_since_collection_{};
    void collect_cycles();
    template <class T> std::shared_ptr<T> allocate_value();
    /*
     * Shared storage for program globals and static members, indexed by
     * emitted bytecode.
     */
    std::vector<Value> statics_;
    std::vector<void *> c_libraries_;
    struct DynamicImports;
    /*
     * Owns dependency state when this VM is responsible for it. Other VM
     * instances can share the state through dynamic_imports_.
     */
    std::unique_ptr<DynamicImports> owned_dynamic_imports_;
    DynamicImports *dynamic_imports_{};
    std::filesystem::path library_directory_;
    /*
     * Associates deferred function indices with their library lookup metadata.
     */
    std::unordered_map<std::uint32_t, std::string> dynamic_functions_;
    std::vector<std::string> process_arguments_;
    [[nodiscard]] Value execute(std::uint32_t function, const std::vector<Value> &arguments);
    [[nodiscard]] Value execute_native(std::uint32_t id, const std::vector<Value> &arguments);
    [[nodiscard]] Value execute_c(const bytecode::Function &function,
                                  const std::vector<Value> &arguments, void *library = nullptr,
                                  std::string_view origin = {});
    void load_dynamic(const std::string &path, const std::string &alias);
    [[nodiscard]] Value execute_dynamic(std::uint32_t function,
                                        const std::vector<Value> &arguments);
    ExecutionHooks hooks_;
};

[[nodiscard]] bytecode::Program compile_source(std::string_view source,
                                               std::vector<SourceWarning> *warnings = nullptr);
[[nodiscard]] std::string format_source_diagnostic(std::string_view source,
                                                   const SourceError &error,
                                                   std::string_view path = {});
enum class ImportPriority {
    default_order,
    source,
    header,
    c_header,
    symbol
};

// Compile an in-memory root at a virtual path; relative imports use its directory.
// The root file is never read or written.
[[nodiscard]] bytecode::Program
compile_source_at(std::string_view source, const std::filesystem::path &source_path,
                  const std::vector<std::filesystem::path> &library_paths = {},
                  std::vector<SourceWarning> *warnings = nullptr,
                  const std::function<void(const ModuleAst &)> &inspect = {});

[[nodiscard]] bytecode::Program
compile_file(const std::filesystem::path &source,
             const std::vector<std::filesystem::path> &library_paths = {},
             std::vector<SourceWarning> *warnings = nullptr,
             ImportPriority priority = ImportPriority::default_order);

[[nodiscard]] bytecode::Program
compile_file(const std::filesystem::path &source,
             const std::vector<std::filesystem::path> &library_paths,
             std::vector<SourceWarning> *warnings, ImportPriority priority, bool lto);

struct LibraryArtifacts {
    bytecode::Program program;
    std::string symbols;
};

[[nodiscard]] LibraryArtifacts
compile_library_file(const std::filesystem::path &source,
                     const std::vector<std::filesystem::path> &library_paths = {},
                     std::vector<SourceWarning> *warnings = nullptr,
                     ImportPriority priority = ImportPriority::default_order);
[[nodiscard]] LibraryArtifacts
compile_library_file(const std::filesystem::path &source,
                     const std::vector<std::filesystem::path> &library_paths,
                     std::vector<SourceWarning> *warnings, ImportPriority priority, bool lto);
[[nodiscard]] std::string format_source_warning(std::string_view source,
                                                const SourceWarning &warning,
                                                std::string_view path = {});
// Loads, links, checks and optimizes a source module for non-bytecode backends.
[[nodiscard]] ModuleAst
load_aot_module_file(const std::filesystem::path &source,
                     const std::vector<std::filesystem::path> &library_paths = {});
// Validate an assembly export against the language signature and emit one .symbol record.
[[nodiscard]] std::string assembly_function_symbol(const bytecode::Function &function,
                                                   const std::vector<std::string> &signature);
} // namespace axiom
