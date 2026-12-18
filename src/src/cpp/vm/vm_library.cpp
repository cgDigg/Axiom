/*
 * Module: Loads dynamic modules and invokes external bytecode or C ABI
 * functions with checked argument conversion.
 */

#include "../language/language_internal.hpp"
#include "vm_imports.hpp"

namespace axiom {
using namespace language_detail;

namespace {
/*
 * Load an explicitly requested dependency and associate its identity with the
 * requested alias.
 */
/*
 * Resolve a deferred function using its declared signature and dispatch
 * through the loaded library.
 */
/*
 * Convert checked VM arguments to supported C ABI representations and invoke
 * the resolved function.
 */
template <class T> T c_argument(const Value &value);

template <> std::int64_t c_argument<std::int64_t>(const Value &value) {
    return std::get<std::int64_t>(value);
}

template <> std::uint8_t c_argument<std::uint8_t>(const Value &value) {
    auto raw = std::get<std::int64_t>(value);
    if (raw < 0 || raw > 255)
        throw SourceError("C extension byte argument is out of range");
    return static_cast<std::uint8_t>(raw);
}

template <> double c_argument<double>(const Value &value) {
    return number(value);
}

template <> bool c_argument<bool>(const Value &value) {
    return std::get<bool>(value);
}

template <> const char *c_argument<const char *>(const Value &value) {
    return std::get<std::string>(value).c_str();
}

template <class R> Value c_result(R result) {
    if constexpr (std::is_same_v<R, std::uint8_t>)
        return static_cast<std::int64_t>(result);
    else if constexpr (std::is_same_v<R, const char *>) {
        if (!result)
            throw SourceError("C extension returned a null string");
        return std::string(result);
    } else
        return Value{result};
}

template <class R> struct CCallResult {
    bool crashed{};
    R value{};
};

template <> struct CCallResult<void> {
    bool crashed{};
};
#ifndef _WIN32
thread_local sigjmp_buf c_ffi_jump;

void c_ffi_signal_handler(int) {
    siglongjmp(c_ffi_jump, 1);
}
#endif
template <class R, class... Args> CCallResult<R> guarded_c_call(void *pointer, Args... arguments) {
    auto function = reinterpret_cast<R (*)(Args...)>(pointer);
    CCallResult<R> result;
#if defined(_WIN32) && defined(_MSC_VER)
    __try {
        if constexpr (std::is_void_v<R>)
            function(arguments...);
        else
            result.value = function(arguments...);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        result.crashed = true;
    }
#else
    struct sigaction action{}, old_segv{}, old_bus{}, old_ill{}, old_fpe{};
    action.sa_handler = c_ffi_signal_handler;
    sigemptyset(&action.sa_mask);
    sigaction(SIGSEGV, &action, &old_segv);
    sigaction(SIGBUS, &action, &old_bus);
    sigaction(SIGILL, &action, &old_ill);
    sigaction(SIGFPE, &action, &old_fpe);
    if (sigsetjmp(c_ffi_jump, 1) == 0) {
        if constexpr (std::is_void_v<R>)
            function(arguments...);
        else
            result.value = function(arguments...);
    } else
        result.crashed = true;
    sigaction(SIGSEGV, &old_segv, nullptr);
    sigaction(SIGBUS, &old_bus, nullptr);
    sigaction(SIGILL, &old_ill, nullptr);
    sigaction(SIGFPE, &old_fpe, nullptr);
#endif
    return result;
}

template <class R, class... Args, std::size_t... I>
Value call_c_pointer(void *pointer, const std::vector<Value> &values, std::index_sequence<I...>) {
    auto result = guarded_c_call<R, Args...>(pointer, c_argument<Args>(values[I])...);
    if (result.crashed)
        throw SourceError("C extension crashed during FFI call");
    if constexpr (std::is_void_v<R>)
        return std::monostate{};
    else
        return c_result(result.value);
}

template <class R, class... Args>
Value select_c_arguments(void *pointer, const std::vector<Value> &values,
                         const std::string &codes) {
    if constexpr (sizeof...(Args) >= 4) {
        if (sizeof...(Args) != values.size())
            throw SourceError("C extensions support at most four parameters");
        return call_c_pointer<R, Args...>(pointer, values, std::index_sequence_for<Args...>{});
    } else {
        if (sizeof...(Args) == values.size())
            return call_c_pointer<R, Args...>(pointer, values, std::index_sequence_for<Args...>{});
        switch (codes.at(sizeof...(Args))) {
        case 'i':
            return select_c_arguments<R, Args..., std::int64_t>(pointer, values, codes);
        case 'y':
            return select_c_arguments<R, Args..., std::uint8_t>(pointer, values, codes);
        case 'f':
            return select_c_arguments<R, Args..., double>(pointer, values, codes);
        case 'b':
            return select_c_arguments<R, Args..., bool>(pointer, values, codes);
        case 's':
            return select_c_arguments<R, Args..., const char *>(pointer, values, codes);
        default:
            throw SourceError("unsupported C extension parameter type code");
        }
    }
}
} // namespace
void VirtualMachine::load_dynamic(const std::string &path, const std::string &requested_alias) {
    if (path.empty() || path.find('\0') != std::string::npos)
        throw SourceError("import() requires a non-empty library path without NUL bytes");
    auto resolved = detail::resolve_library_dependency(library_directory_, path);
    const auto absolute = std::filesystem::weakly_canonical(resolved);
    std::string alias = requested_alias;
    if (alias.empty()) {
        alias = absolute.stem().string();
        if ((absolute.extension() == ".so" || absolute.extension() == ".dylib") &&
            alias.starts_with("lib"))
            alias.erase(0, 3);
    }
    if (!detail::valid_dynamic_alias(alias))
        throw SourceError("import() alias must be an identifier");
    if (const auto found = dynamic_imports_->aliases.find(alias);
        found != dynamic_imports_->aliases.end()) {
        if (found->second->path != absolute)
            throw SourceError("dynamic import alias is already bound to another library: " + alias);
        return;
    }
    if (!std::filesystem::is_regular_file(absolute))
        throw SourceError("dynamic library not found: " + absolute.string());
    auto library = std::make_unique<DynamicImports::Library>();
    library->path = absolute;
    const auto extension = absolute.extension().string();
    if (extension == ".axbin") {
        auto symbols = absolute;
        symbols.replace_extension(".symbol");
        std::ifstream input(symbols, std::ios::binary);
        if (!input)
            throw SourceError("dynamic AXBIN library requires an export .symbol file: " +
                              symbols.string());
        for (std::string line; std::getline(input, line);) {
            std::istringstream fields(line);
            std::string name, kind, symbol;
            if (std::getline(fields, name, '|') && std::getline(fields, kind, '|') &&
                std::getline(fields, symbol, '|') && kind == "function")
                library->exports.insert(detail::decode_symbol_field(std::move(symbol)));
        }
        library->machine = std::make_unique<VirtualMachine>(
            bytecode::read_file(absolute), absolute.parent_path(), process_arguments_);
        library->machine->owned_dynamic_imports_.reset();
        library->machine->dynamic_imports_ = dynamic_imports_;
    } else if (extension == ".dll" || extension == ".so" || extension == ".dylib") {
#ifdef _WIN32
        library->native = LoadLibraryW(absolute.c_str());
#else
        library->native = dlopen(absolute.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
        if (!library->native)
            throw SourceError("cannot load dynamic library: " + absolute.string());
    } else {
        throw SourceError("import() requires an .axbin, .dll, .so or .dylib library");
    }
    dynamic_imports_->aliases.emplace(alias, std::move(library));
}

Value VirtualMachine::execute_dynamic(std::uint32_t index, const std::vector<Value> &args) {
    const auto spec = detail::parse_dynamic_import(dynamic_functions_.at(index));
    if (!dynamic_imports_->aliases.contains(spec.alias))
        load_dynamic(spec.path, spec.alias);
    auto &library = *dynamic_imports_->aliases.at(spec.alias);
    const auto &declaration = program_.functions.at(index);
    if (library.native)
        return execute_c(declaration, args, library.native, library.path.string());
    const auto marker = declaration.symbol.rfind("_F" + declaration.name);
    if (marker == std::string::npos)
        throw SourceError("invalid dynamic function signature: " + declaration.symbol);
    const auto symbol = declaration.symbol.substr(marker);
    if (!library.exports.contains(symbol))
        throw SourceError("dynamic library has no matching exported signature: " + symbol);
    std::optional<std::uint32_t> selected;
    const auto &functions = library.machine->program_.functions;
    for (std::uint32_t candidate = 0; candidate < functions.size(); ++candidate) {
        const auto &function = functions[candidate];
        if (function.symbol == symbol && function.parameter_count == declaration.parameter_count &&
            function.return_type == declaration.return_type &&
            (function.flags & external_flag) == 0) {
            if (selected)
                throw SourceError("ambiguous dynamic library signature: " + symbol);
            selected = candidate;
        }
    }
    if (!selected)
        throw SourceError("dynamic library has no matching function: " + symbol);
    library.machine->hooks_.debug_frame = hooks_.debug_frame;
    library.machine->hooks_.instruction = hooks_.instruction;
    library.machine->hooks_.fault = hooks_.fault;
    library.machine->hooks_.instruction_result = hooks_.instruction_result;
    library.machine->hooks_.external_call = hooks_.external_call;
    return library.machine->execute(*selected, args);
}

Value VirtualMachine::execute_c(const bytecode::Function &function, const std::vector<Value> &args,
                                void *library, std::string_view origin) {
    auto dependency = function.flags & 0x1fffffffu;
    if (!library) {
        if (dependency >= c_libraries_.size() || !c_libraries_[dependency])
            throw SourceError("C extension library is not loaded: " + function.name);
        library = c_libraries_[dependency];
    }
    if (hooks_.external_call) {
        if (origin.empty() && dependency < program_.dependencies.size())
            origin = program_.dependencies[dependency];
        hooks_.external_call(program_, origin, function, args, nullptr);
    }
    auto marker = function.symbol.rfind("_F" + function.name);
    if (marker == std::string::npos)
        throw SourceError("invalid C extension symbol: " + function.symbol);
    auto external_symbol = function.symbol.substr(marker);
    void *pointer{};
#ifdef _WIN32
    pointer = reinterpret_cast<void *>(
        GetProcAddress(static_cast<HMODULE>(library), external_symbol.c_str()));
#else
    pointer = dlsym(library, external_symbol.c_str());
#endif
    if (!pointer)
        throw SourceError("C extension shorthand symbol is not exported: " + external_symbol);
    auto codes = function.symbol.substr(marker + 2 + function.name.size());
    if (codes.size() < args.size() + 1)
        throw SourceError("invalid C extension signature: " + function.symbol);
    codes.resize(args.size());
    const auto invoke = [&]() -> Value {
        switch (static_cast<TypeKind>(function.return_type)) {
        case TypeKind::integer:
            return select_c_arguments<std::int64_t>(pointer, args, codes);
        case TypeKind::byte:
            return select_c_arguments<std::uint8_t>(pointer, args, codes);
        case TypeKind::floating:
            return select_c_arguments<double>(pointer, args, codes);
        case TypeKind::boolean:
            return select_c_arguments<bool>(pointer, args, codes);
        case TypeKind::string:
            return select_c_arguments<const char *>(pointer, args, codes);
        case TypeKind::void_type:
            return select_c_arguments<void>(pointer, args, codes);
        default:
            throw SourceError("unsupported C extension return type: " + function.name);
        }
    };
    auto result = invoke();
    if (hooks_.external_call)
        hooks_.external_call(program_, origin, function, args, &result);
    return result;
}

} // namespace axiom
