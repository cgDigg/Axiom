/*
 * Module: Initializes VM program state, manages owned values and garbage
 * collection, and exposes named function calls.
 */

#include "../language/language_internal.hpp"
#include "vm_imports.hpp"

namespace axiom {
using namespace language_detail;

VirtualMachine::VirtualMachine(bytecode::Program p, std::vector<std::string> process_arguments)
    : program_(std::move(p)), process_arguments_(std::move(process_arguments)) {
}

VirtualMachine::VirtualMachine(bytecode::Program p, const std::filesystem::path &library_directory,
                               std::vector<std::string> process_arguments)
    : program_(std::move(p)), owned_dynamic_imports_(std::make_unique<DynamicImports>()),
      dynamic_imports_(owned_dynamic_imports_.get()),
      library_directory_(library_directory.empty() ? std::filesystem::current_path()
                                                   : std::filesystem::absolute(library_directory)),
      process_arguments_(std::move(process_arguments)) {
    auto static_count = [](const bytecode::Program &program) {
        std::uint32_t count{};
        for (const auto &instruction : program.code)
            if (instruction.opcode == bytecode::OpCode::load_static ||
                instruction.opcode == bytecode::OpCode::store_static)
                count = std::max(count, instruction.a + 1);
        return count;
    };

    struct BinaryLibrary {
        std::string file;
        std::filesystem::path directory;
        bytecode::Program program;
        std::vector<std::uint32_t> native_dependencies;
    };

    struct NativeLibraries {
        std::vector<void *> handles;

        ~NativeLibraries() {
            for (auto handle : handles) {
#ifdef _WIN32
                FreeLibrary(static_cast<HMODULE>(handle));
#else
                dlclose(handle);
#endif
            }
        }
    } native_libraries;

    std::unordered_map<std::string, std::uint32_t> native_paths;
    auto load_native = [&](const std::filesystem::path &path) {
        const auto absolute = std::filesystem::weakly_canonical(path);
        const auto key = absolute.generic_string();
        if (const auto found = native_paths.find(key); found != native_paths.end()) {
            return found->second;
        }
#ifdef _WIN32
        auto handle = LoadLibraryW(absolute.c_str());
        if (!handle) {
            throw SourceError("cannot load C extension DLL: " + absolute.string());
        }
#else
        auto handle = dlopen(absolute.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!handle) {
            const auto *error = dlerror();
            throw SourceError("cannot load C extension shared object: " +
                              (error ? std::string(error) : absolute.string()));
        }
#endif
        const auto index = static_cast<std::uint32_t>(native_libraries.handles.size());
        native_libraries.handles.push_back(handle);
        native_paths.emplace(key, index);
        return index;
    };
    auto is_native = [](const std::filesystem::path &path) {
        auto extension = path.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char value) {
                           return static_cast<char>(std::tolower(value));
                       });
        return extension == ".dll" || extension == ".so" || extension == ".dylib";
    };
    std::unordered_map<std::string, int> states;
    std::vector<BinaryLibrary> libraries;
    std::function<void(const std::filesystem::path &)> load =
        [&](const std::filesystem::path &path) {
            const auto absolute = std::filesystem::weakly_canonical(path);
            const auto key = absolute.generic_string();
            if (const auto found = states.find(key); found != states.end()) {
                if (found->second == 1) {
                    throw SourceError("circular binary dependency: " + key);
                }
                return;
            }
            states[key] = 1;
            if (!std::filesystem::is_regular_file(absolute)) {
                throw SourceError("missing library dependency: " + absolute.string());
            }
            auto library = bytecode::read_file(absolute);
            std::vector<std::uint32_t> native_dependencies(library.dependencies.size(), UINT32_MAX);
            for (std::size_t index = 0; index < library.dependencies.size(); ++index) {
                if (detail::is_dynamic_import(library.dependencies[index])) {
                    (void)detail::parse_dynamic_import(library.dependencies[index]);
                    continue;
                }
                const auto dependency = detail::resolve_library_dependency(
                    absolute.parent_path(), library.dependencies[index]);
                if (is_native(dependency)) {
                    native_dependencies[index] = load_native(dependency);
                } else {
                    load(dependency);
                }
            }
            libraries.push_back({absolute.filename().string(), absolute.parent_path(),
                                 std::move(library), std::move(native_dependencies)});
            states[key] = 2;
        };
    std::vector<std::uint32_t> native_dependencies(program_.dependencies.size(), UINT32_MAX);
    for (std::size_t index = 0; index < program_.dependencies.size(); ++index) {
        if (detail::is_dynamic_import(program_.dependencies[index])) {
            (void)detail::parse_dynamic_import(program_.dependencies[index]);
            continue;
        }
        const auto path =
            detail::resolve_library_dependency(library_directory, program_.dependencies[index]);
        if (is_native(path)) {
            native_dependencies[index] = load_native(path);
        } else {
            load(path);
        }
    }
    auto relocate_native = [](bytecode::Function &function,
                              const std::vector<std::uint32_t> &dependencies) {
        if ((function.flags & c_external_flag) == 0) {
            return;
        }
        const auto dependency = function.flags & 0x1fffffffu;
        if (dependency >= dependencies.size() || dependencies[dependency] == UINT32_MAX) {
            throw SourceError("invalid C extension dependency: " + function.symbol);
        }
        function.flags = c_external_flag | dependencies[dependency];
    };
    for (auto &function : program_.functions) {
        relocate_native(function, native_dependencies);
    }
    std::vector<std::string> definition_origins(program_.functions.size()),
        external_dependencies(program_.functions.size());
    for (std::size_t index = 0; index < program_.functions.size(); ++index)
        if ((program_.functions[index].flags & external_flag) != 0) {
            auto dependency = program_.functions[index].flags & 0x1fffffffu;
            if (dependency < program_.dependencies.size())
                external_dependencies[index] =
                    detail::is_dynamic_import(program_.dependencies[dependency])
                        ? program_.dependencies[dependency]
                        : std::filesystem::path(program_.dependencies[dependency])
                              .filename()
                              .string();
        }
    for (auto &item : libraries) {
        auto &library = item.program;
        program_.minor = std::max(program_.minor, library.minor);
        program_.flags |= library.flags & bytecode::managed_heap_flag;
        const auto string_offset = static_cast<std::uint32_t>(program_.strings.size());
        const auto constant_offset = static_cast<std::uint32_t>(program_.constants.size());
        const auto function_offset = static_cast<std::uint32_t>(program_.functions.size());
        const auto code_offset = static_cast<std::uint32_t>(program_.code.size());
        const auto static_offset = static_count(program_);
        program_.strings.insert(program_.strings.end(), library.strings.begin(),
                                library.strings.end());
        program_.constants.insert(program_.constants.end(), library.constants.begin(),
                                  library.constants.end());
        for (auto function : library.functions) {
            relocate_native(function, item.native_dependencies);
            if (function.code_count) {
                function.code_offset += code_offset;
            }
            definition_origins.push_back(item.file);
            if ((function.flags & external_flag) != 0) {
                const auto dependency = function.flags & 0x1fffffffu;
                external_dependencies.push_back(
                    dependency < library.dependencies.size() &&
                            detail::is_dynamic_import(library.dependencies[dependency])
                        ? library.dependencies[dependency]
                    : dependency < library.dependencies.size()
                        ? std::filesystem::path(library.dependencies[dependency])
                              .filename()
                              .string()
                        : std::string{});
                if (detail::is_dynamic_import(external_dependencies.back())) {
                    const auto spec = detail::parse_dynamic_import(external_dependencies.back());
                    external_dependencies.back() = detail::dynamic_import_dependency(
                        spec.alias,
                        detail::resolve_library_dependency(item.directory, spec.path).string());
                }
            } else {
                external_dependencies.emplace_back();
            }
            program_.functions.push_back(std::move(function));
        }
        for (auto instruction : library.code) {
            switch (instruction.opcode) {
            case bytecode::OpCode::call_indirect:
                instruction.a += string_offset;
                break;
            case bytecode::OpCode::constant:
                instruction.a += constant_offset;
                break;
            case bytecode::OpCode::function_ref:
            case bytecode::OpCode::call:
            case bytecode::OpCode::LCALL:
                instruction.a += function_offset;
                break;
            case bytecode::OpCode::jump:
                instruction.a += code_offset;
                break;
            case bytecode::OpCode::try_begin:
                instruction.a += code_offset;
                if ((instruction.flags & bytecode::typed_catch_flag) != 0 &&
                    instruction.b != UINT32_MAX) {
                    instruction.b += string_offset;
                }
                break;
            case bytecode::OpCode::BR:
                instruction.a += code_offset;
                instruction.b += code_offset;
                break;
            case bytecode::OpCode::LIFJUMP:
                instruction.b += code_offset;
                instruction.c += code_offset;
                break;
            case bytecode::OpCode::new_object:
                instruction.a += string_offset;
                if ((instruction.flags & bytecode::object_ancestry_flag) != 0) {
                    instruction.c += string_offset;
                }
                break;
            case bytecode::OpCode::make_array:
                if ((instruction.flags & bytecode::array_element_type_flag) != 0) {
                    instruction.b += string_offset;
                }
                break;
            case bytecode::OpCode::make_container:
                instruction.a += string_offset;
                break;
            case bytecode::OpCode::load_static:
            case bytecode::OpCode::store_static:
                instruction.a += static_offset;
                break;
            default:
                break;
            }
            program_.code.push_back(instruction);
        }
    }
    std::unordered_map<std::string, std::vector<std::uint32_t>> definitions;
    for (std::uint32_t index = 0; index < external_dependencies.size(); ++index) {
        if (detail::is_dynamic_import(external_dependencies[index]))
            dynamic_functions_.emplace(index, external_dependencies[index]);
    }
    for (std::uint32_t index = 0; index < program_.functions.size(); ++index)
        if ((program_.functions[index].flags & external_flag) == 0)
            definitions[program_.functions[index].symbol].push_back(index);
    for (auto &instruction : program_.code)
        if (instruction.opcode == bytecode::OpCode::call ||
            instruction.opcode == bytecode::OpCode::LCALL ||
            instruction.opcode == bytecode::OpCode::function_ref) {
            auto &target = program_.functions.at(instruction.a);
            if ((target.flags & external_flag) == 0)
                continue;
            if (dynamic_functions_.contains(instruction.a))
                continue;
            auto found = definitions.find(target.symbol);
            if (found == definitions.end())
                throw SourceError("unresolved external symbol: " + target.symbol);
            auto candidates = found->second;
            const auto &requested = external_dependencies.at(instruction.a);
            if (!requested.empty())
                std::erase_if(candidates, [&](std::uint32_t candidate) {
                    return definition_origins.at(candidate) != requested;
                });
            if (candidates.size() != 1)
                throw SourceError("ambiguous external symbol: " + target.symbol);
            instruction.a = candidates.front();
        }
    c_libraries_ = std::move(native_libraries.handles);
    native_libraries.handles.clear();
}

/*
 * Trace live VM-managed values and reclaim unreachable cycles while preserving
 * reachable shared objects.
 */
void VirtualMachine::collect_cycles() {
    allocations_since_collection_ = 0;
    std::vector<Value> nodes;
    std::unordered_map<const void *, std::size_t> indices;
    std::erase_if(heap_nodes_, [&](const HeapNode &weak) {
        return std::visit(
            [&](const auto &entry) {
                auto object = entry.lock();
                if (!object)
                    return true;
                indices.emplace(object.get(), nodes.size());
                nodes.emplace_back(std::move(object));
                return false;
            },
            weak);
    });
    auto children = [](Value &value) -> std::vector<Value> & {
        if (auto *array = std::get_if<std::shared_ptr<ArrayValue>>(&value))
            return (*array)->elements;
        return std::get<std::shared_ptr<ObjectValue>>(value)->members;
    };
    auto address = [](const Value &value) -> const void * {
        if (const auto *array = std::get_if<std::shared_ptr<ArrayValue>>(&value))
            return array->get();
        if (const auto *object = std::get_if<std::shared_ptr<ObjectValue>>(&value))
            return object->get();
        return nullptr;
    };
    std::vector<long> external;
    external.reserve(nodes.size());
    for (const auto &node : nodes) {
        if (const auto *array = std::get_if<std::shared_ptr<ArrayValue>>(&node))
            external.push_back(array->use_count() - 1);
        else
            external.push_back(std::get<std::shared_ptr<ObjectValue>>(node).use_count() - 1);
    }
    for (auto &node : nodes)
        for (const auto &child : children(node))
            if (const auto found = indices.find(address(child)); found != indices.end())
                --external[found->second];
    std::vector<bool> marked(nodes.size());
    std::vector<std::size_t> work;
    auto mark = [&](std::size_t index) {
        if (!marked[index]) {
            marked[index] = true;
            work.push_back(index);
        }
    };
    for (std::size_t index = 0; index < nodes.size(); ++index)
        if (external[index] > 0)
            mark(index);
    while (!work.empty()) {
        const auto index = work.back();
        work.pop_back();
        for (const auto &child : children(nodes[index]))
            if (const auto found = indices.find(address(child)); found != indices.end())
                mark(found->second);
    }
    for (std::size_t index = 0; index < nodes.size(); ++index)
        if (!marked[index])
            children(nodes[index]).clear();
}

VirtualMachine::~VirtualMachine() {
    statics_.clear();
    if (!heap_nodes_.empty()) {
        try {
            collect_cycles();
        } catch (const std::bad_alloc &) {
            // Destruction must not throw if the collector cannot allocate scratch space.
        }
    }
    for (auto handle : c_libraries_)
        if (handle) {
#ifdef _WIN32
            FreeLibrary(static_cast<HMODULE>(handle));
#else
            dlclose(handle);
#endif
        }
}

Value VirtualMachine::call(std::string_view name, const std::vector<Value> &args) {
    if (name == "main" && (program_.flags & bytecode::stripped_symbols_flag))
        return execute(program_.entry_function, args);
    for (std::uint32_t i = 0; i < program_.functions.size(); ++i)
        if (program_.functions[i].name == name)
            return execute(i, args);
    throw SourceError("unknown function");
}

void restore_native_function_symbols(bytecode::Program &program) {
    if (!(program.flags & bytecode::stripped_symbols_flag))
        return;
    ModuleAst builtins;
    install_std(builtins);
    install_cpp(builtins);
    install_os(builtins);
    install_core(builtins);
    std::vector<const FunctionAst *> candidates;
    for (const auto &function : builtins.functions)
        candidates.push_back(&function);
    for (const auto &space : builtins.spaces)
        for (const auto &function : space.methods)
            candidates.push_back(&function);
    for (auto &function : program.functions) {
        if (!(function.flags & native_flag))
            continue;
        const auto marker = function.symbol.rfind("_F" + function.name);
        if (marker == std::string::npos)
            throw SourceError("invalid anonymous native signature");
        const auto owner = function.symbol.substr(0, marker + 2);
        const auto signature = function.symbol.substr(marker + 2 + function.name.size());
        const auto found =
            std::find_if(candidates.begin(), candidates.end(), [&](const auto *candidate) {
                return !candidate->native_name.empty() &&
                       (native_flag | native_id(candidate->native_name)) == function.flags &&
                       ast_function_symbol(*candidate) == owner + candidate->name + signature;
            });
        if (found == candidates.end())
            throw SourceError("unknown anonymous native function");
        function.name = (*found)->name;
        function.symbol = ast_function_symbol(**found);
    }
}

} // namespace axiom
